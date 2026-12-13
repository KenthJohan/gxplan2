#pragma once

#include "vrx/vrx_geometry.h"
#include "vrx/vrx_gring.h"

/* Backend allocation interface. Only the backend interprets native pointers. */
typedef struct {
	void *context;
	void *(*create)(void *context, const vrx_buffer_desc_t *desc);
	void (*destroy)(void *context, vrx_memory_class_t memory, void *native);
} vrx_buffer_ops_t;

vrx_resources_t *vrx_registry_create(vrx_buffer_ops_t ops, const vrx_gring_allocator_t *ring);
void             vrx_registry_destroy(vrx_resources_t *resources);
bool             vrx_registry_import(vrx_resources_t *resources, void *native, const vrx_buffer_desc_t *desc, vrx_buffer_handle_t *out);

/* One recording at a time, multiple independent submitted frame slots. */
uint64_t vrx_next_generation(void);
void     vrx_registry_begin(vrx_resources_t *resources);
void     vrx_registry_end(vrx_resources_t *resources, bool submitted);
void     vrx_registry_complete(vrx_resources_t *resources, uint32_t slot);
uint64_t vrx_registry_generation(const vrx_resources_t *resources);
bool     vrx_registry_active(const vrx_resources_t *resources, const vrx_gring_allocator_t *ring, uint64_t generation);

/* Pin only live identities. Validation and replay use the pinned snapshot. */
bool                vrx_registry_pin(vrx_resources_t *resources, uint64_t generation, const vrx_geometry_t *geometry,
               const vrx_buffer_slice_t *transforms);
bool                vrx_registry_binding(const vrx_resources_t *resources, vrx_buffer_slice_t slice,
               uint32_t element_size, vrx_buffer_usage_t usage);
bool                vrx_registry_geometry(const vrx_resources_t *resources, const vrx_geometry_t *geometry, bool indexed);
bool                vrx_registry_storage(const vrx_resources_t *resources, vrx_buffer_slice_t slice);
vrx_buffer_handle_t vrx_frame_buffer(uint64_t generation, vrx_dynamic_buffer_t role);
void               *vrx_registry_native(const vrx_resources_t *resources, vrx_buffer_handle_t buffer);
