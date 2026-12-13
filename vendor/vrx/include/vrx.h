#pragma once

/** @file
 *  @brief Umbrella include for the VRX rendering command library.
 *
 *  VRX separates frame work into concurrent command/staging producers, a joined
 *  sort and compile boundary, and backend execution. API comments identify
 *  producer hot paths, frame-boundary work, and setup/teardown operations so
 *  callers can keep allocation, validation, and synchronization out of the
 *  wrong phase.
 *
 *  The normal frame order is begin, stream begin, concurrent allocation and command
 *  submission, sort, compile, and submit. See the VRX README for the full
 *  lifecycle and draw contracts.
 */

#include <stdint.h>
#include <stddef.h>
#include "vrx/vrx_resource.h"
#include "vrx/vrx_buffer.h"
#include "vrx/vrx_geometry.h"
#include "vrx/vrx_stream.h"
#include "vrx/vrx_key.h"
#include "vrx/vrx_t2_sdlgpu.h"
#include "vrx/vrx_gcmd.h"
#include "vrx/vrx_gring.h"
#include "vrx/vrx_transforms.h"
#include "vrx/vrx_t2.h"
