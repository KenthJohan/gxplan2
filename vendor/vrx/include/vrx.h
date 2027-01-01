#pragma once

/** @file
 *  @brief Portable Work compiler and rendering command interfaces.
 *
 *  VRX separates frame work into concurrent command/staging producers, a joined
 *  compile boundary, and backend execution. API comments identify
 *  producer hot paths, frame-boundary work, and setup/teardown operations so
 *  callers can keep allocation, validation, and synchronization out of the
 *  wrong phase.
 *
 *  Start managed recording with vrx_renderer_begin, vrx_renderer_begin_graph
 *  or vrx_renderer_begin_plan. Obtain workers with vrx_renderer_encoder.
 *  Join before vrx_renderer_end, separate compile and submit, or cancellation.
 *  See the VRX README for the lifecycle and draw contracts.
 */

#include <stdint.h>
#include <stddef.h>
#include "vrx/vrx_work.h"
#include "vrx/vrx_resource.h"
#include "vrx/vrx_buffer.h"
#include "vrx/vrx_geometry.h"
#include "vrx/vrx_compute.h"
#include "vrx/vrx_logical.h"
#include "vrx/vrx_graph.h"
#include "vrx/vrx_plan.h"
#include "vrx/vrx_frame.h"
#include "vrx/vrx_backend.h"
#include "vrx/vrx_gcmd.h"
#include "vrx/vrx_gring.h"
#include "vrx/vrx_t2.h"
#include "vrx/vrx_renderer.h"
#include "vrx/vrx_record.h"
#include "vrx/vrx_elements.h"
