#include "packet.h"
#include "../attachment.h"
#include "../resources/registry.h"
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
	r->phase_count = 0;
	for (uint32_t i = 0; i < desc->pass_count; ++i) {
		const vrx_pass_desc_t *pass = desc->passes + i;
		r->passes[i]                = (vrx_pass_t){pass->color, r->phase_count, pass->phase_count};
		if (pass->phase_count)
			memcpy(r->phases + r->phase_count, pass->phases, pass->phase_count * sizeof(*r->phases));
		r->phase_count += pass->phase_count;
	}
	return true;
}

bool vrx_frame_begin(vrx_frame_t *frame, vrx_resources_t *resources, vrx_transforms_t *transforms, const vrx_frame_desc_t *desc)
{
	if (!frame || !frame->recording || !transforms || !transforms->allocated || !transforms->ring)
		return false;
	vrx_recording_t       *r    = frame->recording;
	vrx_gring_allocator_t *ring = transforms->ring;
	if (!vrx_registry_active(resources, ring, ring->generation) || !ring->mapped_base ||
	    ring->uploads->state != VRX_MAPPED || !declare_passes(r, desc))
		return false;
	ring->uploads->state = VRX_RECORDING;
	r->resources         = resources;
	r->generation        = ring->generation;
	r->transforms        = transforms;
	for (size_t w = 0; w < r->limits.workers; ++w) {
		r->workers[w].bytes = 0;
		r->workers[w].count = 0;
	}
	return true;
}

vrx_encoder_t vrx_frame_encoder(const vrx_frame_t *frame, size_t worker)
{
	if (!frame || !frame->recording || worker >= frame->recording->limits.workers)
		return (vrx_encoder_t){0};
	return (vrx_encoder_t){frame->recording->workers + worker, frame->recording->generation};
}

static inline void *reserve_packet(vrx_encoder_t encoder, vrx_draw_t draw, vrx_packet_type_t tag, size_t size,
const vrx_geometry_t *geometry, const vrx_buffer_slice_t *transforms)
{
	vrx_worker_t *w = encoder.worker;
	if (!w || !encoder.generation)
		return NULL;
	vrx_recording_t *r = w->owner;
	if (encoder.generation != r->generation || r->transforms->ring->uploads->state != VRX_RECORDING ||
	    draw.pass > UINT8_MAX || !r->lookup[draw.pass] || draw.pipeline > UINT16_MAX || draw.material > UINT16_MAX ||
	    (draw.flags & ~(VRX_BOUNDARY_BEFORE | VRX_SIDE_EFFECT)) ||
	    w->count == r->limits.draws || size > r->limits.payload_bytes - (w->bytes - w->count * sizeof(vrx_packet_t)))
		return NULL;
	const vrx_pass_t *pass = r->passes + r->lookup[draw.pass] - 1;
	if (draw.phase >= pass->phase_count || !vrx_registry_pin(r->resources, encoder.generation, geometry, transforms))
		return NULL;
	vrx_packet_t *packet = (vrx_packet_t *)(w->arena + w->bytes);
	*packet              = (vrx_packet_t){draw.sequence, draw.depth, pass->first_phase + draw.phase, draw.pipeline, draw.material, tag, draw.flags};
	w->bytes += sizeof(*packet) + size;
	++w->count;
	return packet + 1;
}

bool vrx_encoder_indexed(vrx_encoder_t encoder, vrx_draw_t draw, const vrx_gcmd_indexed_t *cmd)
{
	if (!cmd)
		return false;
	vrx_indexed_packet_t *out = reserve_packet(encoder, draw, VRX_INDEXED, sizeof(*out), &cmd->geometry, &cmd->transforms);
	if (!out)
		return false;
	*out = (vrx_indexed_packet_t){cmd->geometry, cmd->transforms.byte_offset, cmd->transforms.byte_size, cmd->instance_count, cmd->flags};
	return true;
}

bool vrx_encoder_array(vrx_encoder_t encoder, vrx_draw_t draw, const vrx_gcmd_array_t *cmd)
{
	if (!cmd)
		return false;
	vrx_gcmd_array_t *out = reserve_packet(encoder, draw, VRX_ARRAY, sizeof(*out), &cmd->geometry, NULL);
	if (!out)
		return false;
	*out = *cmd;
	return true;
}
