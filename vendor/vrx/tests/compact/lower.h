#pragma once
#include "runs.h"
#include "compiler/plan.h"

bool   run_instantiate(const vrx_recording_t *r, const vrx_snapshot_t *snapshot);
bool   run_order(const vrx_phase_plan_t *phase, uint64_t *next);
bool   run_instances(const vrx_workspace_t *workspace, const vrx_gring_allocator_t *ring);
bool   run_resolve(vrx_packet_t *p, const vrx_recording_t *r, size_t remaining);
size_t run_selection_count(const vrx_workspace_t *w);
void   run_freeze(const vrx_phase_plan_t *phase, vrx_upload_plan_t *plan);
