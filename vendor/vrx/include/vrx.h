#pragma once

/** @file
 *  @brief Umbrella include for the VRX rendering command library.
 *
 *  VRX separates frame work into concurrent command/staging producers, a joined
 *  compile boundary, and backend execution. API comments identify
 *  producer hot paths, frame-boundary work, and setup/teardown operations so
 *  callers can keep allocation, validation, and synchronization out of the
 *  wrong phase.
 *
 *  Managed frames use vrx_renderer_begin, concurrent allocation and recording,
 *  a producer join and vrx_renderer_end. Explicit compile and submit are available. See the VRX README for the full
 *  lifecycle and draw contracts.
 */

#include <stdint.h>
#include <stddef.h>
#include "vrx/vrx_resource.h"
#include "vrx/vrx_buffer.h"
#include "vrx/vrx_geometry.h"
#include "vrx/vrx_compute.h"
#include "vrx/vrx_logical.h"
#include "vrx/vrx_graph.h"
#include "vrx/vrx_frame.h"
#include "vrx/vrx_backend.h"
#include "vrx/vrx_gcmd.h"
#include "vrx/vrx_gring.h"
#include "vrx/vrx_transforms.h"
#include "vrx/vrx_t2.h"
#include "vrx/vrx_renderer.h"
