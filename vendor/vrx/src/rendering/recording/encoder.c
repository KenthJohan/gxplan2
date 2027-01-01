#include "packet.h"
#include "../attachment.h"
#include "../resources/registry.h"
#include "declarations.h"
#include "../../core/array.h"
#include <stdlib.h>
#include <string.h>

void vrx_frame_fini(vrx_frame_t *frame)
{
	vrx_recording_t *r = frame->recording;
	if (!r)
		return;
	for (size_t w = 0; w < r->limits.workers; ++w) {
		free(r->workers[w].arena);
		free(r->workers[w].log);
	}
	free(r->workers);
	free(r->phases);
	vrx_plan_frame_release(&r->plan);
	free(r->joined);
	free(r);
	frame->recording = NULL;
}

bool vrx_frame_init(vrx_frame_t *frame, const vrx_encoder_desc_t *desc)
{
	if (!frame)
		return false;
	frame->recording = NULL;
	if (!desc || !desc->workers || desc->workers > SIZE_MAX / sizeof(vrx_worker_t) ||
	    !desc->draws || desc->draws > UINT32_MAX / desc->workers || !desc->payload_bytes ||
	    desc->draws > (SIZE_MAX - desc->payload_bytes) / sizeof(vrx_packet_t))
		return false;
	vrx_recording_t *r = calloc(1, sizeof(*r));
	if (!r)
		return false;
	void *workers;
	if (posix_memalign(&workers, 64, desc->workers * sizeof(*r->workers))) {
		free(r);
		return false;
	}
	r->workers       = workers;
	frame->recording = r;
	r->limits        = *desc;
	size_t size      = desc->payload_bytes + desc->draws * sizeof(vrx_packet_t);
	for (size_t w = 0; w < desc->workers; ++w) {
		r->workers[w] = (vrx_worker_t){.owner = r, .arena = malloc(size)};
		if (!r->workers[w].arena) {
			r->limits.workers = w;
			vrx_frame_fini(frame);
			return false;
		}
	}
	return true;
}

static bool declare_passes(vrx_recording_t *r, vrx_upload_plan_t *plan, const vrx_frame_desc_t *desc)
{
	if (!desc || !desc->passes || !desc->pass_count || desc->pass_count > 256)
		return false;
	bool stored[VRX_MAX_WINDOW_TARGETS] = {0};
	plan->check_draws                   = false;
	uint32_t total                      = 0;
	uint16_t lookup[256]                = {0};
	for (uint32_t i = 0; i < desc->pass_count; ++i) {
		const vrx_pass_desc_t *pass   = desc->passes + i;
		unsigned               target = vrx_binding_slot(pass->target.id);
		if (pass->target.id) {
			if (!r->bindings || target >= VRX_MAX_WINDOW_TARGETS || r->bindings->windows[target].id != pass->target.id)
				return false;
			plan->check_draws |= target != 0;
		} else if (r->bindings && r->bindings->windowed && !r->bindings->windows[0].id)
			return false;
		if (pass->id > UINT8_MAX || lookup[pass->id] || !vrx_color_actions(pass->color, stored[target]) ||
		    pass->phase_count > 65536u - total || (pass->phase_count && !pass->phases))
			return false;
		stored[target]   = pass->color.store == VRX_STORE;
		lookup[pass->id] = i + 1;
		total += pass->phase_count;
		for (uint32_t j = 0; j < pass->phase_count; ++j)
			if ((unsigned)pass->phases[j].order > VRX_PHASE_UNORDERED)
				return false;
	}
	vrx_array_result_t phases = vrx_array_reserve(r->phases, &r->phase_capacity, total, 0, sizeof(*r->phases));
	if (phases.error)
		return false;
	r->phases = phases.data;
	memcpy(r->lookup, lookup, sizeof(lookup));
	r->passes      = plan->passes;
	r->pass_count  = desc->pass_count;
	r->group_count = 0;
	for (uint32_t i = 0; i < desc->pass_count; ++i) {
		const vrx_pass_desc_t *pass = desc->passes + i;
		plan->passes[i]             = (vrx_pass_t){pass->color, vrx_binding_slot(pass->target.id), r->group_count, pass->phase_count};
		if (pass->phase_count)
			memcpy(r->phases + r->group_count, pass->phases, pass->phase_count * sizeof(*r->phases));
		r->group_count += pass->phase_count;
	}
	return true;
}

