#include "registry.h"
#include <stdlib.h>
#include <string.h>

enum { SLOT_COUNT = VRX_BUFFER_SLOTS,
	SLOT_BITS     = VRX_SLOT_BITS };
_Static_assert(SLOT_COUNT <= 32 && SLOT_COUNT <= (1u << SLOT_BITS), "Slots must fit the pin mask and handle");

/* The slot owns one reference, each submission owns at most one more.
 * A fence retains the allocation itself, never a reusable slot number. */
typedef struct {
	vrx_buffer_handle_t     handle;
	vrx_buffer_desc_t       desc;
	vrx_resource_lifetime_t lifetime;
	void                   *native;
	void (*forget)(void *); /* Imported handle metadata only. */
	unsigned references;
	char     name[];
} allocation_t;

typedef struct {
	allocation_t *buffers[SLOT_COUNT];
	uint32_t      count;
} submission_t;

struct vrx_resources {
	vrx_buffer_ops_t             ops;
	vrx_device_t                 device;
	const vrx_gring_allocator_t *ring;
	/* Encoder-visible identities. A cleared entry with an occupied slot is
	 * released but pinned. Compilation still resolves the allocation itself. */
	vrx_buffer_handle_t live[SLOT_COUNT];
	allocation_t       *slots[SLOT_COUNT];
	submission_t        submissions[VRX_FRAMES_IN_FLIGHT];
	uint64_t            generation;
	_Atomic uint32_t    recording;
};

uint64_t vrx_next_generation(void)
{
	/* A process-wide sequence also prevents collisions across registry and
	 * ring reinitialization. Exhaustion is terminal, including under contention. */
	static _Atomic uint64_t last;
	uint64_t                previous = atomic_load_explicit(&last, memory_order_relaxed);
	do {
		if (previous == UINT64_MAX >> SLOT_BITS)
			return 0;
	} while (!atomic_compare_exchange_weak_explicit(&last, &previous, previous + 1,
	memory_order_relaxed, memory_order_relaxed));
	return previous + 1;
}

static uint32_t slot_of(vrx_buffer_handle_t handle)
{
	return handle.id & ((1u << SLOT_BITS) - 1);
}

static vrx_buffer_handle_t identity(uint64_t generation, uint32_t slot)
{
	return (vrx_buffer_handle_t){(generation << SLOT_BITS) | slot};
}

vrx_buffer_handle_t vrx_frame_buffer(uint64_t generation, vrx_frame_arena_t arena)
{
	return identity(generation, arena);
}

static bool valid_desc(const vrx_buffer_desc_t *desc)
{
	if (!desc || !desc->byte_size)
		return false;
	switch (desc->memory) {
	case VRX_MEMORY_GPU:
		return desc->usage == VRX_BUFFER_VERTEX || desc->usage == VRX_BUFFER_INDEX ||
		       desc->usage == VRX_BUFFER_STORAGE;
	case VRX_MEMORY_UPLOAD:
		return desc->usage == VRX_BUFFER_COPY_SRC;
	case VRX_MEMORY_READBACK:
		return desc->usage == VRX_BUFFER_COPY_DST;
	default:
		return false;
	}
}

static allocation_t *allocate(vrx_resources_t *r, const vrx_buffer_desc_t *desc,
vrx_resource_lifetime_t lifetime, void *native)
{
	size_t length = desc->debug_name ? strlen(desc->debug_name) + 1 : 0;
	if (length > SIZE_MAX - sizeof(allocation_t))
		return NULL;
	allocation_t *a = calloc(1, sizeof(*a) + length);
	if (!a)
		return NULL;
	a->desc = *desc;
	if (length) {
		memcpy(a->name, desc->debug_name, length);
		a->desc.debug_name = a->name;
	}
	a->lifetime   = lifetime;
	a->references = 1;
	a->native     = lifetime == VRX_LIFETIME_IMPORTED ? native : r->ops.create(r->ops.context, &a->desc, lifetime);
	if (!a->native) {
		free(a);
		return NULL;
	}
	return a;
}

static void drop(vrx_resources_t *r, allocation_t *a)
{
	if (--a->references)
		return;
	if (a->lifetime != VRX_LIFETIME_IMPORTED)
		r->ops.destroy(r->ops.context, a->desc.memory, a->native);
	else if (a->forget)
		a->forget(a->native);
	free(a);
}

