#include "plan_inputs.h"
#include "pool.h"
#include "test_gpu.h"
#include "../src/rendering/backend/internal.h"
#include "../src/rendering/recording/packet.h"
#include <stdlib.h>
#include <string.h>

/* Flip the sign bit of each element in turn, including +0 -> -0.
 * The original list must remain valid for the same mapped generation. */
static void check_matrix_bytes(vrx_backend_t *b, const vrx_t2cmd_list_t *list)
{
	vrx_t2cmd_list_t changed = *list;
	uint8_t         *bytes   = malloc(list->head);
	assert(bytes);
	memcpy(bytes, list->buffer, list->head);
	changed.buffer = bytes;
	size_t pos     = 0;
	for (;;) {
		uint32_t op;
		assert(pos + sizeof(op) <= list->head);
		memcpy(&op, bytes + pos, sizeof(op));
		size_t size = vrx_t2_op_size(op);
		assert(size && size <= list->head - pos);
		if (op == VRX_T2OP_PUSH_MODEL_MATRIX)
			break;
		pos += size;
	}
	unsigned slot = b->state->slot, fences = gpu.fences;
	void    *mapping = b->ring.mapped_base;
	for (unsigned i = 0; i < 16; ++i) {
		size_t   at = pos + offsetof(vrx_t2cmd_model_matrix_t, matrix) + i * sizeof(float);
		uint32_t bits;
		memcpy(&bits, bytes + at, sizeof(bits));
		bits ^= UINT32_C(0x80000000);
		memcpy(bytes + at, &bits, sizeof(bits));
		assert(!vrx_backend_submit(b, &changed) && strstr(SDL_GetError(), "graph array model matrix"));
		assert(mapping && b->ring.mapped_base == mapping && b->state->slot == slot && gpu.fences == fences);
		memcpy(bytes + at, list->buffer + at, sizeof(bits));
	}
	free(bytes);
}

/* Compare T2 for the same resident bindings. No upload or generated ID
 * changes between the two recordings. Workers append to the same group. */
enum { WORKERS = 4,
	PEAK       = 16384 };
typedef struct {
	vrx_frame_t frame;
	uint32_t    count;
} lists_t;

static bool populate(void *arg, uint32_t lane)
{
	lists_t      *lists = arg;
	vrx_encoder_t e     = vrx_frame_encoder(&lists->frame, lane);
	for (uint32_t i = lane; i < lists->count; i += WORKERS) {
		vrx_graph_array_t draw = {.id = 51, .bindings = {.slots.pipeline = TEST_ARRAY_PIPELINE, .sequence = i, .depth = lists->count - i}, .vertices = 90, .vertex_range = {i % 4, 3}, .instance_count = i % 3 + 1, .model = VRX_IDENTITY_MATRIX};
		draw.model[12]         = (float)i;
		if (!vrx_graph_draw_array(e, &draw))
			return false;
	}
	return true;
}

