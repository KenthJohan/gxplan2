#pragma once

/** @file
 *  @brief Umbrella include for the VRX rendering command library.
 *
 *  Begin a frame, record ordered commands and staging data, join producers,
 *  then validate and submit. See the VRX README for ownership and lifetimes.
 */

#include <stdint.h>
#include <stddef.h>
#include "vrx/vrx_resource.h"
#include "vrx/vrx_pipeline.h"
#include "vrx/vrx_cmd.h"
#include "vrx/vrx_t2.h"
#include "vrx/vrx_gring.h"
#include "vrx/vrx_sdlgpu.h"
