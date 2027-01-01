/* One plan, four root choices. Only the producer manifest is known to
 * partitioning. The two indexed lists share no instance reservation. */
#include "device.h"
#include "plan_inputs.h"
#include "../../../support/gpu/transfers.h"
#include <inttypes.h>
#include <stdio.h>

enum { MIB  = 1 << 20,
	STAGING = 3 * MIB,
	CHUNKS  = 64,
	MODELS  = 4096,
	PERIOD  = 20 };
enum { SHARED,
	FIXED,
	ADAPTIVE };
static const char           *names[]  = {"shared", "fixed", "adaptive"};
static const float           points[] = {-.125f, -.125f, .125f, -.125f, 0, .125f};
static vrx_execution_plan_t *plan;
static vrx_texture_view_t    color;
static const uint32_t        manifests[][3] = {
{MIB, MIB, MIB - MODELS},
{2 * MIB, MIB / 4, MIB / 4},
{MIB / 4, 2 * MIB, MIB / 4},
{MIB / 4, MIB / 4, 2 * MIB - MODELS},
{MIB / 4, MIB / 4, MIB}};

static vrx_execution_plan_t *definition(void)
{
	vrx_version_t       v[]      = {plan_buffer(1, 1, 24, VRX_IMPORTED_INITIALIZED), plan_buffer(2, 2, 6, VRX_IMPORTED_INITIALIZED),
	           plan_buffer(3, 3, MODELS, VRX_IMPORTED_INITIALIZED), plan_buffer(4, 4, MODELS, VRX_IMPORTED_INITIALIZED),
	           plan_image(5, 5, VRX_PRODUCED), plan_image(6, 5, VRX_PRODUCED), plan_image(7, 5, VRX_PRODUCED)};
	vrx_plan_buffer_t   rules[]  = {{1, {0, 8, 4}, 0}, {2, {0, 2, 2}, 0}, {3, {1, 64, 64}, 0}, {4, {1, 64, 64}, 0}};
	vrx_attachment_t    colors[] = {plan_color(0, 5), plan_color(5, 6), plan_color(0, 7)};
	vrx_render_group_t  render[3];
	vrx_work_t          work[3];
	vrx_access_t        inputs[3][3];
	vrx_logical_phase_t phases[3];
	vrx_logical_pass_t  passes[3];
	for (unsigned i = 0; i < 3; i++) {
		render[i]    = (vrx_render_group_t){.attachment_count = 1, .attachments = colors + i};
		inputs[i][0] = plan_read(1, VRX_ACCESS_VERTEX);
		inputs[i][1] = plan_read(2, VRX_ACCESS_INDEX);
		inputs[i][2] = plan_read(3 + i, VRX_ACCESS_STORAGE);
		work[i]      = (vrx_work_t){.id = i + 1, .render = render + i, .accesses = inputs[i], .access_count = i == 2 ? 0 : 3};
		phases[i]    = (vrx_logical_phase_t){i + 1, VRX_PHASE_STRICT, &work[i].id, 1};
		passes[i]    = (vrx_logical_pass_t){i + 1, phases + i, 1};
	}
	vrx_root_t     roots[]   = {{VRX_ROOT_EXPORT, 6}, {VRX_ROOT_EXPORT, 5}, {VRX_ROOT_EXPORT, 7}};
	vrx_root_set_t choices[] = {{roots, 1}, {roots + 1, 1}, {roots + 2, 1}, {0}};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = v, .version_count = 7, .buffers = rules, .buffer_count = 4, .work = work, .work_count = 3, .passes = passes, .pass_count = 3, .choices = choices, .choice_count = 4});
}

