#pragma once
#include "plan_inputs.h"
#include <assert.h>
#include <string.h>

/* Up to two ordered views. Optional scan replaces only the block totals
 * in place. The access to the replacement orders scatter after scan.
 */
enum { VERTICES_ID = 1,
	INDICES_ID,
	SAMPLE_ID,
	SECOND_SAMPLE,
	VIEW_A = 10,
	VIEW_B = 20 };
enum { OBJECTS,
	CAMERA_PLANES,
	MASK,
	COMMAND,
	FLAG,
	RECORDS,
	TARGET,
	SCANNED };
enum { CLASSIFY = 1,
	SCAN        = 3,
	COMPACT     = 5,
	RENDER_VIEW = 7 };
enum { DIRECT,
	INSTANCED,
	CPU_INDIRECT,
	GPU_INDIRECT,
	INSTANCED_PLAN = 9 };
typedef struct {
	float m[16];
} Candidate;
typedef struct {
	float plane[6][4], draw[4];
} Frustum;
typedef struct {
	unsigned              views, count, capacity, groups, sizes[4];
	unsigned              commands, width, meshes;
	vrx_indirect_mode_t   mode;
	bool                  reuse, compact_empty, hierarchical, host_plan, second_material;
	vrx_execution_plan_t *plan;
	vrx_compute_handle_t  classify, scan, compact;
	vrx_buffer_handle_t   buffers[VRX_FRAMES_IN_FLIGHT][4];
} Visibility;

static const uint32_t scan_code[] =
#include "scan_spv.h"
;
static const uint32_t scan_runs_code[] =
#include "scan_runs_spv.h"
;
static const uint32_t compact_prefix_code[] =
#include "compact_prefix_spv.h"
;
static const uint32_t scatter_prefix_code[] =
#include "scatter_prefix_spv.h"
;
static const uint32_t runs_code[] =
#include "runs_spv.h"
;
static const uint32_t scatter_runs_code[] =
#include "scatter_runs_spv.h"
;
static const uint32_t classify_code[] =
#include "visibility_spv.h"
;
static const uint32_t compact_code[] =
#include "compact_spv.h"
;
static const uint32_t visibility_vertex[] =
#include "visibility_vert.h"
;

static inline unsigned view_id(unsigned view) { return view ? VIEW_B : VIEW_A; }
static inline unsigned sequence_base(unsigned view) { return view ? 1000000 : 1; }

static inline unsigned output_offset(const Visibility *s, unsigned view, unsigned field)
{
	return 16 + ((s->reuse && (field == COMMAND || field == RECORDS)) ? 0 : view * s->sizes[field - MASK]);
}

static inline vrx_buffer_slice_t output_range(const Visibility *s, unsigned slot, unsigned view, unsigned field)
{
	return (vrx_buffer_slice_t){s->buffers[slot][field - MASK], output_offset(s, view, field), s->sizes[field - MASK]};
}