static void lists(void)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	lists_t l = {0};
	assert(vrx_frame_init(&l.frame, &(vrx_encoder_desc_t){WORKERS, PEAK / WORKERS, PEAK / WORKERS * sizeof(vrx_gcmd_array_t)}));
	const vrx_texture_view_t  target     = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	const vrx_version_t       versions[] = {plan_image(1, 1, VRX_PRODUCED), plan_buffer(90, 2, 24, VRX_IMPORTED_INITIALIZED)};
	const vrx_attachment_t    color      = plan_color(0, 1);
	const vrx_render_group_t  render     = {.attachments = &color, .attachment_count = 1};
	const vrx_access_t        read       = plan_read(90, VRX_ACCESS_VERTEX);
	const vrx_work_t          work       = {.id = 51, .render = &render, .accesses = &read, .access_count = 1};
	const vrx_logical_phase_t phase      = {1, VRX_PHASE_FRONT_TO_BACK, &work.id, 1};
	const vrx_logical_pass_t  pass       = {1, &phase, 1};
	const vrx_plan_buffer_t   rule       = {90, {0, 4, 4}, 0};
	const vrx_root_t          root       = {VRX_ROOT_EXPORT, 1};
	const vrx_root_set_t      set        = {&root, 1};
	vrx_execution_plan_t     *plan       = vrx_plan_compile(&(vrx_graph_definition_t){.versions = versions, .version_count = 2, .work = &work, .work_count = 1, .passes = &pass, .pass_count = 1, .buffers = &rule, .buffer_count = 1, .choices = &set, .choice_count = 1});
	assert(plan);
	vrx_plan_frame_t view = vrx_plan_acquire(plan, 0);
	test_pool_t      pool = {.delay = true};
	pool_init(&pool, WORKERS);
	vrx_t2cmd_list_t   fresh = {0}, reused = {0};
	vrx_vertex_range_t input   = {.buffer = test_buffer(&b, VRX_BUFFER_VERTEX, 24), .count = 6, .stride = 4, .origin = VRX_IMPORTED_INITIALIZED};
	const unsigned     sizes[] = {0, 1, 21, PEAK, 7, 0, 33};
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		for (unsigned j = 0; j < SDL_arraysize(sizes); ++j) {
			l.count = sizes[j];
			if (j == 4) {
				assert(vrx_buffer_release(b.resources, input.buffer));
				input.buffer = test_buffer(&b, VRX_BUFFER_VERTEX, 128);
				input.offset = 16;
			}
			for (unsigned reusable = 0; reusable < 2; ++reusable) {
				assert(vrx_backend_begin(&b));
				if (reusable) {
					assert(vrx_frame_begin_plan(&l.frame, b.resources, &b.ring, plan, 0, target));
					assert(l.frame.recording->plan.revision == view.revision && l.frame.recording->plan.schedule == view.schedule);
				} else {
					assert(vrx_frame_begin_graph(&l.frame, b.resources, &b.ring, target));
					vrx_encoder_t e = vrx_frame_encoder(&l.frame, 0);
					assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = 51, .order = phase.order, .color = {.output = 1, .clear = {0, 0, 1, 1}}}));
					assert(vrx_graph_root(e, root.kind, root.version));
				}
				assert(dispatch(&pool, WORKERS, populate, &l));
				assert(vrx_graph_vertices(vrx_frame_encoder(&l.frame, 1), 90, &input));
				vrx_t2cmd_list_t *list  = reusable ? &reused : &fresh;
				unsigned          calls = pool.calls;
				assert(reusable ? vrx_frame_compile_parallel(&l.frame, list, mode, &pool.executor) : vrx_frame_compile(&l.frame, list, mode));
				assert(list->stats.input_draws == l.count && list->stats.emitted_draws == l.count && list->stats.live_groups == 1);
				assert(b.ring.uploads->draw_count == l.count && b.ring.uploads->model_count == l.count);
				if (l.count == 1)
					check_matrix_bytes(&b, list);
				if (reusable) {
					if (l.count == PEAK)
						assert(pool.calls >= calls + 3); /* Validation and both emission stages. */
					assert(fresh.head == reused.head && !memcmp(fresh.buffer, reused.buffer, fresh.head));
					assert(!vrx_backend_submit(&b, &fresh) && gpu.mapped);
				}
				vrx_validated_frame_t checked;
				assert(!vrx_validate_commands(&b, list, &checked));
				assert(vrx_backend_cancel(&b));
			}
		}
	}
	pool_fini(&pool);
	vrx_plan_release(plan);
	vrx_plan_frame_release(&view);
	vrx_t2cmd_list_free(&fresh);
	vrx_t2cmd_list_free(&reused);
	vrx_frame_fini(&l.frame);
	assert(vrx_backend_fini(&b));
}

