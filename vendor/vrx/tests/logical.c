/* Only the portable public API. The numeric buffer handles stand in for
 * allocations owned by the application, never submitted to a device. */
#include "variable_work.h"
#include <assert.h>

static void variable_output(void)
{
	vrx_version_t      versions[4];
	vrx_logical_desc_t d = visibility_desc(versions, (vrx_buffer_slice_t){{1009}, 64, 64});
	vrx_logical_t     *l = vrx_logical_build(&d);
	assert(l && l->groups[0].phase == 701 && l->groups[0].pass == 400);
	const vrx_work_group_t *reader = &l->groups[0], *writer = &l->groups[1];
	assert(reader->work->id == DRAW_VISIBLE && reader->access_count == 2);
	assert(reader->accesses[0].role == VRX_ACCESS_INDIRECT && reader->accesses[1].intent == VRX_READ_PREFIX);
	assert(writer->work->id == CULL && writer->access_count == 4 && writer->work->scratch_bytes == 256);
	assert(writer->accesses[0].role == VRX_ACCESS_UNIFORM);
	assert(reader->requirements == (VRX_REQUIRE_INDIRECT | VRX_REQUIRE_INDIRECT_COUNT));
	assert(writer->requirements == VRX_REQUIRE_COMPUTE && !writer->work->unordered);
	const vrx_access_t *count = &writer->accesses[1], *overflow = &writer->accesses[2], *records = &writer->accesses[3];
	assert(count->intent == VRX_WRITE && count->version == reader->accesses[1].count && count->range.buffer.byte_size == 4);
	assert(overflow->intent == VRX_WRITE && overflow->version == d.roots[0].version && overflow->range.buffer.byte_size == 4);
	assert(records->intent == VRX_WRITE_PREFIX && records->version == reader->accesses[1].version);
	assert(records->count == VISIBLE_COUNT && records->range.buffer.byte_size == CAPACITY * RECORD_BYTES);
	vrx_logical_free(l);

	vrx_work_t work[]    = {visibility_work[0], visibility_work[1]};
	d.work               = work;
	vrx_access_t reads[] = {visible_reads[0], visible_reads[1]};
	work[0].accesses     = reads;
	reads[1].intent      = VRX_READ;
	reads[1].count       = 0;
	assert(!vrx_logical_build(&d)); /* A stale suffix cannot be read. */
	reads[1]       = visible_reads[1];
	reads[1].count = OVERFLOW;
	assert(!vrx_logical_build(&d));
	reads[1]         = visible_reads[1];
	reads[0].version = OVERFLOW;
	assert(!vrx_logical_build(&d)); /* Count must actually be consumed. */
	reads[0]     = visible_reads[0];
	d.root_count = 0;
	assert(!vrx_logical_build(&d));
	d.root_count   = 1;
	vrx_prefix_t p = visibility;
	work[1].prefix = &p;
	p.capacity     = UINT32_MAX;
	assert(!vrx_logical_build(&d));
	p          = visibility;
	p.overflow = p.count;
	assert(!vrx_logical_build(&d));
	p                         = visibility;
	work[1].scratch_alignment = 3;
	assert(!vrx_logical_build(&d));
	work[1].scratch_alignment           = 16;
	versions[3].extent.buffer.buffer.id = 0;
	assert(!vrx_logical_build(&d)); /* An import needs initialized backing. */
}

