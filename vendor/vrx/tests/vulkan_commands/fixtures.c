#include "recording.h"
#include "plan_inputs.h"
#include <inttypes.h>

static void direct(vrx_backend_t *b, const vrx_t2cmd_list_t *list, const RefAnswers *answers, const Profile *profile)
{
	vrx_validated_frame_t frame;
	const char           *why = vrx_validate_commands(b, list, &frame);
	if (why)
		fprintf(stderr, "Validation: %s\n", why);
	CHECK(!why);
	capture(b, &frame, false);
	check_recording(&(Fixture){.answers = answers, .profile = profile, .caps = vrx_backend_capabilities(b)});
}

void check_vulkan_draws(vrx_backend_t *b, const vrx_t2cmd_list_t *list, Device d, const RefAnswers *answers, const Profile *profile)
{
	label(b, d.vertices, VERTEX);
	label(b, d.indices, INDEX);
	direct(b, list, answers, profile);
}

void check_vulkan_copies(vrx_backend_t *b, const vrx_t2cmd_list_t *list, Buffers d, const RefAnswers *answers, const Profile *profile)
{
	label(b, d.seed, SEED_BUFFER);
	label(b, d.shared, SHARED);
	label(b, d.left, LEFT_BUFFER);
	label(b, d.right, RIGHT_BUFFER);
	label(b, d.unused, UNUSED_BUFFER);
	direct(b, list, answers, profile);
}

/* One producer reads the uploaded candidates and writes the two counts
 * and three slots, both overflow flags and the guarded record stream. */
enum { PAYLOAD = 3,
	COMMANDS,
	FLAGS,
	TABLE,
	COLOR };
enum { PRODUCE = 1,
	RENDER };

static vrx_execution_plan_t *run_plan(vrx_indirect_mode_t mode)
{
	vrx_version_t versions[] = {
	plan_buffer(VERTICES, VERTICES, TRIANGLE, VRX_IMPORTED_INITIALIZED),
	plan_buffer(INDICES, INDICES, 6, VRX_IMPORTED_INITIALIZED),
	plan_buffer(PAYLOAD, PAYLOAD, CANDIDATES * STRIDE, VRX_IMPORTED_INITIALIZED),
	plan_buffer(COMMANDS, COMMANDS, ARG_BYTES, VRX_PRODUCED),
	plan_buffer(FLAGS, FLAGS, 8, VRX_PRODUCED),
	plan_buffer(TABLE, TABLE, RECORD_BYTES, VRX_PRODUCED),
	plan_image(COLOR, COLOR, VRX_PRODUCED)};
	vrx_plan_buffer_t rules[] = {{VERTICES, {0, 20, 4}, 0}, {INDICES, {0, 2, 2}, 0}, {PAYLOAD, {1, STRIDE, STRIDE}, 0}};
	vrx_prefix_t      prefix  = {.records = TABLE, .count = COMMANDS, .overflow = FLAGS, .capacity = CANDIDATES, .stride = 16, .index_count = 3, .instances = PAYLOAD, .mode = mode, .command_capacity = SLOTS};
	vrx_access_t      input   = plan_device(PAYLOAD, false, VRX_READ);
	vrx_access_t      reads[] = {
    plan_read(VERTICES, VRX_ACCESS_VERTEX), plan_read(INDICES, VRX_ACCESS_INDEX), plan_read(PAYLOAD, VRX_ACCESS_STORAGE),
    {.version = COMMANDS, .stage = VRX_STAGE_INDIRECT, .role = VRX_ACCESS_INDIRECT},
    {.version = TABLE, .stage = VRX_STAGE_VERTEX, .role = VRX_ACCESS_STORAGE, .intent = VRX_READ_PREFIX, .count = COMMANDS}};
	vrx_attachment_t   color  = {.view = versions[COLOR - 1].extent.texture, .output = COLOR};
	vrx_render_group_t render = {.attachments = &color, .attachment_count = 1};
	vrx_work_t         work[] = {
    {.id = RENDER, .accesses = reads, .access_count = 5, .render = &render},
    {.id = PRODUCE, .kind = VRX_WORK_COMPUTE, .accesses = &input, .access_count = 1, .prefix = &prefix}};
	vrx_logical_phase_t phase   = {1, VRX_PHASE_STRICT, &work[0].id, 1};
	vrx_logical_pass_t  pass    = {1, &phase, 1};
	vrx_root_t          roots[] = {{VRX_ROOT_PRESENT, COLOR}, {VRX_ROOT_READBACK, FLAGS}};
	vrx_root_set_t      set     = {roots, 2};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = versions, .version_count = COLOR, .buffers = rules, .buffer_count = 3, .work = work, .work_count = 2, .passes = &pass, .pass_count = 1, .choices = &set, .choice_count = 1});
}