vrx_resources_t *vrx_registry_create(vrx_buffer_ops_t ops, const vrx_gring_allocator_t *ring)
{
	vrx_resources_t *r = calloc(1, sizeof(*r));
	if (!r)
		return NULL;
	r->ops  = ops;
	r->ring = ring;
	atomic_init(&r->recording, 0);
	const vrx_frame_limits_t *limits                    = &ring->uploads->limits;
	const vrx_buffer_desc_t   dynamic[VRX_FRAME_ARENAS] = {
    [VRX_FRAME_VERTEX]  = {limits->vertex_bytes * VRX_FRAMES_IN_FLIGHT, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, "Frame vertices"},
    [VRX_FRAME_INDEX]   = {limits->index_bytes * VRX_FRAMES_IN_FLIGHT, VRX_BUFFER_INDEX, VRX_MEMORY_GPU, "Frame indices"},
    [VRX_FRAME_STORAGE] = {limits->storage_bytes * VRX_FRAMES_IN_FLIGHT, VRX_BUFFER_STORAGE, VRX_MEMORY_GPU, "Frame storage"},
    };
	for (unsigned i = 0; i < VRX_FRAME_ARENAS; ++i) {
		r->slots[i] = allocate(r, &dynamic[i], VRX_LIFETIME_FRAME, NULL);
		if (!r->slots[i]) {
			vrx_registry_destroy(r);
			return NULL;
		}
	}
	return r;
}

void vrx_registry_destroy(vrx_resources_t *r)
{
	for (unsigned i = 0; i < SLOT_COUNT; ++i)
		if (r->slots[i])
			drop(r, r->slots[i]);
	free(r);
}

static bool register_buffer(vrx_resources_t *r, const vrx_buffer_desc_t *desc, vrx_resource_lifetime_t lifetime,
void *native, vrx_buffer_handle_t *out)
{
	if (!r || !out || !valid_desc(desc))
		return false;
	uint32_t slot = VRX_FRAME_ARENAS;
	while (slot < SLOT_COUNT && r->slots[slot])
		++slot;
	if (slot == SLOT_COUNT)
		return false;
	uint64_t generation = vrx_next_generation();
	if (!generation)
		return false;
	allocation_t *a = allocate(r, desc, lifetime, native);
	if (!a)
		return false;
	a->handle      = identity(generation, slot);
	r->slots[slot] = a;
	r->live[slot]  = a->handle;
	*out           = a->handle;
	return true;
}

bool vrx_registry_import(vrx_resources_t *r, void *native, void (*forget)(void *), const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out)
{
	if (!native || !desc || desc->memory != VRX_MEMORY_GPU || !register_buffer(r, desc, VRX_LIFETIME_IMPORTED, native, out))
		return false;
	r->slots[slot_of(*out)]->forget = forget;
	return true;
}

bool vrx_buffer_create(vrx_resources_t *r, const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out)
{
	return register_buffer(r, desc, VRX_LIFETIME_PERSISTENT, NULL, out);
}

bool vrx_buffer_release(vrx_resources_t *r, vrx_buffer_handle_t buffer)
{
	uint32_t slot = slot_of(buffer);
	if (!r || slot < VRX_FRAME_ARENAS || slot >= SLOT_COUNT || r->live[slot].id != buffer.id)
		return false;
	r->live[slot].id = 0;
	allocation_t *a  = r->slots[slot];
	if (!(atomic_load_explicit(&r->recording, memory_order_relaxed) & (1u << slot))) {
		r->slots[slot] = NULL;
		drop(r, a);
	}
	return true;
}

vrx_clock_t vrx_registry_clock(const vrx_resources_t *r)
{
	return r->device.clock_ns;
}

void vrx_registry_begin(vrx_resources_t *r, vrx_device_t device)
{
	r->device     = device;
	r->generation = r->ring->generation;
	for (unsigned i = 0; i < VRX_FRAME_ARENAS; ++i)
		r->live[i] = r->slots[i]->handle = r->ring->uploads->buffers[i];
}

void vrx_registry_end(vrx_resources_t *r, bool submitted)
{
	submission_t *frame = &r->submissions[r->ring->frame_index];
	uint32_t      pins  = atomic_exchange_explicit(&r->recording, 0, memory_order_relaxed);
	for (unsigned i = VRX_FRAME_ARENAS; i < SLOT_COUNT && pins; ++i) {
		uint32_t bit = 1u << i;
		if (!(pins & bit))
			continue;
		pins &= ~bit;
		allocation_t *a = r->slots[i];
		if (submitted) {
			++a->references;
			frame->buffers[frame->count++] = a;
		}
		if (!r->live[i].id) {
			r->slots[i] = NULL;
			drop(r, a);
		}
	}
	r->generation = 0;
}

void vrx_registry_complete(vrx_resources_t *r, uint32_t slot)
{
	submission_t *frame = &r->submissions[slot];
	while (frame->count)
		drop(r, frame->buffers[--frame->count]);
}