static void two_views(void)
{
	vrx_texture_handle_t image = vrx_texture_identity(), target = vrx_texture_identity();
	assert(image.id && target.id && image.id != target.id);
	vrx_texture_view_t full       = {image, 0, 5, 0, 4, VRX_ASPECT_COLOR};
	vrx_texture_view_t color      = {target, 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_texture_view_t samples[]  = {{image, 1, 2, 1, 2, VRX_ASPECT_COLOR}, {image, 2, 2, 2, 2, VRX_ASPECT_COLOR}};
	vrx_version_id_t   shared     = UINT64_C(1) << 40;
	vrx_version_t      versions[] = {
    {.id = shared, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = full}},
    {.id = 7, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = color}},
    {.id = 8, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = color}},
    {.id = 10, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {{501}, 32, 96}}},
    {.id = 11, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {{600}, 0, 16}}},
    {.id = 12, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {{720}, 128, 128}}}};
	vrx_logical_draw_t a    = {.geometry = {.vertices = {{501}, 40, 24}, .indices = {{600}, 2, 6}, .index_format = VRX_INDEX_U16, .vertex_stride = 8, .count = 3},
	   .vertices                         = 10,
	   .indices                          = 11,
	   .instances                        = {{720}, 128, 128},
	   .instance_stride                  = 64,
	   .instance_version                 = 12,
	   .instance_count                   = 1,
	   .material                         = {samples, 1},
	   .samples                          = &shared};
	vrx_logical_draw_t b    = a;
	b.instances.byte_offset = 192;
	b.instances.byte_size   = 64;
	b.material.views++;
	vrx_attachment_t load   = {.view = color, .load = VRX_LOAD, .input = 7, .output = 8};
	vrx_attachment_t clear  = {.view = color, .load = VRX_CLEAR, .output = 7};
	vrx_work_t       work[] = {
    {.id = 5, .kind = VRX_WORK_RENDER, .render = &(vrx_render_group_t){&load, 1, &a, 1}},
    {.id = 710, .kind = VRX_WORK_RENDER, .render = &(vrx_render_group_t){&clear, 1, &b, 1}}};
	vrx_logical_phase_t phases[] = {{57, VRX_PHASE_STRICT, (vrx_work_id_t[]){5}, 1}, {6, VRX_PHASE_OPAQUE, (vrx_work_id_t[]){710}, 1}};
	vrx_logical_pass_t  passes[] = {{17, phases, 1}, {3, phases + 1, 1}};
	vrx_logical_desc_t  d        = {.versions = versions, .version_count = 6, .passes = passes, .pass_count = 2, .work = work, .work_count = 2, .roots = &(vrx_root_t){VRX_ROOT_PRESENT, 8}, .root_count = 1};
	b.instance_count             = 2;
	assert(!vrx_logical_build(&d));
	b.instance_count   = 1;
	b.instance_version = 0;
	assert(!vrx_logical_build(&d));
	b.instance_version = 12;
	b.instance_stride  = 0;
	assert(!vrx_logical_build(&d));
	b.instance_stride = 48;
	assert(!vrx_logical_build(&d));
	b.instance_stride = 64;
	for (unsigned i = 0; i < 2; ++i) {
		vrx_logical_t *l = vrx_logical_build(&d);
		assert(l);
		const vrx_work_group_t *consumer = &l->groups[i], *producer = &l->groups[1 - i];
		assert(consumer->phase == 57 && consumer->pass == 17 && consumer->access_count == 6);
		assert(producer->phase == 6 && producer->pass == 3 && producer->access_count == 5);
		const vrx_access_t *x = consumer->accesses, *y = producer->accesses;
		assert(x[0].role == VRX_ACCESS_ATTACHMENT && x[0].intent == VRX_READ && x[0].version == y[0].version);
		assert(x[1].version == 8 && x[1].intent == VRX_WRITE && y[0].intent == VRX_WRITE);
		assert(x[2].role == VRX_ACCESS_VERTEX && x[2].range.buffer.byte_offset == 40);
		assert(x[3].role == VRX_ACCESS_INDEX && x[3].range.buffer.byte_size == 6);
		assert(x[4].role == VRX_ACCESS_STORAGE && x[4].range.buffer.byte_size == 64 && !vrx_regions_overlap(x[4].range, y[3].range));
		assert(x[5].role == VRX_ACCESS_SAMPLED && x[5].version == shared && y[4].version == shared);
		assert(vrx_regions_overlap(x[5].range, y[4].range));
		vrx_graph_t *graph = vrx_graph_build(l);
		assert(graph && graph->live_count == 2 && graph->dependency_count == 1);
		assert(graph->schedule[0] == producer && graph->schedule[1] == consumer);
		assert(graph->dependencies[0].reasons == (VRX_DEP_RAW | VRX_DEP_WAW));
		vrx_graph_free(graph);
		vrx_logical_free(l);
		vrx_work_t swap         = work[0];
		work[0]                 = work[1];
		work[1]                 = swap;
		vrx_logical_pass_t pass = passes[0];
		passes[0]               = passes[1];
		passes[1]               = pass;
	}
	load.input = 0;
	assert(!vrx_logical_build(&d));
	load.input  = 7;
	clear.input = 8;
	assert(!vrx_logical_build(&d));
	clear.input        = 0;
	samples[0].texture = target;
	assert(!vrx_logical_build(&d));
	samples[0].texture   = image;
	samples[0].first_mip = UINT32_MAX;
	assert(!vrx_logical_build(&d));
	samples[0].first_mip = 1;
	a.material.views     = NULL;
	assert(!vrx_logical_build(&d));
	a.material.views = samples;
	phases[1].id     = phases[0].id;
	assert(!vrx_logical_build(&d));
	phases[1].id = 6;
	passes[1].id = passes[0].id;
	assert(!vrx_logical_build(&d));
	passes[1].id = 3;
	a.flags      = VRX_SIDE_EFFECT;
	assert(!vrx_logical_build(&d));
	work[0].observable = true;
	vrx_logical_t *l   = vrx_logical_build(&d);
	assert(l);
	vrx_logical_free(l);
}