static void record(vrx_encoder_t e, const uint32_t bytes[3], unsigned seed, unsigned count)
{
	const vrx_allocation_kind_t kinds[] = {VRX_ALLOC_VERTEX, VRX_ALLOC_INDEX, VRX_ALLOC_STORAGE};
	for (unsigned j = 0; j < CHUNKS; j++) {
		for (unsigned a = 0; a < 3; a++) {
			if (a == 2 && j >= CHUNKS - 2) {
				unsigned view = j - (CHUNKS - 2);
				float   *data = vrx_graph_alloc(e, 3 + view, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, MODELS / 64, {1, 64, 64}});
				assert(data);
				memset(data, 0, MODELS);
				for (unsigned i = 0; i < MODELS / 64; i++) {
					data[16 * i]      = 1;
					data[16 * i + 12] = view ? .25f : -.25f;
				}
			} else {
				unsigned n = bytes[a] / CHUNKS;
				if (a == 2) {
					n = (bytes[a] - 2 * MODELS) / (CHUNKS - 2) & ~255u;
					if (j == CHUNKS - 3)
						n = bytes[a] - 2 * MODELS - j * n;
				}
				vrx_gring_slice_t slice;
				assert(vrx_renderer_alloc(r, &(vrx_allocation_t){kinds[a], 1, {0, n, 64}}, &slice));
				memset(slice.cpu_ptr, seed + 3 * j + a, n);
			}
		}
	}
	vrx_geometry_t mesh = {.vertices = {vertices, 0, 24}, .vertex_stride = 8, .indices = {indices, 0, 6}, .index_format = VRX_INDEX_U16, .count = 3};
	assert(vrx_graph_mesh(e, (vrx_mesh_t){1, 2}, &mesh));
	for (unsigned i = 0; i < 2; ++i)
		assert(vrx_graph_draw_indexed(e, &(vrx_graph_indexed_t){.id = i + 1, .bindings = {.pipeline = indexed, .material = materials[0]}, .mesh = {1, 2}, .instances = 3 + i, .instance_range.count = count}));
}

/* Compare every pixel and the three complete occupied ranges with the
 * reference run, including records in the slot's absolute coordinates. */
static void readback(FILE *ref, bool save, unsigned seed, unsigned choice, unsigned slot, const uint32_t bytes[3], unsigned tables)
{
	uint8_t pixels[BYTES], expected[BYTES];
	if (device)
		download_sdl(device, target, download, pixels);
	else
		test_download(&images, pixels);
	if (save)
		assert(fwrite(pixels, BYTES, 1, ref) == 1);
	else
		assert(fread(expected, BYTES, 1, ref) == 1 && !memcmp(expected, pixels, BYTES));
	if (choice == 3)
		return;
	unsigned green = 0;
	for (unsigned i = 0; i < BYTES; i += 4) {
		assert(!pixels[i] && pixels[i + 3] == 255 && pixels[i + 1] + pixels[i + 2] == 255);
		green += pixels[i + 1] == 255;
	}
	assert(green == (choice == 0 ? 64u : choice == 1 ? 32u :
	                                                   0u));
	const vrx_upload_plan_t *p = r->backend.ring.uploads;
	for (unsigned i = 0; i < p->used.count; i++) {
		const vrx_upload_request_t *req = p->requests + i;
		unsigned                    a   = req->arena;
		for (unsigned at = 0; at < req->bytes; at += BYTES) {
			unsigned size = SDL_min(req->bytes - at, BYTES);
			if (i < 3 * CHUNKS && i % 3 == 2 && i / 3 >= CHUNKS - 2) {
				float models[MODELS / 4] = {0};
				for (unsigned j = 0; j < MODELS / 64; j++) {
					models[16 * j]      = 1;
					models[16 * j + 12] = i / 3 == CHUNKS - 1 ? .25f : -.25f;
				}
				memcpy(expected, models, MODELS);
			} else if (i >= 3 * CHUNKS) {
				vrx_instance_record_t records[MODELS / 64] = {0};
				for (unsigned j = 0; j < size / 16; j++)
					records[j].byte_offset = slot * 2 * MIB + bytes[2] - 2 * MODELS + (i - 3 * CHUNKS) * MODELS + j * 64;
				memcpy(expected, records, size);
			} else
				memset(expected, seed + i, size);
			check_bytes(r, device, download, (vrx_buffer_slice_t){p->buffers[a], req->destination_offset + at, size}, expected);
		}
	}
	assert(p->used.count == 3 * CHUNKS + tables);
}

