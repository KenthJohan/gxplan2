#pragma once
#include <stdint.h>

#define VRX_KEY_PASS_SHIFT 56
#define VRX_KEY_PIPE_SHIFT 40
#define VRX_KEY_MATERIAL_SHIFT 24
#define VRX_KEY_DEPTH_MASK 0xFFFFFF

#define VRX_KEY_MAKE(pass, pipe, material, depth24) (((uint64_t)(pass) << VRX_KEY_PASS_SHIFT) | ((uint64_t)(pipe) << VRX_KEY_PIPE_SHIFT) | ((uint64_t)(material) << VRX_KEY_MATERIAL_SHIFT) | ((uint64_t)((depth24) & VRX_KEY_DEPTH_MASK)))

#define VRX_KEY_GET_PASS(key) (((key) >> VRX_KEY_PASS_SHIFT) & 0xFF)
#define VRX_KEY_GET_PIPE(key) (((key) >> VRX_KEY_PIPE_SHIFT) & 0xFFFF)
#define VRX_KEY_GET_MATERIAL(key) (((key) >> VRX_KEY_MATERIAL_SHIFT) & 0xFFFF)
#define VRX_KEY_GET_DEPTH(key) ((key) & VRX_KEY_DEPTH_MASK)
