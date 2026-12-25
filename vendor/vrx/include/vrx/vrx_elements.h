#pragma once
/** @file
 * @brief Persistent CPU descriptions. See the renderer contract for publication and asset ownership.
 */
#include "vrx/vrx_record.h"

/** @brief A single-writer edit or an immutable published revision. */
typedef struct vrx_element_table vrx_element_table_t;

/** @brief Identity of one occupant across edits and ECS migrations. */
typedef struct {
	uint64_t generation; /**< Zero indicates an invalid handle. */
	uint32_t slot;       /**< Stable destination independent of entity and row. */
} vrx_element_handle_t;

/** @brief View-independent asset revisions. Resolve keys separately per view. */
typedef struct {
	uint64_t     geometry; /**< Nonzero geometry key. */
	uint64_t     material; /**< Nonzero material key. */
	uint64_t     pipeline; /**< Nonzero pipeline key. */
	vrx_layout_t layout;   /**< Instance layout, or zero for array drawing. */
} vrx_element_desc_t;

/** @brief Start an empty edit with capacity slots, or return NULL on failure.
 * @param capacity Number of stable slots.
 * @return New edit or NULL.
 */
vrx_element_table_t *vrx_elements_create(uint32_t capacity);
/** @brief Fork a published revision for editing, or return NULL on failure.
 * @param source Retained immutable revision.
 * @return New edit or NULL.
 */
vrx_element_table_t *vrx_elements_edit(const vrx_element_table_t *source);
/** @brief Seal an edit once. The caller retains the initial owner reference.
 * @param edit Exclusive unpublished table.
 * @return True on first publication.
 */
bool vrx_elements_publish(vrx_element_table_t *edit);
/** @brief Acquire another reference to a published revision.
 * @param table Owned table reference.
 * @return True if acquired.
 */
bool vrx_elements_retain(vrx_element_table_t *table);
/** @brief Drop one reference, or cancel an unpublished edit.
 * @param table Owned table reference.
 */
void vrx_elements_release(vrx_element_table_t *table);
/** @brief Insert into a vacant slot. Return an invalid handle on failure.
 * @param edit Exclusive unpublished table.
 * @param slot Zero-based destination.
 * @param desc Source asset keys and layout copied by value.
 * @return New handle, or zero on failure.
 */
vrx_element_handle_t vrx_element_insert(vrx_element_table_t *edit, uint32_t slot, vrx_element_desc_t desc);
/** @brief Replace the current occupant's description, preserving its handle.
 * @param edit Exclusive unpublished table.
 * @param handle Generation and slot of the current occupant.
 * @param desc Source asset keys and layout copied by value.
 * @return True if replaced.
 */
bool vrx_element_update(vrx_element_table_t *edit, vrx_element_handle_t handle, vrx_element_desc_t desc);
/** @brief Invalidate the handle in this edit and its descendants.
 * @param edit Exclusive unpublished table.
 * @param handle Generation and slot of the current occupant.
 * @return True if erased.
 */
bool vrx_element_remove(vrx_element_table_t *edit, vrx_element_handle_t handle);
/** @brief Borrow until revision release. Return NULL for edits and stale handles.
 * @param table Owned table reference.
 * @param handle Generation and slot of the current occupant.
 * @return Borrowed description or NULL.
 */
const vrx_element_desc_t *vrx_element_get(const vrx_element_table_t *table, vrx_element_handle_t handle);
/** @brief Next contiguous written run at or after first. Zero count ends iteration.
 * @param table Owned table reference.
 * @param first First slot to examine.
 * @return Run or zero count at end.
 */
vrx_elements_t vrx_elements_changed(const vrx_element_table_t *table, uint32_t first);
/** @brief Requested bytes reachable from this revision including shared pages.
 * @param table Owned table reference.
 * @return Total storage in bytes.
 */
size_t vrx_elements_bytes(const vrx_element_table_t *table);
