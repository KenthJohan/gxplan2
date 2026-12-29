#include "transient.h"
#include "geometry.h"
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
	vrx_table_binding_t table;
	uint64_t            revision, proposed, recording;
	uint32_t            writes;
	unsigned            references;
	char                name[];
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
	vrx_buffer_handle_t   live[SLOT_COUNT];
	allocation_t         *slots[SLOT_COUNT];
	submission_t          submissions[VRX_FRAMES_IN_FLIGHT];
	vrx_transient_frame_t transients[VRX_FRAMES_IN_FLIGHT];
	uint64_t              generation;
	_Atomic uint32_t      recording;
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

static bool gpu_usage(vrx_buffer_usage_t usage)
{
	unsigned graphics = usage & ~(VRX_BUFFER_COMPUTE | VRX_BUFFER_INDIRECT);
	return usage && (!graphics || graphics == VRX_BUFFER_VERTEX || graphics == VRX_BUFFER_INDEX || graphics == VRX_BUFFER_STORAGE);
}

static bool valid_desc(const vrx_buffer_desc_t *desc)
{
	if (!desc || !desc->byte_size)
		return false;
	switch (desc->memory) {
	case VRX_MEMORY_GPU:
		return gpu_usage(desc->usage);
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
	free((void *)a->table.generations);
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
    [VRX_FRAME_STORAGE] = {limits->storage_bytes * VRX_FRAMES_IN_FLIGHT, VRX_BUFFER_STORAGE | VRX_BUFFER_COMPUTE | VRX_BUFFER_INDIRECT, VRX_MEMORY_GPU, "Frame storage"},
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

vrx_transient_frame_t *vrx_registry_transients(vrx_resources_t *r, uint32_t slot)
{
	return &r->transients[slot];
}

const vrx_buffer_ops_t *vrx_registry_ops(const vrx_resources_t *r)
{
	return &r->ops;
}

void vrx_registry_destroy(vrx_resources_t *r)
{
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; i++)
		vrx_transient_free(&r->transients[i], &r->ops);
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

bool vrx_registry_set_table(vrx_resources_t *r, vrx_buffer_handle_t h, vrx_layout_t layout, uint32_t count, const uint32_t *generations, bool initialized)
{
	size_t    bytes = count * sizeof(*generations);
	uint32_t *copy  = malloc(bytes);
	if (!copy)
		return false;
	r->slots[slot_of(h)]->revision = initialized ? 0 : UINT64_MAX;
	r->slots[slot_of(h)]->table    = (vrx_table_binding_t){h, layout, count, memcpy(copy, generations, bytes)};
	return true;
}

/* Encoder zero is the sole proposer. Submission and fence waits happen
 * outside recording. A pending reader owns an additional reference. */
bool vrx_registry_baseline(vrx_resources_t *r, vrx_buffer_handle_t h, uint64_t *revision)
{
	if (!vrx_registry_table(r, h, false))
		return false;
	allocation_t *a = r->slots[slot_of(h)];
	if (a->references != 1 || a->recording == r->generation)
		return false;
	*revision = a->revision;
	return true;
}

void vrx_registry_update(vrx_resources_t *r, vrx_buffer_handle_t h, uint64_t revision, uint32_t writes)
{
	allocation_t *a = r->slots[slot_of(h)];
	a->recording    = r->generation;
	a->proposed     = revision;
	a->writes       = writes;
}

const vrx_table_binding_t *vrx_registry_table(const vrx_resources_t *r, vrx_buffer_handle_t h, bool pinned)
{
	uint32_t i = slot_of(h);
	if (!h.id || i >= SLOT_COUNT || !r->slots[i] || r->slots[i]->table.handle.id != h.id)
		return NULL;
	if (pinned ? !(atomic_load_explicit(&r->recording, memory_order_relaxed) & (1u << i)) : r->live[i].id != h.id)
		return NULL;
	return &r->slots[i]->table;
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

void vrx_registry_end(vrx_resources_t *r, uint32_t submitted, const uint32_t *writes, bool retain, bool publish)
{
	vrx_transient_frame_t *f = &r->transients[r->ring->frame_index];
	if (!retain)
		vrx_transient_retire(f, &r->ops);
	else if (publish && f->count)
		f->published = r->generation;
	submission_t *frame = &r->submissions[r->ring->frame_index];
	uint32_t      pins  = atomic_exchange_explicit(&r->recording, 0, memory_order_relaxed);
	for (unsigned i = VRX_FRAME_ARENAS; i < SLOT_COUNT && pins; ++i) {
		uint32_t bit = 1u << i;
		if (!(pins & bit))
			continue;
		pins &= ~bit;
		allocation_t *a = r->slots[i];
		if (submitted & bit) {
			if (a->table.handle.id && writes[i])
				a->revision = publish && a->recording == r->generation && writes[i] == a->writes ? a->proposed : UINT64_MAX;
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
	vrx_transient_retire(&r->transients[slot], &r->ops);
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

bool vrx_registry_pin_resident(vrx_resources_t *r, const vrx_buffer_handle_t *handles, unsigned count)
{
	uint32_t mask = 0;
	for (unsigned i = 0; i < count; i++)
		if (slot_of(handles[i]) < VRX_FRAME_ARENAS || !mark(r, handles[i], &mask))
			return false;
	atomic_fetch_or_explicit(&r->recording, mask, memory_order_relaxed);
	return true;
}

bool vrx_registry_pin(vrx_resources_t *r, uint64_t generation, const vrx_geometry_t *g,
const vrx_buffer_slice_t *instances)
{
	uint32_t mask = 0;
	if (!generation || r->generation != generation || !mark(r, g->vertices.buffer, &mask))
		return false;
	if (instances && (instances->buffer.id != r->live[VRX_FRAME_STORAGE].id ||
	                  !mark(r, g->indices.buffer, &mask)))
		return false;
	/* Registry mutation is serialized with workers. Only first-use marks
	 * are shared. Joining workers publishes those marks and packet data. */
	if (mask && (atomic_load_explicit(&r->recording, memory_order_relaxed) & mask) != mask)
		atomic_fetch_or_explicit(&r->recording, mask, memory_order_relaxed);
	return true;
}

/* Graph declarations become complete at producer join. A retry may use a
 * released allocation only if the recording still owns its original pin. */
static bool gpu_range(const vrx_upload_plan_t *plan, uint32_t slot, vrx_buffer_usage_t usage, uint32_t bytes, vrx_buffer_slice_t slice)
{
	return gpu_usage(usage) &&
	       slice.byte_size &&
	       (uint64_t)slice.byte_offset + slice.byte_size <= bytes &&
	       (slot >= VRX_FRAME_ARENAS || vrx_uploads_cover(plan, slot, slice));
}

static const vrx_resolved_buffer_t *transient(const vrx_transient_frame_t *f, uint32_t slot)
{
	uint32_t index = slot - SLOT_COUNT;
	return f && index < f->count ? &f->bindings[index].buffer : NULL;
}

static const vrx_resolved_buffer_t *resolve(const vrx_snapshot_t *s, uint32_t slot)
{
	if (slot < SLOT_COUNT)
		return s->buffers + slot;
	/* Sealed compilation checks every declaration. Frozen T2 may bind
	 * only slots with storage, even if a later bind supersedes this one. */
	const vrx_resolved_buffer_t *a = transient(s->transients, slot);
	if (a && s->uploads->state == VRX_FROZEN && !s->transients->bindings[slot - SLOT_COUNT].native)
		return NULL;
	return a;
}

bool vrx_registry_gpu_range(const vrx_resources_t *r, vrx_buffer_slice_t slice)
{
	uint32_t slot = slot_of(slice.buffer);
	if (slot >= SLOT_COUNT) {
		const vrx_resolved_buffer_t *a = transient(&r->transients[r->ring->frame_index], slot);
		return a && a->handle.id == slice.buffer.id && gpu_range(r->ring->uploads, slot, a->usage, a->bytes, slice);
	}
	if (!r->slots[slot])
		return false;
	const allocation_t *a = r->slots[slot];
	return a->handle.id == slice.buffer.id && gpu_range(r->ring->uploads, slot, a->desc.usage, a->desc.byte_size, slice);
}

static bool transfer_aligned(vrx_buffer_slice_t slice)
{
	return !((slice.byte_offset | slice.byte_size) & 3u);
}

bool vrx_registry_pin_copy(vrx_resources_t *r, vrx_buffer_slice_t source, vrx_buffer_slice_t destination)
{
	vrx_buffer_slice_t operands[] = {source, destination};
	uint32_t           pins       = 0;
	for (unsigned i = 0; i < 2; ++i) {
		vrx_buffer_slice_t s    = operands[i];
		uint32_t           slot = slot_of(s.buffer);
		if (!transfer_aligned(s) || !vrx_registry_gpu_range(r, s))
			return false;
		if (slot >= VRX_FRAME_ARENAS)
			pins |= vrx_buffer_pin(s.buffer);
	}
	atomic_fetch_or_explicit(&r->recording, pins, memory_order_relaxed);
	return true;
}

static bool compute_usage(vrx_buffer_usage_t usage, uint32_t bytes, uint32_t limit)
{
	return (usage & VRX_BUFFER_COMPUTE) && bytes <= limit;
}

bool vrx_registry_pin_compute(vrx_resources_t *r, vrx_buffer_slice_t slice, uint32_t limit)
{
	if (!transfer_aligned(slice) || !vrx_registry_gpu_range(r, slice))
		return false;
	uint32_t slot = slot_of(slice.buffer);
	if (slot >= SLOT_COUNT) {
		const vrx_resolved_buffer_t *a = transient(&r->transients[r->ring->frame_index], slot);
		return compute_usage(a->usage, a->bytes, limit);
	}
	const vrx_buffer_desc_t *d = &r->slots[slot]->desc;
	if (!compute_usage(d->usage, d->byte_size, limit))
		return false;
	if (slot >= VRX_FRAME_ARENAS)
		atomic_fetch_or_explicit(&r->recording, 1u << slot, memory_order_relaxed);
	return true;
}

bool vrx_registry_compute(const vrx_snapshot_t *s, vrx_buffer_slice_t slice, uint32_t limit)
{
	if (!vrx_registry_transfer(s, slice))
		return false;
	const vrx_resolved_buffer_t *a = resolve(s, slot_of(slice.buffer));
	return compute_usage(a->usage, a->bytes, limit);
}

bool vrx_registry_indirect(const vrx_snapshot_t *s, vrx_buffer_slice_t slice)
{
	if (!vrx_registry_transfer(s, slice))
		return false;
	return (resolve(s, slot_of(slice.buffer))->usage & VRX_BUFFER_INDIRECT) != 0;
}

bool vrx_registry_transfer(const vrx_snapshot_t *r, vrx_buffer_slice_t slice)
{
	uint32_t                     slot = slot_of(slice.buffer);
	const vrx_resolved_buffer_t *a    = resolve(r, slot);
	if (!a)
		return false;
	return transfer_aligned(slice) && a->handle.id == slice.buffer.id && gpu_range(r->uploads, slot, a->usage, a->bytes, slice);
}

/* Resolve every pinned allocation once per trust boundary. Released pins
 * still reference the original allocation until submission or cancellation. */
void vrx_registry_resolve(const vrx_resources_t *r, vrx_snapshot_t *out)
{
	*out          = (vrx_snapshot_t){.transients = &r->transients[r->ring->frame_index], .uploads = r->ring->uploads, .device = r->device};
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
	uint32_t                     slot = slot_of(slice.buffer);
	const vrx_resolved_buffer_t *a    = resolve(r, slot);
	if (!a)
		return false;
	return a->handle.id == slice.buffer.id && (a->usage & usage) && slice.byte_size &&
	       (uint64_t)slice.byte_offset + slice.byte_size <= a->bytes;
}

static bool available(const vrx_snapshot_t *r, vrx_buffer_slice_t slice, vrx_buffer_usage_t usage)
{
	uint32_t slot = slot_of(slice.buffer);
	return descriptor_fits(r, slice, usage) && (slot >= VRX_FRAME_ARENAS || vrx_uploads_cover(r->uploads, slot, slice));
}

bool vrx_registry_records(const vrx_snapshot_t *s, vrx_buffer_slice_t records)
{
	return !(records.byte_offset % 16) && available(s, records, VRX_BUFFER_STORAGE);
}

bool vrx_registry_binding(const vrx_snapshot_t *r, vrx_buffer_slice_t slice,
uint32_t element_size, vrx_buffer_usage_t usage)
{
	return available(r, slice, usage) &&
	       (usage == VRX_BUFFER_VERTEX ? vrx_vertex_layout(slice, element_size) : vrx_index_layout(slice, element_size));
}

bool vrx_registry_geometry(const vrx_snapshot_t *r, const vrx_geometry_t *g, bool indexed)
{
	return vrx_geometry_layout(g, indexed) && available(r, g->vertices, VRX_BUFFER_VERTEX) &&
	       (!indexed || available(r, g->indices, VRX_BUFFER_INDEX));
}

void *vrx_registry_frame(const vrx_resources_t *r, vrx_frame_arena_t arena)
{
	return r->slots[arena]->native;
}

void *vrx_registry_native(const vrx_resources_t *r, vrx_buffer_handle_t buffer)
{
	uint32_t slot = slot_of(buffer);
	if (slot >= SLOT_COUNT)
		return r->transients[r->ring->frame_index].bindings[slot - SLOT_COUNT].native;
	return r->slots[slot]->native;
}

const vrx_transient_binding_t *vrx_transient_output(vrx_output_t key)
{
	if (!key.resources || !key.generation)
		return NULL;
	for (uint32_t i = 0; i < VRX_FRAMES_IN_FLIGHT; i++) {
		const vrx_transient_frame_t *f = &key.resources->transients[i];
		if (f->published != key.generation)
			continue;
		for (uint32_t j = 0; j < f->count; j++)
			if (f->bindings[j].exported && f->bindings[j].storage.slot == key.slot)
				return f->bindings + j;
	}
	return NULL;
}
