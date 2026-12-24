#pragma once
#include "vrx/vrx_geometry.h"

/* Identical layout rules before and after the backing has been selected. */
static inline bool vrx_vertex_layout(vrx_buffer_slice_t slice, uint32_t stride)
{
	return stride && stride <= slice.byte_size && !((stride | slice.byte_offset) % 4);
}

static inline bool vrx_index_layout(vrx_buffer_slice_t slice, uint32_t width)
{
	return (width == VRX_INDEX_U16 || width == VRX_INDEX_U32) && width <= slice.byte_size &&
	       !(slice.byte_offset & (width - 1));
}

static inline bool vrx_geometry_layout(const vrx_geometry_t *g, bool indexed)
{
	if (!g->count || !vrx_vertex_layout(g->vertices, g->vertex_stride))
		return false;
	if (indexed)
		return vrx_index_layout(g->indices, g->index_format) &&
		       (uint64_t)g->count * g->index_format <= g->indices.byte_size;
	return g->index_format == VRX_INDEX_NONE && !g->indices.buffer.id && !g->indices.byte_size &&
	       !g->indices.byte_offset && (uint64_t)g->count * g->vertex_stride <= g->vertices.byte_size;
}

static inline bool vrx_same_slice(vrx_buffer_slice_t a, vrx_buffer_slice_t b)
{
	return a.buffer.id == b.buffer.id && a.byte_offset == b.byte_offset && a.byte_size == b.byte_size;
}

static inline bool vrx_same_geometry(const vrx_geometry_t *g, const vrx_geometry_t *h)
{
	return vrx_same_slice(g->vertices, h->vertices) && vrx_same_slice(g->indices, h->indices) &&
	       g->vertex_stride == h->vertex_stride && g->index_format == h->index_format && g->count == h->count;
}