static void hazards(void)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){2, 3, 512}));
	vrx_t2cmd_list_t    list   = {0};
	vrx_buffer_handle_t mesh   = test_buffer(&b, VRX_BUFFER_VERTEX, 128);
	vrx_texture_view_t  target = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	enum { SMALL,
		GROW,
		DEAD_GROW,
		SHORT,
		OVERSIZE,
		WRONG_LAYOUT,
		UNINITIALIZED,
		ALIAS,
		NEW_EFFECT,
		DUPLICATE,
		DEAD_DUPLICATE,
		EMPTY,
		EFFECT_ONLY,
		RETRY };
	for (unsigned whole = 0; whole < 2; ++whole) {
		vrx_execution_plan_t *plan = plan_boundary(whole);
		assert(plan);
		for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode)
			for (unsigned test = 0; test <= RETRY; ++test) {
				bool dead = test == DEAD_GROW || test == DEAD_DUPLICATE || test == EFFECT_ONLY;
				bool grow = test == GROW || test == DEAD_GROW;
				assert(vrx_backend_begin(&b) && vrx_frame_begin_plan(&f, b.resources, &b.ring, plan, dead, target));
				vrx_encoder_t e = vrx_frame_encoder(&f, 0), peer = vrx_frame_encoder(&f, 1);
				assert(!vrx_graph_root(e, VRX_ROOT_EXPORT, 4) && !vrx_graph_edge(e, 1, 9) && !vrx_graph_replace(e, 2, 1));
				assert(!vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 5}) && !vrx_graph_render(e, &(vrx_graph_render_t){.id = 9, .color.output = 4}));
				vrx_graph_array_t draw = {.id = 9, .bindings = {.slots.pipeline = TEST_ARRAY_PIPELINE, .flags = test == NEW_EFFECT ? VRX_SIDE_EFFECT : 0}, .vertices = 1, .vertex_range.count = grow ? 4 : 3};
				if (test != EMPTY && test != EFFECT_ONLY)
					assert(vrx_graph_draw_array(peer, &draw));
				if (test == DEAD_DUPLICATE)
					assert(vrx_graph_draw_array(e, &draw));
				vrx_vertex_range_t v = {.buffer = mesh, .offset = 8, .count = test == SHORT ? 3 : test == OVERSIZE     ? 7 :
				                                                                                  test == WRONG_LAYOUT ? 3 :
				                                                                                                         6,
				.stride = test == WRONG_LAYOUT ? 8 : 4,
				.origin = test == UNINITIALIZED ? VRX_PRODUCED : VRX_IMPORTED_INITIALIZED};
				assert(vrx_graph_vertices(e, 1, &v));
				if (test == DUPLICATE)
					assert(vrx_graph_vertices(peer, 1, &v));
				assert(vrx_graph_buffer(e, 3, (vrx_buffer_slice_t){mesh, test == ALIAS ? 20 : 32, 12}, VRX_IMPORTED_INITIALIZED));
				bool ok = test == SMALL || (grow && whole) || test >= EMPTY;
				assert(vrx_frame_compile(&f, &list, mode) == ok);
				if (ok) {
					vrx_upload_plan_t *p = b.ring.uploads;
					assert(p->operation_count == (dead ? 1u : 2u));
					const vrx_operation_t *op = p->operations + (whole && !dead);
					assert(op->kind == VRX_WORK_COPY && op->copy.destination.byte_offset == 20 && op->copy.source.byte_offset == 32);
					assert(p->draw_count == (!dead && test != EMPTY));
					vrx_validated_frame_t checked;
					assert(!vrx_validate_commands(&b, &list, &checked));
				} else {
					assert(*vrx_logical_error() && !list.head && !list.stats.declared_groups && gpu.mapped);
					if (grow)
						assert(strstr(vrx_logical_error(), "undeclared plan draw read"));
					if (test == ALIAS)
						assert(strstr(vrx_logical_error(), "alias"));
				}
				assert(vrx_backend_cancel(&b));
			}
		vrx_plan_release(plan);
	}
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&f);
	assert(vrx_backend_fini(&b));
}

/* A copy follows one common length. Two portions of the source slot
 * move together even when one has no live reads in the chosen schedule. */
static void parameters(void)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, 1, 256}));
	vrx_t2cmd_list_t    list = {0};
	vrx_buffer_handle_t src = test_buffer(&b, VRX_BUFFER_VERTEX, 128), dst = test_buffer(&b, VRX_BUFFER_VERTEX, 128);
	vrx_version_t       v[]           = {plan_buffer(1, 1, 32, VRX_IMPORTED_INITIALIZED), plan_buffer(2, 2, 32, VRX_PRODUCED), plan_buffer(3, 1, 16, VRX_IMPORTED_INITIALIZED)};
	v[2].extent.buffer.byte_offset    = 32;
	const vrx_plan_buffer_t rules[]   = {{.version = 1, .length_parameter = 9}, {.version = 2, .length_parameter = 9}};
	const vrx_access_t      uses[]    = {plan_device(2, true, VRX_WRITE), plan_device(1, true, VRX_READ)};
	const vrx_work_t        copy      = {.id = 6, .kind = VRX_WORK_COPY, .accesses = uses, .access_count = 2};
	const vrx_root_t        root      = {VRX_ROOT_EXPORT, 2};
	const vrx_root_set_t    choices[] = {{&root, 1}, {0}};
	vrx_execution_plan_t   *plan      = vrx_plan_compile(&(vrx_graph_definition_t){
	       .versions = v, .version_count = 3, .work = &copy, .work_count = 1, .buffers = rules, .buffer_count = 2, .choices = choices, .choice_count = 2});
	assert(plan);
	enum { SHORT,
		MISMATCH,
		MOVED,
		MISSING,
		MISALIGNED,
		FULL };
	for (unsigned i = 0; i <= FULL; ++i) {
		uint32_t n = i == FULL ? 32 : i == MISALIGNED ? 7 :
		                                                8;
		assert(vrx_backend_begin(&b) && vrx_frame_begin_plan(&f, b.resources, &b.ring, plan, i == MISMATCH || i == MISALIGNED, (vrx_texture_view_t){0}));
		vrx_encoder_t e = vrx_frame_encoder(&f, 0);
		assert(vrx_graph_buffer(e, 1, (vrx_buffer_slice_t){src, 8, n}, VRX_IMPORTED_INITIALIZED));
		assert(vrx_graph_buffer(e, 2, (vrx_buffer_slice_t){dst, 0, i == MISMATCH ? 16 : n}, VRX_PRODUCED));
		if (i != MISSING)
			assert(vrx_graph_buffer(e, 3, (vrx_buffer_slice_t){src, i == MOVED ? 44 : 40, 16}, VRX_IMPORTED_INITIALIZED));
		bool ok = i == SHORT || i == FULL;
		assert(vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED) == ok);
		if (ok) {
			assert(b.ring.uploads->operation_count == 1);
			const vrx_scheduled_copy_t *op = &b.ring.uploads->operations[0].copy;
			assert(op->source.byte_size == n && op->destination.byte_size == n);
		} else
			assert(*vrx_logical_error() && !list.head && gpu.mapped);
		assert(vrx_backend_cancel(&b));
	}
	vrx_plan_release(plan);
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&f);
	assert(vrx_backend_fini(&b));
}