static vrx_execution_plan_t *visibility_plan(const Visibility *s, unsigned invalid)
{
	unsigned n = s->views, version_count = 3;
	assert(n == 1 || n == 2);
	vrx_version_t       versions[20] = {plan_buffer(VERTICES_ID, 1, 24 * s->meshes, VRX_IMPORTED_INITIALIZED), plan_buffer(INDICES_ID, 2, 6 * s->meshes, VRX_IMPORTED_INITIALIZED), plan_image(SAMPLE_ID, 3, VRX_IMPORTED_INITIALIZED)};
	vrx_plan_buffer_t   rules[]      = {{1, {0, 8, 4}, 0}, {2, {0, 2, 2}, 0}, {VIEW_A, {1, 64, 64}, 0}, {VIEW_B, {1, 64, 64}, 0}};
	vrx_work_t          work[8];
	vrx_access_t        inputs[2][3], reads[2][7], scan[2][2], masks[2];
	vrx_prefix_t        prefixes[2];
	vrx_render_group_t  render[2];
	vrx_attachment_t    colors[2];
	vrx_work_id_t       draws[]   = {RENDER_VIEW, RENDER_VIEW + 1};
	vrx_logical_phase_t phase     = {1, VRX_PHASE_STRICT, draws, n};
	vrx_logical_pass_t  pass      = {1, &phase, 1};
	vrx_root_t          roots[]   = {{VRX_ROOT_EXPORT, view_id(n - 1) + TARGET}, {VRX_ROOT_READBACK, VIEW_A + FLAG}, {VRX_ROOT_READBACK, VIEW_B + FLAG}};
	vrx_root_set_t      choices[] = {{roots, s->host_plan ? 1 : 1 + n}, {roots, 2}};
	vrx_edge_t          overwrite = {COMPACT, COMPACT + 1};
	if (s->second_material)
		versions[version_count++] = plan_image(SECOND_SAMPLE, SECOND_SAMPLE, VRX_IMPORTED_INITIALIZED);
	for (unsigned i = 0; i < n; i++) {
		unsigned       id            = view_id(i);
		vrx_version_t *v             = versions + version_count;
		v[OBJECTS]                   = plan_buffer(id, id, s->count * 64, VRX_IMPORTED_INITIALIZED);
		v[CAMERA_PLANES]             = plan_buffer(id + CAMERA_PLANES, id + CAMERA_PLANES, sizeof(Frustum), VRX_IMPORTED_INITIALIZED);
		v[s->host_plan ? 2 : TARGET] = plan_image(id + TARGET, VIEW_A + TARGET, VRX_PRODUCED);
		version_count += s->host_plan ? 3 : 7;
		colors[i]   = plan_color(i ? VIEW_A + TARGET : 0, id + TARGET);
		render[i]   = (vrx_render_group_t){.attachments = colors + i, .attachment_count = 1};
		reads[i][0] = plan_read(1, VRX_ACCESS_VERTEX);
		reads[i][1] = plan_read(2, VRX_ACCESS_INDEX);
		reads[i][2] = plan_read(3, VRX_ACCESS_SAMPLED);
		reads[i][3] = plan_read(id, VRX_ACCESS_STORAGE);
		work[i]     = (vrx_work_t){.id = draws[i], .accesses = reads[i], .access_count = s->host_plan ? 4 : 6, .render = render + i, .observable = i == 0};
		if (s->host_plan)
			continue;
		for (unsigned j = MASK; j <= RECORDS; j++) {
			unsigned slot = s->reuse && (j == COMMAND || j == RECORDS) ? VIEW_A + j : id + j;
			v[j]          = plan_buffer(id + j, slot, s->sizes[j - MASK], VRX_PRODUCED);
		}
		inputs[i][0] = plan_device(id, false, VRX_READ);
		inputs[i][1] = plan_device(id + CAMERA_PLANES, false, VRX_READ);
		inputs[i][2] = plan_device(id + MASK, false, VRX_WRITE);
		prefixes[i]  = (vrx_prefix_t){.records = id + RECORDS, .count = id + COMMAND, .overflow = id + FLAG, .capacity = s->capacity, .stride = 16, .index_count = 3 * s->meshes, .instances = id, .mode = s->mode, .command_capacity = s->commands};
		reads[i][4]  = (vrx_access_t){.version = id + COMMAND, .stage = VRX_STAGE_INDIRECT, .role = VRX_ACCESS_INDIRECT};
		reads[i][5]  = (vrx_access_t){.version = id + RECORDS, .stage = VRX_STAGE_VERTEX, .role = VRX_ACCESS_STORAGE, .intent = VRX_READ_PREFIX, .count = id + COMMAND};
		if (i && s->second_material) {
			reads[i][6] = plan_read(SECOND_SAMPLE, VRX_ACCESS_SAMPLED);
			work[i].access_count++;
		}
		if (s->hierarchical) {
			v[SCANNED]          = v[MASK];
			v[SCANNED].id       = id + SCANNED;
			v[SCANNED].previous = id + MASK;
			version_count++;
			unsigned words   = s->mode ? 2 : 1;
			scan[i][0]       = plan_device(id + SCANNED, false, VRX_WRITE);
			scan[i][1]       = plan_device(id + MASK, false, VRX_READ);
			scan[i][0].range = scan[i][1].range = plan_range(8 * words, 4 * words * s->groups);
			work[3 * n + i]                     = (vrx_work_t){.id = SCAN + i, .kind = VRX_WORK_COMPUTE, .accesses = scan[i], .access_count = 2};
		}
		masks[i]        = plan_device(id + (s->hierarchical ? SCANNED : MASK), false, VRX_READ);
		work[n + i]     = (vrx_work_t){.id = COMPACT + i, .kind = VRX_WORK_COMPUTE, .accesses = masks + i, .access_count = 1, .prefix = prefixes + i};
		work[2 * n + i] = (vrx_work_t){.id = CLASSIFY + i, .kind = VRX_WORK_COMPUTE, .accesses = inputs[i], .access_count = 3};
	}
	if (invalid == 1)
		reads[0][5].count = VIEW_B + COMMAND;
	if (invalid == 2)
		prefixes[0].capacity++;
	if (invalid == 3)
		reads[0][4].range = plan_range(4, 4);
	if (invalid == 4)
		reads[0][5] = plan_read(VIEW_A + RECORDS, VRX_ACCESS_STORAGE);
	if (invalid == 5)
		work[0].requirements = s->mode ? VRX_REQUIRE_STORAGE_IMAGE : VRX_REQUIRE_INDIRECT_COUNT;
	if (invalid == 7)
		prefixes[0].command_capacity = UINT32_MAX;
	if (invalid == 8)
		prefixes[0].mode = (vrx_indirect_mode_t)4;
	if (invalid == 9)
		prefixes[0].stride = 20;
	if (invalid == 10)
		prefixes[0].command_capacity = s->mode ? 0 : 1;
	unsigned               groups = s->host_plan ? 1 : s->hierarchical ? 4 :
	                                                                     3;
	vrx_graph_definition_t graph  = {
	 .versions      = versions,
	 .version_count = version_count,
	 .buffers       = rules,
	 .buffer_count  = 2 + n,
	 .work          = work,
	 .work_count    = n * groups,
	 .passes        = &pass,
	 .pass_count    = 1,
	 .edges         = &overwrite,
	 .edge_count    = s->reuse,
	 .choices       = choices,
	 .choice_count  = 1 + (invalid == 6)};
	return vrx_plan_compile(&graph);
}