static void group_boundaries(void)
{
	vrx_texture_view_t target     = {vrx_texture_identity(), 0, 1, 0, 1, VRX_ASPECT_COLOR};
	vrx_version_t      versions[] = {
    {.id = 4, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = target}},
    {.id = 5, .extent = {.kind = VRX_TEXTURE_RANGE, .texture = target}},
    {.id = 6, .extent = {.kind = VRX_BUFFER_RANGE, .buffer.byte_size = 12}},
    {.id = 7, .extent = {.kind = VRX_BUFFER_RANGE, .buffer.byte_size = 4}}};
	vrx_attachment_t   load    = {.view = target, .load = VRX_LOAD, .input = 4, .output = 5, .store = VRX_STORE_DISCARD};
	vrx_logical_draw_t draws[] = {
	{.geometry = {.vertices.byte_size = 12, .vertex_stride = 4, .count = 3}, .vertices = 6},
	{.geometry = {.vertices.byte_size = 12, .vertex_stride = 4, .count = 3}, .vertices = 6, .flags = VRX_BOUNDARY_BEFORE}};
	vrx_render_group_t render[] = {{&load, 1, draws, 1}, {NULL, 0, draws + 1, 1}};
	vrx_access_t       effect   = {.version = 7, .role = VRX_ACCESS_STORAGE, .intent = VRX_WRITE, .stage = VRX_STAGE_FRAGMENT};
	vrx_work_t         work[]   = {
    {.id = 3, .kind = VRX_WORK_RENDER, .render = render + 1, .accesses = &effect, .access_count = 1},
    {.id = 9, .kind = VRX_WORK_RENDER, .render = render}};
	vrx_work_id_t       groups[] = {9, 3};
	vrx_logical_phase_t phase    = {101, VRX_PHASE_FRONT_TO_BACK, groups, 2};
	vrx_logical_desc_t  d        = {.versions = versions, .version_count = 4, .passes = &(vrx_logical_pass_t){77, &phase, 1}, .pass_count = 1, .work = work, .work_count = 2};
	render[0].draw_count         = 2;
	assert(!vrx_logical_build(&d)); /* A cut requires its own work ID. */
	draws[1].flags = VRX_SIDE_EFFECT;
	assert(!vrx_logical_build(&d));
	render[0].draw_count = 1;
	vrx_logical_t *l     = vrx_logical_build(&d);
	assert(l && l->groups[0].observable && !l->groups[1].observable);
	assert(l->groups[1].accesses[0].version == 4 && l->groups[1].accesses[1].intent == VRX_MAY_WRITE);
	assert(l->groups[0].phase == 101 && l->groups[1].phase == 101);
	assert(l->groups[0].accesses[0].stage == VRX_STAGE_FRAGMENT && l->groups[1].access_count == 3);
	vrx_logical_free(l);
	groups[0] = 3;
	assert(!vrx_logical_build(&d)); /* A render group belongs to one boundary. */
}