/* A short same-slot range at +4 must not hide an overlap with the
 * outer range at +16. Declaration and binding order disagree. */
static void reservations(void)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, 1, 2048}));
	vrx_t2cmd_list_t    list        = {0};
	vrx_buffer_handle_t src         = test_buffer(&b, VRX_BUFFER_VERTEX, 128);
	vrx_version_t       v[]         = {plan_buffer(3, 90, 8, VRX_IMPORTED_INITIALIZED), plan_buffer(1, 70, 32, VRX_IMPORTED_INITIALIZED),
	              plan_buffer(2, 70, 4, VRX_IMPORTED_INITIALIZED), plan_image(4, 4, VRX_IMPORTED_INITIALIZED), plan_image(5, 5, VRX_IMPORTED_INITIALIZED),
	              plan_image(6, 6, VRX_IMPORTED_INITIALIZED)};
	v[2].extent.buffer.byte_offset  = 4;
	v[4].extent.texture.first_layer = 1;
	vrx_root_set_t        none      = {0};
	vrx_execution_plan_t *plan      = vrx_plan_compile(&(vrx_graph_definition_t){.versions = v, .version_count = 6, .choices = &none, .choice_count = 1});
	assert(plan);
	vrx_texture_handle_t texture = vrx_texture_identity(), other = vrx_texture_identity();
	for (unsigned i = 0; i <= 52; i += 4) {
		assert(vrx_backend_begin(&b) && vrx_frame_begin_plan(&f, b.resources, &b.ring, plan, 0, (vrx_texture_view_t){0}));
		vrx_encoder_t e = vrx_frame_encoder(&f, 0);
		assert(vrx_graph_buffer(e, 2, (vrx_buffer_slice_t){src, 12, 4}, VRX_IMPORTED_INITIALIZED));
		assert(vrx_graph_buffer(e, 3, (vrx_buffer_slice_t){src, i, 8}, VRX_IMPORTED_INITIALIZED));
		assert(vrx_graph_buffer(e, 1, (vrx_buffer_slice_t){src, 8, 32}, VRX_IMPORTED_INITIALIZED));
		assert(vrx_graph_texture(e, 4, (vrx_texture_view_t){texture, 0, 1, 0, 1, VRX_ASPECT_COLOR}));
		assert(vrx_graph_texture(e, 5, (vrx_texture_view_t){texture, 0, 1, i == 52 ? 0u : 1u, 1, VRX_ASPECT_COLOR}));
		/* Layer 1 is disjoint. The third view must still be compared
		 * with layer 0 when both resolve to the same physical image. */
		assert(vrx_graph_texture(e, 6, (vrx_texture_view_t){i == 48 ? texture : other, 0, 1, 0, 1, VRX_ASPECT_COLOR}));
		bool ok = i == 0 || i == 40 || i == 44;
		assert(vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED) == ok);
		if (!ok)
			assert(gpu.mapped && strstr(vrx_logical_error(), i == 52 ? "subresources" : "alias"));
		assert(vrx_backend_cancel(&b));
	}
	vrx_plan_release(plan);
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&f);
	assert(vrx_backend_fini(&b));
}

/* A sampled version can be larger than any one authorized read. Adjacent
 * declarations must not be unioned. A material supplied by the backend
 * still has to select the declared image and a single permitted view. */