static void visibility_buffers(Visibility *s, vrx_renderer_t *r)
{
	s->groups   = (s->count + 127) / 128;
	s->sizes[0] = 4 * (s->count + s->groups + 2);
	s->sizes[1] = 20;
	s->sizes[2] = 4;
	s->sizes[3] = 16 * s->capacity;
	if (s->mode) {
		assert(s->width && 128 % s->width == 0 && s->meshes);
		s->sizes[0] = 4 * (4 + 2 * s->groups + 4 * s->count);
		s->sizes[1] = 8 + 20 * s->commands;
		s->sizes[2] = 8;
	}
	for (unsigned slot = 0; slot < VRX_FRAMES_IN_FLIGHT; slot++)
		for (unsigned j = MASK; j <= RECORDS; j++) {
			vrx_buffer_usage_t usage = VRX_BUFFER_COMPUTE | (j == COMMAND ? VRX_BUFFER_INDIRECT : j == RECORDS ? VRX_BUFFER_STORAGE :
			                                                                                                     0);
			unsigned           bytes = output_offset(s, s->views - 1, j) + s->sizes[j - MASK];
			assert(vrx_renderer_buffer(r, &(vrx_buffer_desc_t){bytes, usage, VRX_MEMORY_GPU, NULL}, NULL, &s->buffers[slot][j - MASK]));
		}
}

