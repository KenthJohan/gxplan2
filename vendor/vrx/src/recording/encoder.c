#include "packet.h"
#include "../attachment.h"
#include "../resources/registry.h"
#include "../resources/versions.h"
#include <stdlib.h>
#include <string.h>

void vrx_frame_fini(vrx_frame_t *frame)
{
	vrx_recording_t *r = frame->recording;
	if (!r)
		return;
	for (size_t w = 0; w < r->limits.workers; ++w)
		free(r->workers[w].arena);
	free(r->workers);
	free(r->phases);
	free(r->work);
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

static bool declare_passes(vrx_recording_t *r, const vrx_frame_desc_t *desc)
{
	if (!desc || !desc->passes || !desc->pass_count || desc->pass_count > 256)
		return false;
	bool     stored      = false;
	uint32_t total       = 0;
	uint16_t lookup[256] = {0};
	for (uint32_t i = 0; i < desc->pass_count; ++i) {
		const vrx_pass_desc_t *pass = desc->passes + i;
		if (pass->id > UINT8_MAX || lookup[pass->id] || !vrx_color_valid(pass->color, stored) ||
		    pass->phase_count > 65536u - total || (pass->phase_count && !pass->phases))
			return false;
		stored           = pass->color.store == VRX_STORE;
		lookup[pass->id] = i + 1;
		total += pass->phase_count;
		for (uint32_t j = 0; j < pass->phase_count; ++j)
			if ((unsigned)pass->phases[j].order > VRX_PHASE_UNORDERED)
				return false;
	}
	if (total > r->phase_capacity) {
		vrx_phase_desc_t *phases = realloc(r->phases, total * sizeof(*phases));
		if (!phases)
			return false;
		r->phases         = phases;
		r->phase_capacity = total;
	}
	memcpy(r->lookup, lookup, sizeof(lookup));
	r->pass_count  = desc->pass_count;
	r->group_count = 0;
	for (uint32_t i = 0; i < desc->pass_count; ++i) {
		const vrx_pass_desc_t *pass = desc->passes + i;
		r->passes[i]                = (vrx_pass_t){pass->color, r->group_count, pass->phase_count};
		if (pass->phase_count)
			memcpy(r->phases + r->group_count, pass->phases, pass->phase_count * sizeof(*r->phases));
		r->group_count += pass->phase_count;
	}
	return true;
}

static bool declare_graph(vrx_recording_t *r, const vrx_logical_desc_t *desc)
{
	if (desc->work_count > 65536 || (desc->work_count && !desc->work))
		return false;
	if (r->work_capacity < desc->work_count) {
		vrx_name_t *names = realloc(r->work, desc->work_count * sizeof(*names));
		if (!names)
			return false;
		r->work          = names;
		r->work_capacity = desc->work_count;
	}
	if (!vrx_index_work(desc, r->work))
		return false;
	r->group_count = desc->work_count;
	r->pass_count  = 0;
	return true;
}

static bool begin(vrx_frame_t *frame, vrx_resources_t *resources, vrx_gring_allocator_t *ring, const vrx_frame_desc_t *desc, const vrx_logical_desc_t *graph)
{
	if (!frame || !frame->recording || !ring)
		return false;
	vrx_recording_t *r = frame->recording;
	if (!vrx_registry_active(resources, ring, ring->generation) || !ring->mapped_base ||
	    ring->uploads->state != VRX_MAPPED || !(graph ? declare_graph(r, graph) : declare_passes(r, desc)))
		return false;
	r->graph             = graph;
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

bool vrx_frame_begin_graph(vrx_frame_t *frame, vrx_resources_t *resources, vrx_gring_allocator_t *ring, const vrx_logical_desc_t *desc)
{
	return desc && begin(frame, resources, ring, NULL, desc);
}

bool vrx_frame_producer_version(const vrx_frame_t *frame, uint32_t request, vrx_version_id_t id, vrx_version_t *out)
{
	const vrx_recording_t *r = frame ? frame->recording : NULL;
	return r && r->generation && vrx_producer_version(r->ring, r->generation, request, id, out);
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

static void *reject(const char *reason)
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
		return reject("Unavailable VRX encoder");
	vrx_recording_t *r = w->owner;
	if (encoder.generation != r->generation || r->ring->uploads->state != VRX_RECORDING || !r->ring->mapped_base)
		return reject("Expired VRX encoder");
	if (draw.pipeline > UINT16_MAX || draw.material > UINT16_MAX ||
	    (draw.flags & ~(VRX_BOUNDARY_BEFORE | VRX_SIDE_EFFECT)))
		return reject("Invalid VRX draw metadata");
	if (w->count == r->limits.draws)
		return reject("VRX worker draw budget exhausted");
	if (size > r->limits.payload_bytes - (w->bytes - w->count * sizeof(vrx_packet_t)))
		return reject("VRX worker payload budget exhausted");
	uint32_t group;
	if (r->graph) {
		group = vrx_find_work(r->work, r->group_count, draw.work);
		if (draw.pass || draw.phase || group == UINT32_MAX || r->graph->work[group].kind != VRX_WORK_RENDER)
			return reject("Invalid VRX render group");
	} else {
		if (draw.work || draw.pass > UINT8_MAX || !r->lookup[draw.pass])
			return reject("Invalid VRX draw metadata");
		const vrx_pass_t *pass = r->passes + r->lookup[draw.pass] - 1;
		if (draw.phase >= pass->phase_count)
			return reject("Invalid VRX phase");
		group = pass->first_phase + draw.phase;
	}
	vrx_bindings_t *b = r->bindings;
	if (!!managed != !!b)
		return reject("Invalid VRX encoder type");
	if (managed && (!managed->pipeline.id || !managed->material.id ||
	                b->pipelines.live[draw.pipeline] != managed->pipeline.id || b->materials.live[draw.material] != managed->material.id))
		return reject("Invalid VRX pipeline or material handle");
	if (!vrx_registry_pin(r->resources, encoder.generation, geometry, instances))
		return reject("Invalid VRX geometry or instance handle");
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
	return (vrx_draw_t){draw.pass, draw.phase, vrx_binding_slot(draw.pipeline.id), vrx_binding_slot(draw.material.id), draw.depth, draw.sequence, draw.flags, draw.work};
}

static inline __attribute__((always_inline)) bool record_indexed(vrx_encoder_t encoder, vrx_draw_t draw, const vrx_render_draw_t *managed, const vrx_gcmd_indexed_t *cmd)
{
	if (!cmd) {
		draw_error = "Missing VRX draw payload";
		return false;
	}
	if (cmd->instance_owner >= (1u << 30) || (cmd->flags & ~(VRX_GCMD_INDEXED_BATCHABLE | VRX_GCMD_INDEXED_LOGICAL_IDS))) {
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