static bool begin(vrx_frame_t *frame, vrx_resources_t *resources, vrx_gring_allocator_t *ring, const vrx_frame_desc_t *desc, const vrx_texture_view_t *graph)
{
	if (!frame || !frame->recording || !ring)
		return false;
	vrx_recording_t *r = frame->recording;
	if (!vrx_registry_active(resources, ring, ring->generation) || !ring->mapped_base ||
	    ring->uploads->state != VRX_MAPPED || !(graph ? vrx_graph_reset(r, *graph) : declare_passes(r, ring->uploads, desc)))
		return false;
	if (r->plan.plan)
		vrx_plan_frame_release(&r->plan);
	r->graph = graph != NULL;
	if (graph) {
		r->passes                  = NULL;
		ring->uploads->check_draws = true;
	}
	ring->uploads->state = VRX_RECORDING;
	r->resources         = resources;
	r->generation        = ring->generation;
	r->ring              = ring;
	for (size_t w = 0; w < r->limits.workers; ++w) {
		r->workers[w].bytes = 0;
		r->workers[w].count = 0;
	}
	return true;
}

bool vrx_frame_begin(vrx_frame_t *frame, vrx_resources_t *resources, vrx_gring_allocator_t *ring, const vrx_frame_desc_t *desc)
{
	return begin(frame, resources, ring, desc, NULL);
}

bool vrx_frame_begin_graph(vrx_frame_t *frame, vrx_resources_t *resources, vrx_gring_allocator_t *ring, vrx_texture_view_t target)
{
	return begin(frame, resources, ring, NULL, &target);
}

bool vrx_frame_begin_plan(vrx_frame_t *frame, vrx_resources_t *resources, vrx_gring_allocator_t *ring,
vrx_execution_plan_t *plan, uint32_t choice, vrx_texture_view_t target)
{
	vrx_plan_frame_t selection = vrx_plan_frame_acquire(plan, choice);
	if (!selection.plan)
		return false;
	if (!begin(frame, resources, ring, NULL, &target)) {
		vrx_plan_frame_release(&selection);
		return false;
	}
	frame->recording->plan = selection;
	return true;
}

vrx_encoder_t vrx_frame_encoder(const vrx_frame_t *frame, size_t worker)
{
	if (!frame || !frame->recording || worker >= frame->recording->limits.workers)
		return (vrx_encoder_t){0};
	return (vrx_encoder_t){frame->recording->workers + worker, frame->recording->generation};
}

static _Thread_local const char *draw_error;

const char *vrx_encoder_error(void)
{
	return draw_error;
}

void *vrx_reject(const char *reason)
{
	draw_error = reason;
	return NULL;
}

/* Specialize tag, payload size and binding ownership at each typed
 * entry point. Keep graph lookup off the explicit draw path. */