static void frame(unsigned k, unsigned policy, FILE *ref)
{
	unsigned               phase = k % 5, choice = (k / 5) % 4, count = 1 + (k * 37) % 64;
	const uint32_t        *bytes  = manifests[phase];
	unsigned               total  = bytes[0] + bytes[1] + bytes[2];
	unsigned               tables = choice < 2 ? 2 - choice : 0, records = tables * count * 16;
	bool                   rejected = false, failed = false;
	uint64_t               start = SDL_GetTicksNS(), select = 0;
	vrx_gring_allocator_t *ring = &r->backend.ring;
	transfers = regions = 0;
	for (;;) {
		assert(vrx_renderer_begin_plan(r, plan, choice, color));
		vrx_encoder_t e = vrx_renderer_encoder(r, 0);
		if (policy != SHARED && !failed) {
			uint64_t           t      = SDL_GetTicksNS();
			vrx_quota_result_t result = vrx_partition_uploads(ring, bytes, policy == ADAPTIVE);
			select                    = SDL_GetTicksNS() - t;
			assert(result != VRX_QUOTA_ERROR);
			rejected = result == VRX_QUOTA_REJECTED;
		}
		record(e, bytes, k, count);
		if (vrx_renderer_compile(r))
			break;
		/* An accepted fixed manifest can strand space in the first
		 * two partitions. Include complete re-recording in latency. */
		assert(policy == FIXED && !failed && phase == 4 && tables && !rejected);
		assert(ring->uploads->used.count == 3 * CHUNKS && !r->commands.head && !transfers);
		assert(vrx_renderer_cancel(r));
		failed = true;
	}
	unsigned slot = ring->frame_index;
	assert(vrx_renderer_submit(r));
	if (device)
		assert(SDL_WaitForGPUIdle(device));
	else
		assert(vkQueueWaitIdle(images.queue) == VK_SUCCESS);
	uint64_t            latency = SDL_GetTicksNS() - start;
	vrx_compile_stats_t s       = vrx_renderer_stats(r).compile;
	vrx_upload_stats_t  u       = s.uploads;
	assert(rejected == (policy == FIXED && phase >= 1 && phase <= 3));
	assert(failed == (policy == FIXED && phase == 4 && tables));
	assert(s.live_groups == (choice == 0 ? 2u : choice == 3 ? 0u :
	                                                          1u));
	assert(u.reservations == 3 * CHUNKS && u.useful_bytes == total && u.entry_bytes == (choice == 3 ? 0 : total));
	assert(u.tables == tables && u.table_bytes == records && u.occupied_bytes == total + records);
	assert(transfers == u.entry_bytes + records && s.transferred_bytes == transfers);
	assert(regions == s.emitted_copies && regions == (choice == 3 ? 0u : ring->uploads->partitioned ? 3u :
	                                                                                                  3 * CHUNKS));
	if (ref)
		readback(ref, policy == SHARED, k, choice, slot, bytes, tables);
	else
		printf("%s,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%zu,%zu,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
		names[policy], k, phase, choice, slot, rejected, failed, STAGING - u.occupied_bytes, u.useful_bytes, u.entry_bytes, u.table_bytes,
		regions, transfers, select, s.allocate_ns, s.compile_ns, latency);
}

int main(int argc, char **argv)
{
	assert(argc == 3);
	bool audit = !strcmp(argv[2], "audit");
	open_configured_device(!strcmp(argv[1], "vulkan"), points, (vrx_renderer_desc_t){.limits = {STAGING, 2 * MIB, 2 * MIB, 2 * MIB, 256}, .encoders = {1, 8, 4096}}, audit);
	plan = definition();
	if (!plan)
		fprintf(stderr, "%s\n", vrx_logical_error());
	assert(plan);
	color     = (vrx_texture_view_t){vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	FILE *ref = audit ? tmpfile() : NULL;
	assert(!audit || ref);
	puts("policy,frame,manifest,choice,slot,rejected,failed,unused_B,producer_B,entry_B,records_B,regions,transfer_B,plan_ns,allocate_ns,compile_ns,latency_ns");
	for (unsigned i = 0; i < 3; i++) {
		if (audit)
			rewind(ref);
		unsigned policy = !strcmp(argv[2], "reverse") ? 2 - i : i;
		for (unsigned k = 0; k < (audit ? PERIOD : 26 * PERIOD); k++)
			frame(k, policy, ref);
	}
	if (ref)
		assert(!fclose(ref));
	vrx_plan_release(plan);
	close_device();
}
