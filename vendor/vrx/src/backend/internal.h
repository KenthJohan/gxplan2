#pragma once
#include "vrx/vrx_renderer.h"
#include "../resources/compute.h"
#include "../vrx_t2.h"

/* Only the shared validator can publish a list for unchecked replay. */
typedef struct {
	const vrx_t2cmd_list_t *list;
	uint32_t                slot;
	size_t                  uniform_count;
	uint32_t                material_span, dispatches, generated_bindings;
	uint64_t                compute[VRX_PIN_WORDS];
	uint32_t                buffers;
	uint32_t                writes[VRX_BUFFER_SLOTS];
	bool                    renders;
	uint32_t                targets; /* Bit per used window, bit zero for frame color. */
	uint64_t                pipelines[VRX_PIN_WORDS], materials[VRX_PIN_WORDS];
} vrx_validated_frame_t;

typedef struct {
	uint32_t first[VRX_COMPUTE_BINDINGS], count[VRX_COMPUTE_BINDINGS];
} vrx_compute_ranges_t;

bool                 vrx_check_dispatch(const vrx_snapshot_t *, const vrx_t2cmd_dispatch_t *, const vrx_scheduled_dispatch_t *, uint32_t *buffers, uint32_t *writes);
vrx_compute_ranges_t vrx_compute_ranges(const vrx_t2cmd_dispatch_t *cmd);

typedef struct vrx_backend_state vrx_backend_state_t;

/* A failed acquisition consumes no slot. A skipped target still has a
 * completion token. A partial replay retains all validated bindings. */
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
	bool (*create_slots)(vrx_backend_t *);
	void *(*map)(vrx_backend_state_t *, uint32_t slot);
	void (*unmap)(vrx_backend_state_t *, uint32_t slot);
	vrx_submission_t (*submit)(const vrx_backend_t *, const vrx_validated_frame_t *);
	/* Successful waits release their token. Failed waits retain ownership. */
	bool (*wait)(vrx_backend_state_t *, uint32_t slot);
	bool (*idle)(vrx_backend_state_t *);
	void (*release_window)(vrx_backend_state_t *, uint32_t slot);
	vrx_initial_upload_t (*initialize)(vrx_backend_state_t *, void *, const void *, uint32_t);
	void *(*create_compute)(vrx_backend_state_t *, const vrx_compute_desc_t *, const uint32_t local[3]);
	void (*destroy_compute)(void *, void *);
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
	vrx_compute_registry_t   compute;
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

/* Allocate an identity between frames. Publish only after native setup. */
vrx_target_handle_t vrx_window_identity(vrx_renderer_t *, vrx_target_handle_t *out);

/* Both consume the native owner, including on failure. */
bool            vrx_backend_open(vrx_backend_t *, vrx_backend_state_t *, const vrx_frame_limits_t *, uint32_t limit);
vrx_renderer_t *vrx_renderer_open(vrx_backend_state_t *, const vrx_renderer_desc_t *);
const char     *vrx_validate_commands(const vrx_backend_t *, const vrx_t2cmd_list_t *, vrx_validated_frame_t *);