static inline __attribute__((always_inline)) void *reserve_packet(vrx_encoder_t encoder, vrx_draw_t draw, const vrx_render_draw_t *managed, vrx_packet_type_t tag, size_t size,
const vrx_geometry_t *geometry, const vrx_buffer_slice_t *instances)
{
	vrx_worker_t *w = encoder.worker;
	if (!w || !encoder.generation)
		return vrx_reject("Unavailable VRX encoder");
	vrx_recording_t *r = w->owner;
	if (encoder.generation != r->generation || r->ring->uploads->state != VRX_RECORDING || !r->ring->mapped_base)
		return vrx_reject("Expired VRX encoder");
	if (draw.pipeline > UINT16_MAX || draw.material > UINT16_MAX ||
	    (draw.flags & ~(VRX_BOUNDARY_BEFORE | VRX_SIDE_EFFECT)))
		return vrx_reject("Invalid VRX draw metadata");
	if (w->count == r->limits.draws)
		return vrx_reject("VRX worker draw budget exhausted");
	if (size > r->limits.payload_bytes - (w->bytes - w->count * sizeof(vrx_packet_t)))
		return vrx_reject("VRX worker payload budget exhausted");
	if (r->graph || draw.pass > UINT8_MAX || !r->lookup[draw.pass])
		return vrx_reject("Invalid VRX draw metadata");
	const vrx_pass_t *pass = r->passes + r->lookup[draw.pass] - 1;
	if (draw.phase >= pass->phase_count)
		return vrx_reject("Invalid VRX phase");
	uint32_t        group = pass->first_phase + draw.phase;
	vrx_bindings_t *b     = r->bindings;
	if (!!managed != !!b)
		return vrx_reject("Invalid VRX encoder type");
	if (managed && (!managed->pipeline.id || !managed->material.id ||
	                b->pipelines.live[draw.pipeline] != managed->pipeline.id || b->materials.live[draw.material] != managed->material.id))
		return vrx_reject("Invalid VRX pipeline or material handle");
	if (!vrx_registry_pin(r->resources, encoder.generation, geometry, instances))
		return vrx_reject("Invalid VRX geometry or instance handle");
	if (managed) {
		vrx_pool_pin(&b->pipelines, draw.pipeline);
		vrx_pool_pin(&b->materials, draw.material);
	}
	vrx_packet_t *packet = (vrx_packet_t *)(w->arena + w->bytes);
	*packet              = (vrx_packet_t){draw.sequence, draw.depth, group, draw.pipeline, draw.material, tag, draw.flags};
	w->bytes += sizeof(*packet) + size;
	++w->count;
	return packet + 1;
}

static inline vrx_draw_t compact(vrx_render_draw_t draw)
{
	return (vrx_draw_t){draw.pass, draw.phase, vrx_binding_slot(draw.pipeline.id), vrx_binding_slot(draw.material.id), draw.depth, draw.sequence, draw.flags};
}

static inline __attribute__((always_inline)) bool record_indexed(vrx_encoder_t encoder, vrx_draw_t draw, const vrx_render_draw_t *managed, const vrx_gcmd_indexed_t *cmd)
{
	if (!cmd) {
		draw_error = "Missing VRX draw payload";
		return false;
	}
	if (cmd->instance_owner >= VRX_RESIDENT_OWNER || (cmd->flags & ~(VRX_GCMD_INDEXED_BATCHABLE | VRX_GCMD_INDEXED_LOGICAL_IDS))) {
		draw_error = "Invalid VRX instance owner or indexed flags";
		return false;
	}
	vrx_indexed_packet_t *out = reserve_packet(encoder, draw, managed, VRX_INDEXED, sizeof(*out), &cmd->geometry, &cmd->instances);
	if (!out)
		return false;
	*out = (vrx_indexed_packet_t){cmd->geometry, cmd->instances.byte_offset, cmd->instances.byte_size, cmd->instance_count, cmd->instance_owner, cmd->flags};
	return true;
}

static inline __attribute__((always_inline)) bool record_array(vrx_encoder_t encoder, vrx_draw_t draw, const vrx_render_draw_t *managed, const vrx_gcmd_array_t *cmd)
{
	if (!cmd) {
		draw_error = "Missing VRX draw payload";
		return false;
	}
	vrx_gcmd_array_t *out = reserve_packet(encoder, draw, managed, VRX_ARRAY, sizeof(*out), &cmd->geometry, NULL);
	if (!out)
		return false;
	*out = *cmd;
	return true;
}

bool vrx_encoder_indexed(vrx_encoder_t encoder, vrx_draw_t draw, const vrx_gcmd_indexed_t *cmd)
{
	return record_indexed(encoder, draw, NULL, cmd);
}

bool vrx_render_indexed(vrx_encoder_t encoder, vrx_render_draw_t draw, const vrx_gcmd_indexed_t *cmd)
{
	return record_indexed(encoder, compact(draw), &draw, cmd);
}

bool vrx_encoder_array(vrx_encoder_t encoder, vrx_draw_t draw, const vrx_gcmd_array_t *cmd)
{
	return record_array(encoder, draw, NULL, cmd);
}

bool vrx_render_array(vrx_encoder_t encoder, vrx_render_draw_t draw, const vrx_gcmd_array_t *cmd)
{
	return record_array(encoder, compact(draw), &draw, cmd);
}
