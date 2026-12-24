#pragma once

typedef struct {
	uint64_t decoded, records;
#ifdef VRX_RESERVATIONS
	uint64_t compiler_validation_ns;
#endif
#ifdef VRX_SELECTION_TIMING
	uint64_t allocate_ns, reserve_ns, walk_ns, selection_bytes, capacity_bytes;
#endif
	uint64_t decode_ns, full_ns, no_registry_ns, no_draw_ns, no_mask_ns, probes_ns;
#ifdef VRX_LAYOUT
	uint64_t offset;
#endif
} Validation;

void        observe_validation(const vrx_backend_t *, const vrx_t2cmd_list_t *, Validation *);
void        print_validation(Validation);
extern bool validation_audit, validation_stages;