static void copies_and_effects(void)
{
	vrx_texture_view_t depth = {vrx_texture_identity(), 1, 2, 3, 4, VRX_ASPECT_DEPTH};
	vrx_region_t       x = {.kind = VRX_TEXTURE_RANGE, .texture = depth}, y = x;
	y.texture.aspects = VRX_ASPECT_STENCIL;
	assert(!vrx_regions_overlap(x, y));
	y.texture.aspects |= VRX_ASPECT_DEPTH;
	assert(vrx_regions_overlap(x, y));
	y.texture.first_layer = 7;
	assert(!vrx_regions_overlap(x, y));
	y.texture.first_layer = 6;
	y.texture.first_mip   = 3;
	assert(!vrx_regions_overlap(x, y));
	vrx_version_t versions[] = {
	{.id = 6, .origin = VRX_IMPORTED_INITIALIZED, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {{55}, 0, 256}}},
	{.id = 7, .extent = {.kind = VRX_BUFFER_RANGE, .buffer = {{55}, 0, 256}}}, {.id = 8, .extent = x}};
	vrx_access_t copy[] = {
	{.version = 6, .stage = VRX_STAGE_TRANSFER, .role = VRX_ACCESS_TRANSFER, .range = {.kind = VRX_BUFFER_RANGE, .buffer.byte_size = 64}},
	{.version = 7, .stage = VRX_STAGE_TRANSFER, .role = VRX_ACCESS_TRANSFER, .intent = VRX_WRITE, .range = {.kind = VRX_BUFFER_RANGE, .buffer = {.byte_offset = 128, .byte_size = 64}}}};
	vrx_access_t effect[] = {
	{.version = 7, .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_STORAGE, .range = copy[1].range},
	{.version = 8, .stage = VRX_STAGE_COMPUTE, .role = VRX_ACCESS_STORAGE, .intent = VRX_MAY_WRITE}};
	vrx_work_t work[] = {
	{.id = 15, .kind = VRX_WORK_COMPUTE, .accesses = effect, .access_count = 2, .observable = true, .unordered = true},
	{.id = 4, .kind = VRX_WORK_COPY, .accesses = copy, .access_count = 2}};
	vrx_edge_t         edge = {4, 15};
	vrx_logical_desc_t d    = {.versions = versions, .version_count = 3, .work = work, .work_count = 2, .edges = &edge, .edge_count = 1, .roots = &(vrx_root_t){VRX_ROOT_EXPORT, 7}, .root_count = 1};
	vrx_logical_t     *l    = vrx_logical_build(&d);
	assert(l && !l->groups[0].phase && l->groups[0].observable);
	assert(l->groups[0].requirements == (VRX_REQUIRE_COMPUTE | VRX_REQUIRE_STORAGE_IMAGE));
	assert(l->groups[0].accesses[1].intent == VRX_MAY_WRITE);
	assert(vrx_regions_overlap(l->groups[1].accesses[1].range, l->groups[0].accesses[0].range));
	assert(!vrx_regions_overlap(l->groups[1].accesses[0].range, l->groups[0].accesses[0].range));
	vrx_logical_free(l);
	edge.before = 88;
	assert(!vrx_logical_build(&d));
	edge.before     = 4;
	copy[1].version = 6;
	assert(!vrx_logical_build(&d));
	copy[1].version                  = 7;
	copy[1].range.buffer.byte_offset = 193;
	assert(!vrx_logical_build(&d));
	copy[1].range.buffer.byte_offset = 128;
	effect[0].stage                  = VRX_STAGE_FRAGMENT;
	assert(!vrx_logical_build(&d));
	effect[0].stage = VRX_STAGE_COMPUTE;
	work[0].id      = 4;
	assert(!vrx_logical_build(&d));
	work[0].id     = 15;
	versions[1].id = 6;
	assert(!vrx_logical_build(&d));
}

int main(void)
{
	variable_output();
	two_views();
	group_boundaries();
	copies_and_effects();
}
