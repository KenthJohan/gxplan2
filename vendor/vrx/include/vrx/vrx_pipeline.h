#pragma once

/** @file
 *  @brief Backend-neutral graphics pipeline binding requirements.
 */

#include <stdint.h>

/** @brief Required binding slots; bit N represents slot N. */
typedef struct {
	uint32_t vertex_buffers;   /**< Vertex buffer slots. */
	uint32_t vertex_storage;   /**< Vertex storage-buffer slots. */
	uint32_t fragment_storage; /**< Fragment storage-buffer slots. */
	uint32_t vertex_samplers;  /**< Vertex sampler slots. */
	uint32_t fragment_samplers; /**< Fragment sampler slots. */
	uint32_t vertex_uniforms;  /**< Vertex uniform slots. */
	uint32_t fragment_uniforms; /**< Fragment uniform slots. */
} vrx_pipeline_requirements_t;