static void visibility_setup(Visibility *s, vrx_renderer_t *r, const uint32_t *classifier, size_t bytes)
{
	vrx_compute_desc_t scatter = s->mode ? (vrx_compute_desc_t){scatter_runs_code, sizeof scatter_runs_code, 1, 3} : (vrx_compute_desc_t){compact_code, sizeof compact_code, 1, 3};
	if (s->hierarchical) {
		const vrx_compute_desc_t pass = s->mode ? (vrx_compute_desc_t){scan_runs_code, sizeof scan_runs_code, 0, 1} : (vrx_compute_desc_t){scan_code, sizeof scan_code, 0, 1};
		assert(vrx_renderer_compute_pipeline(r, &pass, &s->scan));
		scatter = s->mode ? (vrx_compute_desc_t){scatter_prefix_code, sizeof scatter_prefix_code, 1, 3} : (vrx_compute_desc_t){compact_prefix_code, sizeof compact_prefix_code, 1, 3};
	}
	assert(vrx_renderer_compute_pipeline(r, &(vrx_compute_desc_t){s->mode ? runs_code : classifier, s->mode ? sizeof runs_code : bytes, 2, 1}, &s->classify));
	assert(vrx_renderer_compute_pipeline(r, &scatter, &s->compact));
}

static void visibility_release(Visibility *s, vrx_renderer_t *r)
{
	if (s->plan) {
		vrx_plan_release(s->plan);
		if (s->host_plan)
			return;
		if (s->hierarchical)
			assert(vrx_renderer_release_compute(r, s->scan));
		assert(vrx_renderer_release_compute(r, s->classify));
		assert(vrx_renderer_release_compute(r, s->compact));
	}
	for (unsigned slot = 0; slot < VRX_FRAMES_IN_FLIGHT; slot++)
		for (unsigned j = 0; j < 4; j++)
			assert(vrx_renderer_release_buffer(r, s->buffers[slot][j]));
}

static void visibility_dispatch(const Visibility *s, vrx_encoder_t e, unsigned slot, unsigned view, bool misalign)
{
	unsigned id = view_id(view);
	for (unsigned j = MASK; j <= RECORDS; j++) {
		vrx_buffer_slice_t range = output_range(s, slot, view, j);
		if (misalign && j == RECORDS)
			range.byte_offset -= 4;
		assert(vrx_graph_buffer(e, id + j, range, VRX_PRODUCED));
	}
	assert(vrx_plan_dispatch(e, COMPACT + view, (vrx_dispatch_t){s->compact, {s->groups, 1, 1}}));
	if (s->hierarchical)
		assert(vrx_plan_dispatch(e, SCAN + view, (vrx_dispatch_t){s->scan, {1, 1, 1}}));
	assert(vrx_plan_dispatch(e, CLASSIFY + view, (vrx_dispatch_t){s->classify, {s->groups, 1, 1}}));
}

/* Orthographic cameras move independently over a permuted set. Every
 * candidate has a unique x coordinate. The sphere may touch a plane. */
static void candidates(Candidate *objects, unsigned count, unsigned side)
{
	for (unsigned i = 0; i < count; i++) {
		unsigned cell = i % (side * side / 2);
		objects[i]    = (Candidate){{[0] = 1.f / side, [1] = 1.f / side, [4] = i, [8] = (i * 37) % count, [9] = i % 29, [10] = i % 13, [11] = .25f, [12] = ((cell % side) * 2 + 1.f) / side - 1, [13] = ((cell / side) * 2 + 1.f) / side - .5f}};
	}
}

static Frustum camera(unsigned view, unsigned first, unsigned length)
{
	return (Frustum){.plane = {{1, 0, 0, -(float)first - .25f}, {-1, 0, 0, (float)first + length - .75f},
	                 {0, 1, 0, 0}, {0, -1, 0, 29}, {0, 0, 1, 0}, {0, 0, -1, 13}},
	.draw                   = {sequence_base(view)}};
}

/* Independent axis interval test, including tangent spheres. */
static unsigned visible_ids(const Candidate *objects, unsigned count, const Frustum *f, uint32_t *ids)
{
	unsigned n = 0;
	for (unsigned i = 0; i < count; i++) {
		const float *sphere = objects[i].m + 8;
		unsigned     axis   = 0;
		for (; axis < 3; axis++) {
			if (sphere[axis] + sphere[3] < -f->plane[axis * 2][3] || sphere[axis] - sphere[3] > f->plane[axis * 2 + 1][3])
				break;
		}
		if (axis == 3)
			ids[n++] = i;
	}
	return n;
}

