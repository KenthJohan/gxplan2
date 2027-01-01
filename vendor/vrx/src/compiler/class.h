#pragma once
#include "../recording/packet.h"
#include "../resources/geometry.h"
#include "../resources/upload.h"

/* State is the primary order for opaque and unordered phases. It is
 * the entire class only after a proof over the other bindings. */
static inline uint32_t vrx_packet_state(const vrx_packet_t *p)
{
	return ((uint32_t)p->pipeline << 16) | p->material;
}

/* Permission to join or split is independent of binding equality. */
static inline bool vrx_divisible(const vrx_packet_t *packet, const vrx_indexed_packet_t *draw)
{
	return (draw->flags & VRX_GCMD_INDEXED_BATCHABLE) && !(packet->flags & VRX_SIDE_EFFECT);
}

static inline bool vrx_batch_unit(const vrx_packet_t *p)
{
	if (p->tag != VRX_INDEXED || (p->flags & (VRX_PACKET_INDIRECT | VRX_PACKET_GENERATED)))
		return false;
	const vrx_indexed_packet_t *draw = vrx_payload(p);
	return draw->instance_count == 1 && vrx_divisible(p, draw);
}

/* Indexed payloads only. Different instance addresses and counts supply
 * the records being gathered, never a new binding. */
static inline int vrx_compare_layout(const vrx_indexed_packet_t *a, const vrx_indexed_packet_t *b)
{
	if (a->flags != b->flags)
		return a->flags < b->flags ? -1 : 1;
	uint32_t x = vrx_payload_class(a->instance_owner), y = vrx_payload_class(b->instance_owner);
	if (x != y)
		return x < y ? -1 : 1;
	return vrx_compare_geometry(&a->geometry, &b->geometry);
}

static inline int vrx_compare_class(const vrx_packet_t *a, const vrx_packet_t *b)
{
	uint32_t x = vrx_packet_state(a), y = vrx_packet_state(b);
	if (x != y)
		return x < y ? -1 : 1;
	return vrx_compare_layout(vrx_payload(a), vrx_payload(b));
}
