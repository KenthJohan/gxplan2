#include "schedule.h"
#include <string.h>

/* Stable LSD radix. Omit already ordered ranges and constant digits.
 * Sequence and depth need four digits. State plus depth needs eight. */
static void radix(vrx_entry_t *entries, vrx_entry_t *scratch, size_t n)
{
	uint64_t varying = 0, previous = entries[0].key;
	bool     ordered = true;
	for (size_t i = 1; i < n; ++i) {
		uint64_t key = entries[i].key;
		varying |= key ^ previous;
		ordered &= previous <= key;
		previous = key;
	}
	if (ordered)
		return;
	vrx_entry_t *src = entries, *dst = scratch;
	for (unsigned shift = 0; varying; shift += 8, varying >>= 8) {
		if (!(varying & 255))
			continue;
		uint32_t offsets[256] = {0};
		for (size_t i = 0; i < n; ++i)
			++offsets[(uint8_t)(src[i].key >> shift)];
		uint32_t next = 0;
		for (unsigned b = 0; b < 256; ++b) {
			uint32_t count = offsets[b];
			offsets[b]     = next;
			next += count;
		}
		for (size_t i = 0; i < n; ++i)
			dst[offsets[(uint8_t)(src[i].key >> shift)]++] = src[i];
		vrx_entry_t *tmp = src;
		src              = dst;
		dst              = tmp;
	}
	if (src != entries)
		memcpy(entries, src, n * sizeof(*entries));
}

static uint64_t phase_key(const vrx_packet_t *packet, vrx_phase_order_t policy)
{
	if (policy == VRX_PHASE_FRONT_TO_BACK)
		return packet->depth;
	if (policy == VRX_PHASE_BACK_TO_FRONT)
		return UINT32_MAX - packet->depth;
	uint32_t state = ((uint32_t)packet->pipeline << 16) | packet->material;
	if (policy == VRX_PHASE_UNORDERED)
		return state;
	return ((uint64_t)state << 32) | packet->depth;
}

bool vrx_order_phase(vrx_entry_t *entries, vrx_entry_t *scratch, size_t n, vrx_phase_order_t policy)
{
	/* Establish logical order first, even for unordered work. It defines
	 * fence positions and makes stable ties independent of worker assignment. */
	radix(entries, scratch, n);
	for (size_t i = 1; i < n; ++i)
		if (entries[i - 1].key == entries[i].key)
			return false;

	for (size_t start = 0; start < n;) {
		size_t end = start + 1;
		if (!(entries[start].packet->flags & VRX_SIDE_EFFECT))
			while (end < n && !entries[end].packet->flags)
				++end;
		if (end - start > 1 && policy != VRX_PHASE_STRICT) {
			for (size_t i = start; i < end; ++i)
				entries[i].key = phase_key(entries[i].packet, policy);
			radix(entries + start, scratch, end - start);
		}
		for (size_t i = start; i < end; ++i)
			entries[i].interval = start;
		start = end;
	}
	return true;
}
