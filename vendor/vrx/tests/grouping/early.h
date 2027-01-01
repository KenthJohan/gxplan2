#pragma once
/* Experimental direct frame arrays only. The view selects a typed array.
 * Members select relative elements, never offsets into a reordered copy. */
#include "recording/declarations.h"
#include "vrx_t2.h"
#include <string.h>

enum { EARLY_LIST = 4,
	EARLY_STRIDE  = 64 };
typedef struct {
	uint32_t sequence, first, count;
} EarlyMember;
typedef struct {
	uint32_t    length, instances;
	EarlyMember member[];
} EarlyList;

static inline size_t early_bytes(uint32_t n)
{
	return (sizeof(EarlyList) + (size_t)n * sizeof(EarlyMember) + 7) & ~(size_t)7;
}

static inline const EarlyList *early_list(const vrx_packet_t *p)
{
	return (const void *)((const vrx_indexed_packet_t *)vrx_payload(p) + 1);
}

/* Reserve space for the whole record before committing a header. Use the
 * ordinary encoder's pinning, graph event and binding checks. An encoder
 * is exclusive. No borrowed pointers survive the copy. */
static inline bool early_record(vrx_encoder_t e, const vrx_graph_indexed_t *graph, vrx_draw_t meta,
const vrx_gcmd_indexed_t *cmd, const EarlyMember *members, uint32_t n)
{
	vrx_worker_t *w = e.worker;
	if (!w || !n || !members || (!!graph == !!cmd))
		return false;
	size_t used  = w->bytes - w->count * sizeof(vrx_packet_t);
	size_t bytes = early_bytes(n);
	if (sizeof(vrx_indexed_packet_t) + bytes > w->owner->limits.payload_bytes - used)
		return false;
	uint32_t flags = graph ? graph->flags : cmd->flags;
	if (flags != (VRX_GCMD_INDEXED_LOGICAL_IDS | VRX_GCMD_INDEXED_BATCHABLE) ||
	    (graph ? graph->bindings.flags : meta.flags) & VRX_SIDE_EFFECT ||
	    (graph && (graph->arguments || graph->generation)))
		return false;
	uint64_t instances = 0;
	for (uint32_t i = 0; i < n; ++i) {
		if (!members[i].count || (i && members[i - 1].sequence >= members[i].sequence))
			return false;
		instances += members[i].count;
	}
	if (instances > UINT32_MAX)
		return false;
	vrx_packet_t *p = (void *)(w->arena + w->bytes);
	if (!(graph ? vrx_graph_draw_indexed(e, graph) : vrx_encoder_indexed(e, meta, cmd)))
		return false;
	p->flags |= EARLY_LIST;
	EarlyList *list = (void *)(w->arena + w->bytes);
	w->bytes += bytes;
	list->length    = n;
	list->instances = instances;
	memcpy(list->member, members, n * sizeof(*members));
	((vrx_indexed_packet_t *)(p + 1))->instance_count = instances;
	return true;
}

static inline bool early_ranges(const vrx_packet_t *p, uint32_t stride)
{
	const vrx_indexed_packet_t *draw = vrx_payload(p);
	const EarlyList            *list = early_list(p);
	if (stride != EARLY_STRIDE || draw->instance_owner & VRX_RESIDENT_OWNER)
		return false;
	uint32_t limit = draw->instance_bytes / stride;
	for (uint32_t i = 0; i < list->length; ++i) {
		EarlyMember m = list->member[i];
		if (m.first >= limit || m.count > limit - m.first)
			return false;
	}
	return true;
}

/* Shared by fresh expansion and plan permission checks. Validation has
 * already proved every member fits, including in groups later culled. */
static inline vrx_buffer_slice_t early_read(const vrx_draw_input_t *in, uint32_t i)
{
	const vrx_indexed_packet_t *d = vrx_payload(in->packet);
	EarlyMember                 m = early_list(in->packet)->member[i];
	return (vrx_buffer_slice_t){in->instance_buffer, d->instance_offset + EARLY_STRIDE * m.first, EARLY_STRIDE * m.count};
}

/* skip is in expanded packet coordinates. Convert to local coordinates
 * at the member containing the start of this physical draw. */
static inline void early_fill(const vrx_packet_t *p, vrx_instance_record_t *dst, uint32_t skip, uint32_t count)
{
	const vrx_indexed_packet_t *d    = vrx_payload(p);
	const EarlyList            *list = early_list(p);
	for (uint32_t i = 0; count; ++i) {
		EarlyMember m = list->member[i];
		if (skip >= m.count) {
			skip -= m.count;
			continue;
		}
		for (uint32_t k = skip; k < m.count && count; ++k, --count)
			*dst++ = (vrx_instance_record_t){.byte_offset = d->instance_offset + (m.first + k) * EARLY_STRIDE, .sequence = m.sequence, .local_id = k};
		skip = 0;
	}
}

/* Stable distribution. The caller counts within ONE legal interval
 * and visits inputs in logical sequence order when scattering. */
static inline void early_prefix(const uint32_t *counts, uint32_t *cursor, uint32_t keys)
{
	uint32_t start = 0;
	for (uint32_t i = 0; i < keys; ++i) {
		cursor[i] = start;
		start += counts[i];
	}
}
