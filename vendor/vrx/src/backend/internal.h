#pragma once
#include "vrx/vrx_renderer.h"
#include "../resources/bindings.h"
#include "../vrx_t2.h"

/* Only the shared validator can publish a list for unchecked replay. */
typedef struct {
	const vrx_t2cmd_list_t *list;
	uint32_t                slot;
	size_t                  uniform_count;
	uint32_t                material_span;
} vrx_validated_frame_t;

/* A zero stride denotes an opaque native pipeline with caller-checked inputs. */
typedef struct {
	uint32_t stride, samplers;
	bool     indexed;
} vrx_pipeline_inputs_t;

typedef struct vrx_backend_state vrx_backend_state_t;

/* A failed acquisition consumes no slot. A skipped target still has a
 * completion token. A partial replay retains every pin, even on failure. */
typedef enum {
	VRX_NOT_SUBMITTED,
	VRX_SKIPPED,
	VRX_SUBMITTED,
	VRX_PARTIAL,
	VRX_UNFENCED,
	VRX_EMPTY_UNFENCED
} vrx_submission_t;

typedef enum {
	VRX_UPLOAD_FAILED,
	VRX_UPLOAD_COMPLETE,
	VRX_UPLOAD_PENDING
} vrx_initial_upload_t;

typedef struct {
	bool (*error)(const char *format, ...);
	bool (*offscreen)(const vrx_backend_state_t *);
	bool (*pipeline)(const vrx_backend_state_t *, uint32_t, vrx_pipeline_inputs_t *);
	bool (*create_slots)(vrx_backend_state_t *, uint32_t bytes);
	void *(*map)(vrx_backend_state_t *, uint32_t slot);
	void (*unmap)(vrx_backend_state_t *, uint32_t slot);
	vrx_submission_t (*submit)(const vrx_backend_t *, const vrx_validated_frame_t *);
	/* Successful waits release their token. Failed waits retain ownership. */
	bool (*wait)(vrx_backend_state_t *, uint32_t slot);
	bool (*idle)(vrx_backend_state_t *);
	vrx_initial_upload_t (*initialize)(vrx_backend_state_t *, void *, const void *, uint32_t);
	void (*destroy_pipeline)(void *, void *);
	void (*destroy_material)(void *, void *);
	/* Also unwinds partial setup. Called last, after all registrations. */
	void (*close)(vrx_backend_state_t *);
} vrx_backend_ops_t;

/* First member of each native owner. The common path alone rotates slots,
 * publishes pins, and decides when completion permits reclamation. */
struct vrx_backend_state {
	const vrx_backend_ops_t *ops;
	vrx_capabilities_t       caps;
	vrx_buffer_ops_t         buffers;
	vrx_device_t             device;
	vrx_bindings_t          *bindings;
	uint32_t                 slot;
	bool                     presentation_pending; /* A render fence alone does not drain presentation. */
	bool                     pending[VRX_FRAMES_IN_FLIGHT];
	/* Only an unfenced frame with native references needs slot retirement
	 * after idle. A setup upload owns its destination in the registry. */
	enum { VRX_READY,
		VRX_WAIT_IDLE,
		VRX_WAIT_IDLE_FRAME } recovery;
	uint64_t frame_start_ns;
};

struct vrx_renderer {
	vrx_frame_t           frame;
	vrx_t2cmd_list_t      commands;
	vrx_backend_t         backend;
	vrx_compile_mode_t    mode;
	const vrx_executor_t *executor;
	vrx_bindings_t        bindings;
};

/* Both consume the native owner, including on failure. */
bool            vrx_backend_open(vrx_backend_t *, vrx_backend_state_t *, const vrx_frame_limits_t *, uint32_t limit);
vrx_renderer_t *vrx_renderer_open(vrx_backend_state_t *, const vrx_renderer_desc_t *);
const char     *vrx_validate_commands(const vrx_backend_t *, const vrx_t2cmd_list_t *, vrx_validated_frame_t *);
#ifdef VRX_BENCH_VALIDATION
enum { UPLOAD_COST,
	PASS_COST,
	BIND_COST,
	DRAW_COST,
	COST_COUNT };
typedef struct {
	uint64_t ns[COST_COUNT];
	unsigned count[COST_COUNT];
} vrx_validation_cost_t;
extern vrx_validation_cost_t vrx_validation_cost;
#endif