static vrx_buffer_slice_t slice(vrx_backend_t *b, Buffer name, vrx_buffer_usage_t usage, unsigned start, unsigned size)
{
	vrx_buffer_handle_t id = test_buffer(b, usage, start + size);
	label(b, id, name);
	return (vrx_buffer_slice_t){id, start, size};
}

static void record_run(vrx_backend_t *b, vrx_frame_t *frame, vrx_execution_plan_t *plan)
{
	/* Entry point and literal LocalSize for VRX registration only. */
	static const uint32_t code[] = {0x07230203, 0x10000, 0, 2, 0,
	0x5000f, 5, 1, 0x6e69616d, 0, 0x60010, 1, 17, 1, 1, 1};
	vrx_compute_handle_t  producer;
	CHECK(vrx_backend_compute_pipeline(b, &(vrx_compute_desc_t){code, sizeof code, 1, 3}, &producer));
	vrx_geometry_t     mesh     = {.vertices = slice(b, VERTEX, VRX_BUFFER_VERTEX, VERTEX_AT, TRIANGLE),
	        .indices                         = slice(b, INDEX, VRX_BUFFER_INDEX, INDEX_AT, 6),
	        .vertex_stride                   = 20,
	        .index_format                    = VRX_INDEX_U16,
	        .count                           = 3};
	vrx_buffer_slice_t commands = slice(b, ARGUMENTS, VRX_BUFFER_COMPUTE | VRX_BUFFER_INDIRECT, COUNT_AT, ARG_BYTES);
	vrx_buffer_slice_t flags    = slice(b, OVERFLOW, VRX_BUFFER_COMPUTE, FLAG_AT, 8);
	vrx_buffer_slice_t records  = slice(b, RECORDS, VRX_BUFFER_COMPUTE | VRX_BUFFER_STORAGE, RECORD_AT, RECORD_BYTES);
	CHECK(vrx_backend_begin(b));
	CHECK(vrx_frame_begin_plan(frame, b->resources, &b->ring, plan, 0, (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR}));
	vrx_encoder_t e = vrx_frame_encoder(frame, 0);
	CHECK(vrx_graph_mesh(e, (vrx_mesh_t){VERTICES, INDICES}, &mesh));
	void *payload = vrx_graph_alloc(e, PAYLOAD, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, CANDIDATES, {1, STRIDE, STRIDE}});
	CHECK(payload);
	memset(payload, 0, CANDIDATES * STRIDE);
	CHECK(vrx_graph_buffer(e, COMMANDS, commands, VRX_PRODUCED));
	CHECK(vrx_graph_buffer(e, FLAGS, flags, VRX_PRODUCED));
	CHECK(vrx_graph_buffer(e, TABLE, records, VRX_PRODUCED));
	CHECK(vrx_plan_dispatch(e, PRODUCE, (vrx_dispatch_t){producer, {CANDIDATES, 1, 1}}));
	CHECK(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = RENDER, .mesh = {VERTICES, INDICES}, .instances = PAYLOAD, .flags = VRX_GCMD_INDEXED_LOGICAL_IDS, .arguments = COMMANDS, .bindings.sequence = 1}));
}