bool vrx_registry_active(const vrx_resources_t *r, const vrx_gring_allocator_t *ring, uint64_t generation)
{
	return r && r->ring == ring && generation && generation == r->generation && generation == ring->generation;
}

static bool mark(const vrx_resources_t *r, vrx_buffer_handle_t buffer, uint32_t *mask)
{
	uint32_t slot = slot_of(buffer);
	if (slot >= SLOT_COUNT || r->live[slot].id != buffer.id)
		return false;
	if (slot >= VRX_FRAME_ARENAS)
		*mask |= 1u << slot;
	return true;
}

bool vrx_registry_pin(vrx_resources_t *r, uint64_t generation, const vrx_geometry_t *g,
const vrx_buffer_slice_t *transforms)
{
	uint32_t mask = 0;
	if (!generation || r->generation != generation || !mark(r, g->vertices.buffer, &mask))
		return false;
	if (transforms && (transforms->buffer.id != r->live[VRX_FRAME_STORAGE].id ||
	                   !mark(r, g->indices.buffer, &mask)))
		return false;
	/* Registry mutation is serialized with workers. Only first-use marks
	 * are shared. Joining workers publishes those marks and packet data. */
	if (mask && (atomic_load_explicit(&r->recording, memory_order_relaxed) & mask) != mask)
		atomic_fetch_or_explicit(&r->recording, mask, memory_order_relaxed);
	return true;
}

/* Resolve every pinned allocation once per trust boundary. Released pins
 * still reference the original allocation until submission or cancellation. */
void vrx_registry_resolve(const vrx_resources_t *r, vrx_snapshot_t *out)
{
	*out          = (vrx_snapshot_t){.uploads = r->ring->uploads, .device = r->device};
	uint32_t pins = atomic_load_explicit(&r->recording, memory_order_relaxed);
	for (unsigned i = 0; i < SLOT_COUNT; ++i) {
		if (i >= VRX_FRAME_ARENAS && !(pins & (1u << i)))
			continue;
		const allocation_t *a = r->slots[i];
		out->buffers[i]       = (vrx_resolved_buffer_t){a->handle, a->desc.byte_size, a->desc.usage};
	}
}

/* Size and usage are immutable for this full identity. Dynamic bindings
 * additionally need producer coverage from the current sealed frame. */
static bool descriptor_fits(const vrx_snapshot_t *r, vrx_buffer_slice_t slice, vrx_buffer_usage_t usage)
{
	uint32_t slot = slot_of(slice.buffer);
	if (slot >= SLOT_COUNT)
		return false;
	const vrx_resolved_buffer_t *a = &r->buffers[slot];
	return a->handle.id == slice.buffer.id && a->usage == usage && slice.byte_size &&
	       (uint64_t)slice.byte_offset + slice.byte_size <= a->bytes;
}

bool vrx_registry_binding(const vrx_snapshot_t *r, vrx_buffer_slice_t slice,
uint32_t element_size, vrx_buffer_usage_t usage)
{
	uint32_t slot = slot_of(slice.buffer);
	if (!descriptor_fits(r, slice, usage) || slice.byte_size < element_size ||
	    (slot < VRX_FRAME_ARENAS && !vrx_uploads_cover(r->uploads, slot, slice)))
		return false;
	if (usage == VRX_BUFFER_VERTEX)
		return element_size && element_size % 4 == 0 && slice.byte_offset % 4 == 0;
	return (element_size == VRX_INDEX_U16 || element_size == VRX_INDEX_U32) &&
	       (slice.byte_offset & (element_size - 1)) == 0;
}

bool vrx_registry_geometry(const vrx_snapshot_t *r, const vrx_geometry_t *g, bool indexed)
{
	if (!g->count || !vrx_registry_binding(r, g->vertices, g->vertex_stride, VRX_BUFFER_VERTEX))
		return false;
	if (!indexed)
		return g->index_format == VRX_INDEX_NONE && !g->indices.buffer.id && !g->indices.byte_size &&
		       !g->indices.byte_offset && (uint64_t)g->count * g->vertex_stride <= g->vertices.byte_size;
	return vrx_registry_binding(r, g->indices, g->index_format, VRX_BUFFER_INDEX) &&
	       (uint64_t)g->count * g->index_format <= g->indices.byte_size;
}

void *vrx_registry_frame(const vrx_resources_t *r, vrx_frame_arena_t arena)
{
	return r->slots[arena]->native;
}

void *vrx_registry_native(const vrx_resources_t *r, vrx_buffer_handle_t buffer)
{
	return r->slots[slot_of(buffer)]->native;
}
