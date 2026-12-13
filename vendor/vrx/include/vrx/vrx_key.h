#pragma once

/** @file
 *  @brief 64-bit render ordering key layout.
 *
 *  Keys sort ascending as 8-bit pass, 16-bit pipeline, 16-bit material, then
 *  24-bit depth. State-first sorting cannot preserve depth across materials.
 *  For ranked sorting the low field instead specifies a unique order per pass.
 */

#include <stdint.h>

/** @brief Bit shift of the pass field. */
#define VRX_KEY_PASS_SHIFT 56
/** @brief Bit shift of the pipeline-handle field. */
#define VRX_KEY_PIPE_SHIFT 40
/** @brief Bit shift of the material-handle field. */
#define VRX_KEY_MATERIAL_SHIFT 24
/** @brief Mask of the low 24-bit depth field. */
#define VRX_KEY_DEPTH_MASK 0xFFFFFF

/** @brief Build an ascending render-order key.
 *
 *  @param pass 8-bit pass identifier.
 *  @param pipe 16-bit pipeline identifier.
 *  @param material 16-bit material identifier.
 *  @param depth24 Low 24 bits are used as the final ordering component.
 *  @return Encoded `uint64_t` sort key.
 *  @warning Producer hot path. This is integer packing only; keep key
 *  construction allocation-free and side-effect-free.
 */
#define VRX_KEY_MAKE(pass, pipe, material, depth24) (((uint64_t)(pass) << VRX_KEY_PASS_SHIFT) | ((uint64_t)(pipe) << VRX_KEY_PIPE_SHIFT) | ((uint64_t)(material) << VRX_KEY_MATERIAL_SHIFT) | ((uint64_t)((depth24) & VRX_KEY_DEPTH_MASK)))

/** @brief Decode the pass field from a sort key. */
#define VRX_KEY_GET_PASS(key) (((key) >> VRX_KEY_PASS_SHIFT) & 0xFF)
/** @brief Decode the pipeline field from a sort key. */
#define VRX_KEY_GET_PIPE(key) (((key) >> VRX_KEY_PIPE_SHIFT) & 0xFFFF)
/** @brief Decode the material field from a sort key. */
#define VRX_KEY_GET_MATERIAL(key) (((key) >> VRX_KEY_MATERIAL_SHIFT) & 0xFFFF)
/** @brief Decode the low 24-bit depth field from a sort key. */
#define VRX_KEY_GET_DEPTH(key) ((key) & VRX_KEY_DEPTH_MASK)

/** @brief Compare passes and explicit ranks without considering binding state. */
#define VRX_KEY_RANKED(key) ((key) & (UINT64_C(0xff00000000000000) | VRX_KEY_DEPTH_MASK))
