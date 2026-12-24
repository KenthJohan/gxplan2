#pragma once
#include <vrx.h>
#include <assert.h>

/* Inspect one coordinate, independent of how equal intervals are packed.
 * No two intervals of the same version may own the same coordinate. */
static inline void check_use(const vrx_graph_t *g, vrx_version_id_t id, uint32_t offset,
uint32_t layer, uint32_t aspect, uint32_t first, uint32_t last)
{
	unsigned found = 0;
	for (size_t i = 0; i < g->lifetime_count; ++i) {
		vrx_lifetime_t use = g->lifetimes[i];
		assert(use.first <= use.last && use.last <= g->live_count + 1);
		if (use.version != id)
			continue;
		if (aspect) {
			assert(use.range.kind == VRX_TEXTURE_RANGE);
			vrx_texture_view_t t = use.range.texture;
			if (!(aspect & t.aspects) || offset - t.first_mip >= t.mip_count || layer - t.first_layer >= t.layer_count)
				continue;
		} else {
			assert(use.range.kind == VRX_BUFFER_RANGE);
			if (offset - use.range.buffer.byte_offset >= use.range.buffer.byte_size)
				continue;
		}
		assert(use.first == first && use.last == last);
		++found;
	}
	assert(found == !!last);
}

static inline void check_bytes(const vrx_graph_t *g, vrx_version_id_t id, uint32_t offset,
uint32_t size, uint32_t first, uint32_t last)
{
	for (uint32_t i = 0; i < size; ++i)
		check_use(g, id, offset + i, 0, 0, first, last);
}

/* Shared expectations for the recorded and planned interleaved views. */
static inline void check_views(const vrx_graph_t *g)
{
	assert(g && g->live_count == 3);
	check_bytes(g, 1, 0, 60, 0, 3);
	check_bytes(g, 2, 0, 6, 0, 3);
	/* Visibility masks 1011 and 0110. The fourth record belongs to RESUME. */
	const uint32_t last[] = {1, 2, 2, 3};
	for (unsigned i = 0; i < 4; ++i)
		check_bytes(g, 3, i * 64, 64, 0, last[i]);
	for (unsigned i = 1; i <= 3; ++i)
		check_use(g, i + 3, 0, 0, VRX_ASPECT_COLOR, i, i + 1);
	check_use(g, 7, 0, 0, VRX_ASPECT_COLOR, 0, 0);
	check_bytes(g, 8, 0, 60, 0, 0);
}
