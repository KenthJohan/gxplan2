#pragma once

/** @file
 *  @brief Thread-bucketed command recording and sorting.
 *
 *  A stream owns fixed per-thread command and payload storage. Recorders may
 *  submit concurrently only when every recorder uses a distinct thread id.
 *  Producers must join before sorting, reading the sorted snapshot, clearing,
 *  or destroying the stream.
 */

#include "vrx/vrx_resource.h"
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/** @brief Public index for one submitted command.
 *
 *  The entry points into the payload arena of the bucket identified by
 *  `thread_id`. Entries are 16-byte aligned and exactly 16 bytes on the
 *  supported platforms.
 *
 *  @warning Treat stream storage as owned by vrx_stream_t. Do not construct or
 *  mutate entries manually; obtain them only through the sorted snapshot.
 */
typedef struct __attribute__((aligned(16))) {
	uint64_t key;            /**< Primary ascending sort key. */
	uint32_t payload_offset; /**< Byte offset in the owning bucket arena. */
	uint16_t thread_id;      /**< Owning bucket id. */
	uint16_t tag;            /**< Payload type tag. */
} vrx_sortentry_t;

/** @brief Fixed-capacity payload arena owned by one producer bucket. */
typedef struct {
	uint8_t *buffer;   /**< Arena allocation. */
	size_t   head;     /**< Next writable byte. */
	size_t   capacity; /**< Maximum arena payload bytes. */
} vrx_arena_t;

/** @brief Thread-local command storage within a stream. */
typedef struct {
	vrx_sortentry_t *indices;  /**< Fixed command-index allocation. */
	size_t           count;    /**< Number of submitted entries. */
	size_t           capacity; /**< Maximum entry count. */
	vrx_arena_t      arena;    /**< Fixed copied-payload arena. */
} vrx_tbucket_t;

/** @brief Reusable, fixed-capacity command stream. */
typedef struct {
	vrx_resources_t *resources;   /**< Registry of the recording frame. */
	uint64_t         generation;  /**< Frame captured by stream begin. */
	vrx_tbucket_t   *buckets;     /**< Per-producer bucket storage. */
	size_t           num_threads; /**< Number of producer buckets. */

	vrx_sortentry_t *sorted;       /**< Gathered sorted snapshot. */
	vrx_sortentry_t *scratch;      /**< Temporary radix-sort destination. */
	size_t           sorted_count; /**< Number of entries in the snapshot. */
	size_t           sorted_cap;   /**< Maximum snapshot entry count. */
	bool             sorted_valid; /**< Snapshot exists; not proof of freshness. */
	bool             ranked;       /**< Order by pass and unique low 24-bit rank. */
	uint64_t         sort_ns;      /**< Gather and sort duration of this snapshot. */
} vrx_stream_t;

/** @brief Allocate and initialize a stream.
 *
 *  This is a setup operation and performs all stream storage allocation up
 *  front. Submission therefore allocates neither heap memory nor handles.
 *  A failed initialization leaves the object finalized and zeroed.
 *
 *  @param[out] s Stream to initialize.
 *  @param[in] num_threads Number of independently writable producer buckets.
 *  @param[in] max_cmds_per_thread Maximum command entries per bucket.
 *  @param[in] arena_bytes Maximum payload bytes per bucket.
 *  @return true on success, false for invalid sizes or allocation failure.
 *  @note Not a hot path. Initialize once and reuse across frames.
 */
bool vrx_stream_init(vrx_stream_t *s, size_t num_threads, size_t max_cmds_per_thread, size_t arena_bytes);

/** @brief Reset buckets and bind the stream to an active recording frame.
 *  @param[in,out] s Initialized stream with joined producers.
 *  @param[in] resources Registry kept alive throughout recording and compilation.
 *  @return False unless the stream is initialized and a frame is active.
 */
bool vrx_stream_begin(vrx_stream_t *s, vrx_resources_t *resources);

/** @brief Reset all buckets and invalidate the sorted snapshot.
 *
 *  No producer or reader may access the stream concurrently with this call.
 *  @param[in,out] s Initialized stream.
 *  @note Frame-boundary hot path. Runs in $O(num_threads)$ without allocation.
 */
void vrx_stream_clear(vrx_stream_t *s);

/** @brief Release all storage owned by a stream and zero it.
 *  @param[in,out] s Initialized stream.
 *  @note Not a hot path. No frame work may reference the stream concurrently.
 */
void vrx_stream_fini(vrx_stream_t *s);

/** @brief Gather buckets and sort the snapshot with C library qsort.
 *
 *  Use only after all producers have joined. Equal-key ordering is not
 *  specified. A successful submission after this call invalidates semantic
 *  freshness until the snapshot is sorted again.
 *
 *  @param[in,out] s Stream to sort.
 *  @note Frame-boundary hot path. General comparison sorting; expected cost is
 *  $O(n log n)$. Prefer @ref vrx_stream_rsort for the VRX frame pipeline.
 */
void vrx_stream_qsort(vrx_stream_t *s);

/** @brief Gather buckets and radix-sort the snapshot by ascending 64-bit key.
 *
 *  The operation reuses the stream's preallocated sorted and scratch buffers.
 *  Use only after all producers have joined. Equal-key ordering is not a stable
 *  guarantee. Submission after sorting requires sorting again before compile.
 *
 *  @param[in,out] s Stream to sort.
 *  @note Frame-boundary hot path. Runs $O(n)$ with fixed radix bookkeeping and
 *  no heap allocation; avoid adding per-command work here.
 */
void vrx_stream_rsort(vrx_stream_t *s);

/** @brief Sort by pass and caller-provided rank, ignoring pipeline and material.
 *  @param[in,out] s Joined stream with a unique low 24-bit rank per pass.
 *  @note Frame boundary. Comparison sort for an explicitly specified order.
 */
void vrx_stream_sort_ranked(vrx_stream_t *s);

/** @brief Resolve a sorted entry to its copied payload.
 *
 *  The returned pointer remains valid until the bucket is cleared or the
 *  stream is destroyed. A new allocation in the same bucket does not invalidate
 *  existing entries.
 *
 *  @param[in] s Stream that owns @p e.
 *  @param[in] e Entry from the current sorted snapshot.
 *  @return Pointer to the copied payload.
 *  @warning Hot helper. Keep this as a few arithmetic operations; it is called
 *  repeatedly during compilation and validation.
 */
void *vrx_stream_payload(const vrx_stream_t *s, vrx_sortentry_t e);
