#include "versions.h"
#include "registry.h"

vrx_texture_handle_t vrx_texture_identity(void)
{
	return (vrx_texture_handle_t){vrx_next_generation() << VRX_SLOT_BITS};
}

static bool valid(uint32_t start, uint32_t size)
{
	return size && size <= UINT32_MAX - start;
}

bool vrx_texture_valid(vrx_texture_view_t view)
{
	return valid(view.first_mip, view.mip_count) && valid(view.first_layer, view.layer_count) &&
	       (view.aspects == VRX_ASPECT_COLOR ||
	        (view.aspects && !(view.aspects & ~(VRX_ASPECT_DEPTH | VRX_ASPECT_STENCIL))));
}

bool vrx_region_valid(vrx_region_t extent)
{
	return (extent.kind == VRX_BUFFER_RANGE && valid(extent.buffer.byte_offset, extent.buffer.byte_size)) ||
	       (extent.kind == VRX_TEXTURE_RANGE && vrx_texture_valid(extent.texture));
}

static bool contains(uint32_t offset, uint32_t size, uint32_t first, uint32_t count)
{
	return first >= offset && first + count <= offset + size;
}

/* Both spans have passed overflow checks. A binding can refine an extent
 * but cannot substitute a different allocation for the selected version. */
bool vrx_region_resolve(vrx_region_t extent, vrx_region_t *range)
{
	if (range->kind == VRX_WHOLE_VERSION) {
		*range = extent;
		return true;
	}
	if (extent.kind != range->kind || !vrx_region_valid(*range))
		return false;
	if (extent.kind == VRX_BUFFER_RANGE) {
		vrx_buffer_slice_t a = extent.buffer, b = range->buffer;
		if (b.buffer.id && b.buffer.id != a.buffer.id)
			return false;
		range->buffer.buffer = a.buffer;
		return contains(a.byte_offset, a.byte_size, b.byte_offset, b.byte_size);
	}
	vrx_texture_view_t a = extent.texture, b = range->texture;
	if (b.texture.id && b.texture.id != a.texture.id)
		return false;
	range->texture.texture = a.texture;
	return !(b.aspects & ~a.aspects) && contains(a.first_mip, a.mip_count, b.first_mip, b.mip_count) &&
	       contains(a.first_layer, a.layer_count, b.first_layer, b.layer_count);
}

static bool intersects(uint32_t a, uint32_t n, uint32_t b, uint32_t m)
{
	return a < b + m && b < a + n;
}

bool vrx_regions_overlap(vrx_region_t a, vrx_region_t b)
{
	if (a.kind != b.kind || !vrx_region_valid(a) || !vrx_region_valid(b))
		return false;
	if (a.kind == VRX_BUFFER_RANGE)
		return a.buffer.buffer.id && a.buffer.buffer.id == b.buffer.buffer.id &&
		       intersects(a.buffer.byte_offset, a.buffer.byte_size, b.buffer.byte_offset, b.buffer.byte_size);
	vrx_texture_view_t x = a.texture, y = b.texture;
	return x.texture.id && x.texture.id == y.texture.id && (x.aspects & y.aspects) &&
	       intersects(x.first_mip, x.mip_count, y.first_mip, y.mip_count) &&
	       intersects(x.first_layer, x.layer_count, y.first_layer, y.layer_count);
}
