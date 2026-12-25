#pragma once
#include "vrx/vrx_gring.h"
#include "vrx/vrx_texture.h"

/* A zero stride denotes an native pipeline with caller-checked vertex and sampler bindings. */
typedef struct {
	uint32_t     stride, samplers;
	vrx_layout_t instances;
} vrx_pipeline_inputs_t;

/* Opaque equality keys only. The compiler never dereferences native objects. */
typedef struct {
	uint64_t texture, sampler;
} vrx_sampler_pair_t;

/* Use the host's monotonic clock for all nested measurements. */
typedef uint64_t (*vrx_clock_t)(void);

typedef struct {
	struct vrx_compute_registry *compute;
	vrx_clock_t                  clock_ns;
	void                        *context;
	uint32_t                     max_instances;
	bool (*pipeline)(const void *context, uint32_t index, vrx_pipeline_inputs_t *inputs);
	bool (*material)(const void *context, uint32_t index, vrx_material_views_t *views);
	vrx_sampler_pair_t (*pair)(const void *context, uint32_t material, uint32_t slot);
} vrx_device_t;

/* Backend allocation interface. Only the backend interprets native pointers. */
typedef struct {
	void *context;
	void *(*create)(void *context, const vrx_buffer_desc_t *desc, vrx_resource_lifetime_t lifetime);
	void (*destroy)(void *context, vrx_memory_class_t memory, void *native);
	/* The optional alias operation creates a distinct image on the same memory. */
	void *(*create_color)(void *context, uint32_t width, uint32_t height, bool bgra);
	void *(*alias_color)(void *context, void *owner);
	void (*destroy_color)(void *context, void *native);
} vrx_buffer_ops_t;