static void sampled(void)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, 2, 2048}));
	vrx_t2cmd_list_t             list     = {0};
	vrx_buffer_handle_t          mesh     = test_buffer(&b, VRX_BUFFER_VERTEX, 24);
	vrx_texture_view_t           target   = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_texture_view_t           texture  = {vrx_texture_identity(), 0, 4, 0, 2, VRX_ASPECT_COLOR}, view;
	SDL_GPUTextureSamplerBinding pair     = {(SDL_GPUTexture *)&gpu, (SDL_GPUSampler *)&gpu};
	vrx_sdlgpu_material_t        material = {&pair, 1, &view};
	vrx_sdlgpu_views(&b)->materials       = &material;
	vrx_sdlgpu_views(&b)->material_count  = 1;

	vrx_version_t v[]               = {plan_buffer(1, 1, 24, VRX_IMPORTED_INITIALIZED), plan_image(2, 2, VRX_PRODUCED), plan_image(3, 3, VRX_IMPORTED_INITIALIZED)};
	v[2].extent.texture.mip_count   = 4;
	v[2].extent.texture.layer_count = 2;
	vrx_plan_buffer_t rule          = {1, {0, 4, 4}, 0};
	vrx_access_t      uses[]        = {plan_read(1, VRX_ACCESS_VERTEX), plan_read(3, VRX_ACCESS_SAMPLED), plan_read(3, VRX_ACCESS_SAMPLED)};
	for (unsigned j = 1; j <= 2; j++)
		uses[j].range = (vrx_region_t){.kind = VRX_TEXTURE_RANGE, .texture = {.first_mip = j, .mip_count = 1, .layer_count = 1, .aspects = VRX_ASPECT_COLOR}};
	vrx_attachment_t      color     = plan_color(0, 2);
	vrx_render_group_t    render    = {.attachments = &color, .attachment_count = 1};
	vrx_work_t            work      = {.id = 9, .render = &render, .accesses = uses, .access_count = 3};
	vrx_logical_phase_t   phase     = {1, VRX_PHASE_STRICT, &work.id, 1};
	vrx_logical_pass_t    pass      = {1, &phase, 1};
	vrx_root_t            root      = {VRX_ROOT_EXPORT, 2};
	vrx_root_set_t        choices[] = {{&root, 1}, {0}};
	vrx_execution_plan_t *plan      = vrx_plan_compile(&(vrx_graph_definition_t){.versions = v, .version_count = 3, .buffers = &rule, .buffer_count = 1, .work = &work, .work_count = 1, .passes = &pass, .pass_count = 1, .choices = choices, .choice_count = 2});
	assert(plan);
	enum { FIRST,
		SECOND,
		SPANNING,
		LAYER,
		MIP,
		IMAGE,
		ASPECT,
		ROLE };
	for (unsigned dead = 0; dead < 2; dead++)
		for (unsigned test = FIRST; test <= ROLE; test++) {
			view = (vrx_texture_view_t){test == IMAGE ? vrx_texture_identity() : texture.texture, test == SECOND ? 2u : test == MIP ? 3u :
			                                                                                                                          1u,
			test == SPANNING ? 2u : 1u, test == LAYER, 1, test == ASPECT ? VRX_ASPECT_DEPTH : VRX_ASPECT_COLOR};
			assert(vrx_backend_begin(&b) && vrx_frame_begin_plan(&f, b.resources, &b.ring, plan, dead, target));
			vrx_encoder_t e = vrx_frame_encoder(&f, 0);
			assert(vrx_graph_vertices(e, 1, &(vrx_vertex_range_t){.buffer = mesh, .count = 6, .stride = 4, .origin = VRX_IMPORTED_INITIALIZED}));
			assert(vrx_graph_texture(e, 3, texture));
			vrx_version_id_t id = test == ROLE ? 1 : 3;
			assert(vrx_graph_draw_array(e, &(vrx_graph_array_t){.id = 9, .vertices = 1, .bindings = {.slots.pipeline = TEST_ARRAY_PIPELINE, .samples = &id, .sample_count = 1}}));
			assert(vrx_frame_compile(&f, &list, VRX_COMPILE_OPTIMIZED) == (test <= SECOND));
			if (test > SECOND)
				assert(gpu.mapped && strstr(vrx_logical_error(), "undeclared plan draw read"));
			assert(vrx_backend_cancel(&b));
		}
	vrx_plan_release(plan);
	vrx_t2cmd_list_free(&list);
	vrx_frame_fini(&f);
	assert(vrx_backend_fini(&b));
}

int main(void)
{
	lists();
	hazards();
	parameters();
	reservations();
	sampled();
}