static void one_run(const vrx_t2cmd_list_t *list, vrx_indirect_mode_t mode)
{
	unsigned runs = 0;
	for (size_t at = 0; at < list->head;) {
		uint32_t op;
		size_t   size = command_size(list, at, &op);
		if (op == VRX_T2OP_DRAW_INDEXED_RUN) {
			vrx_t2cmd_run_t run;
			memcpy(&run, list->buffer + at, sizeof run);
			CHECK(run.mode == mode && run.capacity == SLOTS && run.stride == ARG_STRIDE);
			CHECK(run.fetch.offset == ARG_AT && run.count_offset == COUNT_AT);
			++runs;
		}
		at += size;
	}
	CHECK(runs == 1 && list->stats.emitted_draws == 1);
}

static void print_calls(void)
{
	for (unsigned i = 0; i < recording.count; ++i) {
		const Call *c = recording.calls + i;
		if (c->kind == INDIRECT || c->kind == INDIRECT_COUNT) {
			const Indirect *a = &c->indirect;
			printf(" %s(args+%" PRIu64, c->kind == INDIRECT ? "vkCmdDrawIndexedIndirect" : "vkCmdDrawIndexedIndirectCount", a->offset);
			if (c->kind == INDIRECT_COUNT)
				printf(", count=args+%" PRIu64, a->count_offset);
			printf(", capacity=%u, stride=%u)", a->capacity, a->stride);
		}
	}
	putchar('\n');
}

void test_vulkan_runs(void)
{
	static const char *names[] = {"", "individual", "fixed", "counted"};
	static const struct {
		bool     first;
		unsigned width;
		bool     count;
	} devices[] = {
	{false, 1, false}, {true, 1, false}, {true, SLOTS, false}, {true, 8, true}};
	unsigned rejected = 0;
	for (vrx_indirect_mode_t mode = VRX_INDIRECT_INDIVIDUAL; mode <= VRX_INDIRECT_COUNTED; ++mode) {
		describe_setup(names[mode]);
		vrx_execution_plan_t *plan = run_plan(mode);
		CHECK(plan);
		for (int compile = VRX_COMPILE_OPTIMIZED; compile <= VRX_COMPILE_REFERENCE; ++compile) {
			describe(names[mode], PLAN, CONTIGUOUS, compile);
			for (unsigned i = 0; i < sizeof devices / sizeof *devices; ++i) {
				vrx_backend_t b;
				test_backend_init(&b, ARENA);
				b.state->caps.indirect_first_instance = devices[i].first;
				b.state->caps.max_indirect_draws      = devices[i].width;
				b.state->caps.indirect_count          = devices[i].count;
				vrx_frame_t frame;
				CHECK(vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 2, 1024}));
				record_run(&b, &frame, plan);
				vrx_t2cmd_list_t list = {0};
				CHECK(vrx_frame_compile(&frame, &list, compile, NULL));
				one_run(&list, mode);
				vrx_validated_frame_t validated;
				const char           *error   = vrx_validate_commands(&b, &list, &validated);
				vrx_capabilities_t    caps    = vrx_backend_capabilities(&b);
				bool                  enabled = caps.indirect_first_instance && caps.max_indirect_draws >= (mode == VRX_INDIRECT_INDIVIDUAL ? 1u : SLOTS) && (mode != VRX_INDIRECT_COUNTED || caps.indirect_count);
				if (enabled) {
					CHECK(!error);
					Fixture fixture = {.mode = mode, .caps = caps};
					capture(&b, &validated, false);
					check_recording(&fixture);
					printf("Vulkan %s %s width=%u count=%u T2=1", names[mode],
					compile == VRX_COMPILE_REFERENCE ? "reference" : "optimized", caps.max_indirect_draws, caps.indirect_count);
					print_calls();
					capture(&b, &validated, true);
					Result trial = inspect(&recording, &fixture);
					CHECK(!trial.error && !trial.excess.field);
				} else {
					CHECK(error && !strcmp(error, "Unsupported VRX indirect run") && !recording.count);
					++rejected;
				}
				vrx_t2cmd_list_fini(&list);
				vrx_frame_fini(&frame);
				CHECK(vrx_backend_cancel(&b) && vrx_backend_fini(&b));
			}
		}
		vrx_plan_release(plan);
	}
	printf("Vulkan: %u unsupported runs rejected before replay\n", rejected);
	report_recordings();
}