/* CPU paths put the visible run first, then every other candidate, so
 * inputs have the same size and no invisible record is uploaded twice. */
static void upload_candidates(vrx_encoder_t e, unsigned view, const Candidate *objects, unsigned count,
const Frustum *f, const uint32_t *ids, unsigned kept)
{
	unsigned   id     = view_id(view);
	Candidate *out    = vrx_graph_alloc(e, id, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, count, {1, 64, 64}});
	Frustum   *params = vrx_graph_alloc(e, id + CAMERA_PLANES, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, sizeof(Frustum), 16}});
	assert(out && params);
	*params = *f;
	if (!kept)
		memcpy(out, objects, count * sizeof(*objects));
	else {
		unsigned next = 0, tail = kept;
		for (unsigned j = 0; j < count; j++) {
			unsigned dst = next < kept && ids[next] == j ? next++ : tail++;
			out[dst]     = objects[j];
		}
		assert(tail == count && next == kept);
	}
}

static void visibility_draw(vrx_encoder_t e, vrx_render_draw_t draw, unsigned view, unsigned strategy, unsigned kept, bool second_material)
{
	unsigned id       = view_id(view);
	bool     gpu      = strategy == GPU_INDIRECT;
	bool     indirect = gpu || strategy == CPU_INDIRECT;
	if (!gpu) {
		if (strategy != INSTANCED_PLAN)
			assert(vrx_graph_render(e, &(vrx_graph_render_t){.id = RENDER_VIEW + view, .observable = !view, .color = {.load = view ? VRX_LOAD : VRX_CLEAR, .input = view ? VIEW_A + TARGET : 0, .output = id + TARGET, .clear = {0, 0, 1, 1}}}));
		if (!kept)
			return;
		if (indirect) {
			vrx_indexed_arguments_t *a = vrx_graph_alloc(e, id + COMMAND, &(vrx_allocation_t){VRX_ALLOC_STORAGE, 1, {0, 20, 4}});
			assert(a);
			*a = (vrx_indexed_arguments_t){3, kept, 0, 0, 0};
		}
	}
	for (unsigned i = 0; i < (strategy == DIRECT ? kept : 1); i++) {
		assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){
		                                 .bindings       = {.pipeline = draw.pipeline, .material = draw.material, .sequence = sequence_base(view) + i, .samples = (vrx_version_id_t[]){3, second_material ? SECOND_SAMPLE : SAMPLE_ID}, .sample_count = 2, .flags = (!view && strategy != DIRECT) ? VRX_SIDE_EFFECT : 0},
		                                 .id             = RENDER_VIEW + view,
		                                 .mesh           = {1, 2},
		                                 .instances      = id,
		                                 .instance_range = {i, gpu ? 0 : strategy == DIRECT ? 1 :
		                                                                                      kept},
		                                 .flags          = VRX_GCMD_INDEXED_LOGICAL_IDS,
		                                 .arguments      = indirect ? id + COMMAND : 0}));
	}
}

static void check_mask(const Visibility *s, vrx_renderer_t *r, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download, unsigned slot, unsigned view, uint32_t *mask)
{
	unsigned width = s->mode ? 2 : 1;
	if (s->hierarchical)
		for (unsigned j = 3 * width; j < (2 + s->groups) * width; j++)
			mask[j] += mask[j - width];
	check_bytes(r, device, download, output_range(s, slot, view, MASK), mask);
}

/* The oracle walks the original candidate order. No workgroup scan or
 * device count participates in reconstructing the expected stream. */
