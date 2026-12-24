/* One renderer through a high water mark, a mostly-array frame, a
 * single array and a refill. Use the same probe with 7H and current. */
#include <device.h>
#include <inttypes.h>
#include <stdio.h>

static void measure(const char *scene, unsigned inputs, unsigned arrays, bool split)
{
	vrx_phase_desc_t phase = {0};
	vrx_pass_desc_t  pass  = {.color.clear = {0, 0, 1, 1}, .phases = &phase, .phase_count = 1};
	unsigned         limit = r->backend.max_instances_per_draw;
	if (split)
		r->backend.max_instances_per_draw = 3;
	assert(vrx_renderer_begin(r, &(vrx_frame_desc_t){&pass, 1}));
	vrx_encoder_t     e       = vrx_renderer_encoder(r, 0);
	vrx_geometry_t    mesh    = {.vertices = {vertices, 0, 24}, .vertex_stride = 8, .indices = {indices, 0, 6}, .index_format = VRX_INDEX_U16, .count = 3};
	vrx_render_draw_t draw    = {.pipeline = indexed, .material = materials[0]};
	unsigned          records = inputs + (split ? 4 : 0);
	vrx_gring_slice_t slice;
	for (unsigned i = 0; i < inputs; ++i) {
		if (!i || !split) {
			unsigned n = split ? records : 1;
			assert(vrx_renderer_alloc(r, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, n, {1, 64, 64}}, &slice));
			memset(slice.cpu_ptr, 0, n * 64);
			for (unsigned k = 0; k < n; ++k)
				((float *)slice.cpu_ptr)[k * 16] = 1;
		}
		vrx_buffer_slice_t part = slice.destination;
		part.byte_offset += split && i ? 64 * (i + 4) : 0;
		unsigned count = split && !i ? 5 : 1;
		part.byte_size = 64 * count;
		draw.sequence  = i;
		assert(vrx_render_indexed(e, draw, &(vrx_gcmd_indexed_t){mesh, part, count, VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE, slice.instance_owner}));
	}
	draw.pipeline = array;
	for (unsigned i = 0; i < arrays; ++i) {
		draw.sequence = inputs + i;
		assert(vrx_render_array(e, draw, &(vrx_gcmd_array_t){.geometry = {.vertices = mesh.vertices, .vertex_stride = 8, .count = 3}, .instance_count = 1, .model_matrix = {1}}));
	}
	assert(vrx_renderer_compile(r));
	const vrx_upload_plan_t   *p = r->backend.ring.uploads;
	const vrx_compile_stats_t *a = &r->commands.stats;
	assert(p->selection_count == inputs && p->used.owners == (split ? 1 : inputs));
	assert(p->selection_capacity == (!strcmp(scene, "large") ? 10000u : 10001u));
	assert(p->limits.max_uploads == (r->mode == VRX_COMPILE_REFERENCE ? 20003u : 10003u));
	assert(a->instances == records + arrays);
	unsigned tables = split ? (r->mode == VRX_COMPILE_REFERENCE ? inputs + 1 : (records + 2) / 3) : (r->mode == VRX_COMPILE_REFERENCE ? inputs : !!inputs);
	assert(a->emitted_draws == tables + arrays && p->table_count == tables);
	if (split) {
		/* The first input straddles two tables. A different valid address
		 * in the same reservation must fail before unmap. */
		const vrx_upload_request_t *table  = p->requests + p->producers.count + 1;
		vrx_instance_record_t      *record = (void *)vrx_record_address(&r->backend.ring, table->source_offset);
		assert(record->sequence == 0 && record->local_id == 3);
		vrx_instance_record_t saved = *record;
		record->byte_offset -= 64;
		void *mapping = r->backend.ring.mapped_base;
		assert(mapping && !vrx_renderer_submit(r) && r->backend.ring.mapped_base == mapping);
		*record = saved;
	}
	printf("%s,%u,%u,%u,%u,%zu,%zu,%zu,%zu,%" PRIu64 "\n", scene, inputs, arrays, records, tables,
	p->used.owners * sizeof(*p->owners), p->limits.max_uploads * sizeof(*p->owners),
	p->selection_count * sizeof(*p->selections), p->selection_capacity * sizeof(*p->selections), a->peak_bytes);
	assert(vrx_renderer_submit(r));
	r->backend.max_instances_per_draw = limit;
	uint8_t pixels[BYTES];
	if (device)
		download_sdl(device, target, download, pixels);
	else
		test_download(&images, pixels);
	static uint8_t reference[BYTES];
	if (!strcmp(scene, "large")) {
		unsigned green = 0;
		for (unsigned i = 0; i < BYTES; i += 4)
			green += pixels[i + 1] == 255;
		assert(green == 32);
		memcpy(reference, pixels, BYTES);
	}
	assert(!memcmp(reference, pixels, BYTES));
}

int main(int argc, char **argv)
{
	const float points[6] = {-.125f, -.125f, .125f, -.125f, 0, .125f};
	assert(argc == 3);
	open_device(!strcmp(argv[1], "vulkan"), atoi(argv[2]), points);
	check_bytes(r, device, download, (vrx_buffer_slice_t){vertices, 0, 24}, points);
	measure("large", 10000, 0, false);
	measure("mixed", 7, 9994, true);
	measure("array", 0, 1, false);
	measure("refill", 10000, 0, false);
	close_device();
}
