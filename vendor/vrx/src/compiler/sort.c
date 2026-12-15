#include "plan.h"
#include <string.h>

/* Stable LSD passes. Return the live span so a whole phase never has to
 * copy the result back just because an odd number of digits varied. */
static vrx_entry_t *radix(vrx_entry_t *src, vrx_entry_t *dst, size_t n, uint64_t varying)
{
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
	return src;
}

static void exchange(vrx_phase_plan_t *phase)
{
	vrx_entry_t *tmp = phase->entries;
	phase->entries   = phase->scratch;
	phase->scratch   = tmp;
}

/* The low word alone defines uniqueness. The common low bits also
 * identify interleaved phase IDs (e.g. 3, 7, 11) without a sparse table. */
static bool sequence(vrx_phase_plan_t *phase, uint64_t *varying)
{
	vrx_entry_t *a = phase->entries, *b = phase->scratch;
	size_t       n     = phase->count;
	uint64_t     first = a[0].key, changes = 0;
	uint32_t     min = first, max = min, previous = min;
	bool         increasing = true;
	for (size_t i = 1; i < n; i++) {
		uint64_t key = a[i].key;
		uint32_t id  = key;
		changes |= first ^ key;
		increasing &= previous < id;
		previous = id;
		if (id < min)
			min = id;
		if (id > max)
			max = id;
	}
	*varying = changes;
	if (increasing)
		return true;
	uint32_t bits = changes;
	if (!bits)
		return false;
	unsigned shift = __builtin_ctz(bits);
	if (((max - min) >> shift) == n - 1) {
		/* All IDs have identical low bits, so rank is exact and bounded.
		 * A repeated claim rejects the entire phase, across all workers. */
		memset(b, 0, n * sizeof(*b));
		for (size_t i = 0; i < n; i++) {
			uint32_t rank = ((uint32_t)a[i].key - min) >> shift;
			if (b[rank].packet)
				return false;
			b[rank] = a[i];
		}
		exchange(phase);
		return true;
	}
	if (radix(a, b, n, bits) == b)
		exchange(phase);
	a = phase->entries;
	for (size_t i = 1; i < n; i++)
		if ((uint32_t)a[i - 1].key == (uint32_t)a[i].key)
			return false;
	return true;
}

/* Without depth or cuts the high word is already the complete state
 * key. Stop checking monotonicity on the first inversion. */
static uint64_t interval_digits(vrx_entry_t *a, size_t n, vrx_phase_order_t policy, uint64_t changes, const vrx_inputs_t *inputs)
{
	if (n < 2 || policy == VRX_PHASE_STRICT)
		return 0;
	bool state = policy == VRX_PHASE_OPAQUE || policy == VRX_PHASE_UNORDERED;
	if (!inputs->has_depth || policy == VRX_PHASE_UNORDERED) {
		uint64_t digits = changes & (UINT64_MAX << 32);
		if (!state || !digits)
			return 0;
		for (size_t i = 1; i < n; i++)
			if (a[i - 1].key > a[i].key)
				return digits;
		return 0;
	}
	bool     ordered  = true;
	uint64_t previous = 0, digits = 0;
	for (size_t i = 0; i < n; ++i) {
		uint32_t depth = a[i].packet->depth;
		uint64_t key   = policy == VRX_PHASE_BACK_TO_FRONT ? UINT32_MAX - depth : depth;
		if (state)
			key |= a[i].key & (UINT64_MAX << 32);
		a[i].key = key;
		ordered &= previous <= key;
		digits |= key ^ a[0].key;
		previous = key;
	}
	return ordered ? 0 : digits;
}

static void order_interval(vrx_phase_plan_t *phase, size_t start, size_t end, uint64_t changes, const vrx_inputs_t *inputs)
{
	vrx_entry_t *a      = phase->entries + start;
	size_t       n      = end - start;
	uint64_t     digits = interval_digits(a, n, phase->order, changes, inputs);
	if (digits && radix(a, phase->scratch, n, digits) != a) {
		if (n == phase->count) {
			exchange(phase);
			a = phase->entries;
		} else
			memcpy(a, phase->scratch, n * sizeof(*a));
	}
	if (!inputs->state_batches)
		for (size_t i = 0; i < n; i++)
			a[i].interval = start;
}

bool vrx_order_phase(vrx_phase_plan_t *phase, const vrx_inputs_t *inputs)
{
	size_t n = phase->count;
	if (!n)
		return true;
	uint64_t changes;
	if (!sequence(phase, &changes))
		return false;
	/* Boundaries are defined by sequence, never by recording order. */
	for (size_t start = 0; start < n;) {
		size_t end = n;
		if (inputs->has_boundaries) {
			end = start + 1;
			if (!(phase->entries[start].packet->flags & VRX_SIDE_EFFECT))
				while (end < n && !phase->entries[end].packet->flags)
					++end;
		}
		order_interval(phase, start, end, changes, inputs);
		start = end;
	}
	return true;
}