static unsigned audit_run(const Visibility *s, vrx_renderer_t *r, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download,
unsigned slot, unsigned view, vrx_buffer_slice_t payload, const uint32_t *ids, unsigned requested)
{
	uint32_t              *mask = calloc(1, s->sizes[0]), *words = calloc(1, s->sizes[1]);
	vrx_instance_record_t *records = malloc(s->sizes[3]);
	assert(mask && words && records);
	mask[0]          = payload.byte_offset;
	mask[1]          = sequence_base(view);
	mask[2]          = s->width;
	mask[3]          = s->meshes;
	unsigned visible = 0, commands = 0, drawn = 0;
	for (unsigned first = 0; first < s->count; first += s->width) {
		unsigned  start  = visible;
		unsigned *block  = mask + 4 + 2 * (first / 128);
		unsigned  before = block[0];
		for (unsigned i = first; i < first + s->width && i < s->count; ++i) {
			unsigned *row = mask + 4 + 2 * s->groups + 4 * i;
			if (visible < requested && ids[visible] == i) {
				row[0] = ++block[0];
				if (visible < s->capacity)
					records[visible] = (vrx_instance_record_t){payload.byte_offset + 64 * i, sequence_base(view), visible, 0};
				visible++;
			}
			row[2] = before;
			row[3] = visible - start;
			if ((i + 1 == first + s->width || i + 1 == s->count) && (visible > start || !s->compact_empty)) {
				row[1] = ++block[1];
				if (commands < s->commands && start < s->capacity && visible > start) {
					unsigned                n    = (visible < s->capacity ? visible : s->capacity) - start;
					unsigned                mesh = (first / s->width) % s->meshes;
					vrx_indexed_arguments_t a    = {3, n, 3 * mesh, 0, start};
					memcpy(words + 2 + 5 * commands, &a, sizeof a);
					drawn += n;
				}
				commands++;
			}
		}
	}
	assert(visible == requested);
	words[0] = commands < s->commands ? commands : s->commands;
	words[1] = visible < s->capacity ? visible : s->capacity;
	check_mask(s, r, device, download, slot, view, mask);
	check_bytes(r, device, download, output_range(s, slot, view, FLAG), (uint32_t[]){commands > s->commands, visible > s->capacity});
	if (!s->reuse || view) {
		check_bytes(r, device, download, output_range(s, slot, view, COMMAND), words);
		vrx_buffer_slice_t range = output_range(s, slot, view, RECORDS);
		range.byte_size          = 16 * words[1];
		if (range.byte_size)
			check_bytes(r, device, download, range, records);
	}
	free(mask);
	free(words);
	free(records);
	return drawn;
}

/* Inspect all defined words after completion. Deliberately leave old
 * records above the count in place to expose any unguarded consumer. */
static void audit_visibility(const Visibility *s, vrx_renderer_t *r, SDL_GPUDevice *device, SDL_GPUTransferBuffer *download,
unsigned slot, unsigned view, vrx_buffer_slice_t payload, const uint32_t *ids, unsigned requested)
{
	unsigned               kept     = requested > s->capacity ? s->capacity : requested;
	uint32_t               overflow = requested > kept;
	uint32_t              *mask     = calloc(1, s->sizes[0]);
	vrx_instance_record_t *records  = malloc(s->capacity * sizeof(*records));
	assert(mask && records);
	mask[0] = payload.byte_offset;
	mask[1] = sequence_base(view);
	for (unsigned i = 0; i < requested; i++) {
		unsigned j              = ids[i];
		mask[2 + s->groups + j] = ++mask[2 + j / 128];
		if (i < kept)
			records[i] = (vrx_instance_record_t){payload.byte_offset + 64 * j, sequence_base(view), i, 0};
	}
	check_mask(s, r, device, download, slot, view, mask);
	check_bytes(r, device, download, output_range(s, slot, view, FLAG), &overflow);
	if (!s->reuse || view) {
		check_bytes(r, device, download, output_range(s, slot, view, COMMAND), &(vrx_indexed_arguments_t){3, kept, 0, 0, 0});
		vrx_buffer_slice_t indices = output_range(s, slot, view, RECORDS);
		indices.byte_size          = kept * 16;
		if (kept)
			check_bytes(r, device, download, indices, records);
	}
	free(records);
	free(mask);
}
