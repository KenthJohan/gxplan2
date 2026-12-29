#pragma once
/** @file
 * @brief Frame-local and reusable graph recording. Join exclusive encoders before compilation.
 */
#include "vrx/vrx_renderer.h"

/** @brief Select the current extent of one graph-owned slot before compilation.
 * @param encoder Active plan worker.
 * @param slot Abstract storage slot.
 * @param width Buffer bytes or pixel width.
 * @param height Zero for buffers or pixel height.
 * @return True on recording. The join checks duplicates and bounds.
 */
bool vrx_plan_resize(vrx_encoder_t encoder, uint32_t slot, uint32_t width, uint32_t height);

/** @brief Save an output key before joining. Only successful submissions publish outputs.
 * @param encoder Active plan worker.
 * @param slot Abstract storage slot.
 * @return Generation key or zero for an expired encoder.
 */
vrx_output_t vrx_plan_output(vrx_encoder_t encoder, uint32_t slot);

/** @brief A selected run of elements. Zero count selects the remaining elements. */
typedef struct {
	uint32_t first; /**< Zero-based first element. */
	uint32_t count; /**< Number of elements. */
} vrx_elements_t;

/** @brief A storage range relative to a named buffer. Zero size selects the remaining bytes. */
typedef struct {
	uint32_t offset; /**< Bytes from the start of this version. */
	uint32_t size;   /**< Number of bytes. */
} vrx_bytes_t;

/** @brief A resident vertex array. The active extent is count times stride. */
typedef struct {
	vrx_buffer_handle_t buffer; /**< Persistent vertex buffer. */
	uint32_t            count;  /**< Number of vertices. */
	uint32_t            stride; /**< Bytes per vertex. */
	uint32_t            offset; /**< Byte offset of the first vertex. */
	vrx_origin_t        origin; /**< Produced by default or imported initialized. */
} vrx_vertex_range_t;

/** @brief Named vertex and index inputs, reusable across draws. */
typedef struct {
	vrx_version_id_t vertices; /**< Selected vertex array. */
	vrx_version_id_t indices;  /**< Selected index array. */
} vrx_mesh_t;

/** @brief One action on the graph frame's color target. */
typedef struct {
	vrx_load_op_t    load;     /**< Initialization. */
	vrx_store_op_t   store;    /**< Preservation. */
	vrx_version_id_t input;    /**< Required exactly for load. */
	vrx_version_id_t output;   /**< Unique result even for a discarded write. */
	float            clear[4]; /**< Clear color. */
} vrx_graph_color_t;

/** @brief One dependency boundary, optionally shared by multiple draws. */
typedef struct {
	vrx_work_id_t     id;         /**< Unique work ID. */
	vrx_graph_color_t color;      /**< Color action. */
	vrx_phase_order_t order;      /**< Strict by default. Ignored for explicit pass membership. */
	bool              observable; /**< Retain even without a live output. */
	const char       *name;       /**< Optional diagnostic label borrowed through compilation. */
} vrx_graph_render_t;

/** @brief Per-draw binding and order. Use handles on managed frames and slots on low-level frames. */
typedef struct {
	vrx_pipeline_handle_t pipeline; /**< Managed pipeline. */
	vrx_material_handle_t material; /**< Managed material. */
	struct {
		uint32_t pipeline;                 /**< Low-level pipeline slot. */
		uint32_t material;                 /**< Low-level material slot. */
	} slots;                               /**< Borrowed tables. */
	uint32_t                vertex_stride; /**< Pitch when interpreting a byte array as vertices. Zero for typed arrays. */
	uint32_t                sequence;      /**< Unique in the phase. */
	uint32_t                depth;         /**< Increasing distance. */
	uint32_t                flags;         /**< Ordering flags. */
	const vrx_version_id_t *samples;       /**< Selected sampled versions in material order. Copied. */
	uint32_t                sample_count;  /**< Must match the material. */
} vrx_graph_bindings_t;

#define VRX_IDENTITY_MATRIX {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1} /**< Identity model transform. */

/** @brief One array draw. Supply color to define a standalone group or leave it zero to join a named group. */
typedef struct {
	vrx_work_id_t        id;             /**< Render group ID. */
	vrx_graph_bindings_t bindings;       /**< Pipeline, material and ordering. */
	vrx_version_id_t     vertices;       /**< Selected vertex version. */
	vrx_elements_t       vertex_range;   /**< Vertex subrange. */
	float                model[16];      /**< Inline transform. */
	uint32_t             instance_count; /**< Zero selects one. */
	vrx_graph_color_t    color;          /**< Inline strict group action. */
} vrx_graph_array_t;

/** @brief One indexed draw with separate geometry and instance selections. */
typedef struct {
	vrx_work_id_t        id;              /**< Render group ID. */
	vrx_graph_bindings_t bindings;        /**< Pipeline, material and ordering. */
	vrx_mesh_t           mesh;            /**< Selected vertex and index versions. */
	vrx_version_id_t     instances;       /**< Instance array version, including results of overwrites. */
	vrx_elements_t       vertex_range;    /**< Selected vertices. */
	vrx_elements_t       index_range;     /**< Selected indices. */
	vrx_elements_t       instance_range;  /**< Selected instance records. */
	uint32_t             flags;           /**< Indexed batching and logical ID flags. */
	vrx_graph_color_t    color;           /**< Inline strict group action, or zero to join a named group. */
	uint32_t             generation;      /**< Expected occupant generation across a resident run. Zero for frame arrays. */
	vrx_version_id_t     arguments;       /**< CPU argument or plan indexed prefix command, zero for direct. */
	uint32_t             argument_offset; /**< Byte offset relative to the version. Zero for indexed prefixes. */
} vrx_graph_indexed_t;

/** @brief One complete device copy. */
typedef struct {
	vrx_work_id_t    id;          /**< Unique work ID. */
	vrx_version_id_t source;      /**< Read version. */
	vrx_version_id_t destination; /**< Written version. */
	vrx_bytes_t      read;        /**< Range to copy. */
	vrx_bytes_t      write;       /**< Equally sized destination range. */
	bool             observable;  /**< External effect. */
	const char      *name;        /**< Optional borrowed label. */
} vrx_graph_copy_t;

/** @brief One dispatch. Pack each binding set from zero, leaving unused entries zero. */
typedef struct {
	vrx_work_id_t        id;                                 /**< Unique work ID. */
	vrx_compute_handle_t pipeline;                           /**< Registered compute pipeline. */
	uint32_t             groups[3];                          /**< Positive group counts. */
	vrx_version_id_t     reads[VRX_COMPUTE_BINDINGS];        /**< Set zero inputs. */
	vrx_version_id_t     writes[VRX_COMPUTE_BINDINGS];       /**< Set one complete outputs. */
	vrx_bytes_t          read_ranges[VRX_COMPUTE_BINDINGS];  /**< Per-input byte ranges. */
	vrx_bytes_t          write_ranges[VRX_COMPUTE_BINDINGS]; /**< Per-output byte ranges. */
	vrx_version_id_t     prior[VRX_COMPUTE_BINDINGS];        /**< Optional in-place input per write, same range. */
	bool                 observable;                         /**< External effect. */
	const char          *name;                               /**< Optional borrowed label. */
} vrx_graph_dispatch_t;

/** @brief Frame boundary. Begin a managed graph and return encoder zero. A null worker indicates failure.
 * @param renderer Managed renderer with no active generation.
 * @param target Single color view, or zero for target-free work.
 * @return Encoder zero with a null worker on failure.
 */
vrx_encoder_t vrx_graph_begin(vrx_renderer_t *renderer, vrx_texture_view_t target);
/** @brief Frame boundary. Begin a managed plan frame. Join producers before vrx_renderer_end.
 * @param renderer Managed renderer with no active generation.
 * @param plan Owned plan retained independently by the recording.
 * @param choice Index of a supported root set.
 * @param target Single color view or zero for target-free work.
 * @return Encoder zero with a null worker on failure.
 */
vrx_encoder_t vrx_plan_begin(vrx_renderer_t *renderer, vrx_execution_plan_t *plan, uint32_t choice, vrx_texture_view_t target);

/** @brief Hot path. Supply the pipeline and dimensions for a declared compute operation.
 * @param encoder Exclusive encoder of a plan generation.
 * @param id Work ID of the compute operation.
 * @param dispatch Current pipeline and group counts. The plan owns the operands.
 * @return True if recorded. The join validates the operation and its operands.
 */
bool vrx_plan_dispatch(vrx_encoder_t encoder, vrx_work_id_t id, vrx_dispatch_t dispatch);

/** @brief Frame boundary. Add a presentation root, compile and submit joined work. Cancel on failure.
 * @param frame Current managed graph encoder after all writers join.
 * @param color Stored color version to present.
 * @return Submission outcome. Failure abandons the active recording.
 */
vrx_frame_outcome_t vrx_graph_present(vrx_encoder_t frame, vrx_version_id_t color);
/** @brief Frame boundary. Abandon this joined managed generation without submitting or rotating.
 * @param frame Current managed graph encoder after all writers join.
 * @return True if the current mapping and recording pins were released.
 */
bool vrx_graph_cancel(vrx_encoder_t frame);

/** @brief Hot path. Claim and name a frame array. Initialize all bytes before joining.
 * @param encoder Exclusive encoder of the recording generation.
 * @param id Unique nonzero version ID.
 * @param array Element count, kind, layout and alignment.
 * @return Writable storage for the array or NULL on failure.
 */
void *vrx_graph_alloc(vrx_encoder_t encoder, vrx_version_id_t id, const vrx_allocation_t *array);
/** @brief Hot path. Name a persistent buffer range for copy or compute.
 * @param encoder Exclusive encoder of the recording generation.
 * @param id Unique nonzero version ID.
 * @param slice Active byte extent in a persistent allocation.
 * @param origin VRX_IMPORTED_INITIALIZED or VRX_PRODUCED.
 * @return True if recorded. Cross-encoder references are checked at compilation.
 */
bool vrx_graph_buffer(vrx_encoder_t encoder, vrx_version_id_t id, vrx_buffer_slice_t slice, vrx_origin_t origin);
/** @brief Hot path. Pin a typed GPU table as a version for this graph or plan.
 * @param encoder Exclusive encoder.
 * @param id Unique version ID.
 * @param table Live allocation from vrx_renderer_table.
 * @param origin VRX_IMPORTED_INITIALIZED or VRX_PRODUCED.
 * @return True when the table declaration was recorded.
 */
bool vrx_graph_table(vrx_encoder_t encoder, vrx_version_id_t id, vrx_buffer_handle_t table, vrx_origin_t origin);

/** @brief A current snapshot with one modification stamp per table record. */
typedef struct {
	vrx_buffer_handle_t  table;    /**< Destination with no outstanding readers. */
	vrx_version_id_t     output;   /**< New version selected by readers. */
	vrx_version_id_t     prior;    /**< Unique name for a partial update's old contents. */
	vrx_version_id_t     staging;  /**< Unique name for the packed source. */
	vrx_work_id_t        first;    /**< First reserved work name, consecutive per merged range. */
	uint32_t             count;    /**< Snapshot length, equal to table capacity. */
	uint32_t             page;     /**< Records per page. One for exact or scatter. */
	uint64_t             revision; /**< Current source revision in [1, UINT64_MAX). */
	const uint64_t      *edited;   /**< Latest edit per record, zero for initial contents. */
	const void          *records;  /**< Full current contents in registered layout. */
	vrx_compute_handle_t scatter;  /**< Optional 64-lane packed scatter pipeline. */
} vrx_table_update_t;

/** @brief Record all edits since the destination's last successful update.
 * @param encoder Dynamic graph encoder zero.
 * @param update Snapshot and reserved graph names.
 * @return True on success. Cancel recording on failure.
 */
bool vrx_graph_update_table(vrx_encoder_t encoder, const vrx_table_update_t *update);
/** @brief Hot path. Name a resident vertex range.
 * @param encoder Exclusive encoder of the recording generation.
 * @param id Unique nonzero version ID.
 * @param range Active vertex count, pitch, offset and origin.
 * @return True if recorded. Cross-encoder references are checked at compilation.
 */
bool vrx_graph_vertices(vrx_encoder_t encoder, vrx_version_id_t id, const vrx_vertex_range_t *range);
/** @brief Hot path. Name a resident index slice.
 * @param encoder Exclusive encoder of the recording generation.
 * @param id Unique nonzero version ID.
 * @param slice Active byte extent in a persistent allocation.
 * @param format Unsigned index element width.
 * @param origin VRX_IMPORTED_INITIALIZED or VRX_PRODUCED.
 * @return True if recorded. Cross-encoder references are checked at compilation.
 */
bool vrx_graph_indices(vrx_encoder_t encoder, vrx_version_id_t id, vrx_buffer_slice_t slice, vrx_index_format_t format, vrx_origin_t origin);
/** @brief Hot path. Name both initialized resident inputs of an indexed mesh.
 * @param encoder Exclusive encoder of the recording generation.
 * @param names Unique vertex and index version IDs.
 * @param geometry Initialized indexed geometry, copied during the call.
 * @return True if recorded. Cross-encoder references are checked at compilation.
 */
bool vrx_graph_mesh(vrx_encoder_t encoder, vrx_mesh_t names, const vrx_geometry_t *geometry);
/** @brief Hot path. Name a borrowed initialized texture view.
 * @param encoder Exclusive encoder of the recording generation.
 * @param id Unique nonzero version ID.
 * @param view Initialized texture subresources.
 * @return True if recorded. Cross-encoder references are checked at compilation.
 */
bool vrx_graph_texture(vrx_encoder_t encoder, vrx_version_id_t id, vrx_texture_view_t view);
/** @brief Hot path. Create a result inheriting storage, layout and unwritten bytes from previous.
 * @param encoder Exclusive encoder of the recording generation.
 * @param id Unique nonzero version ID.
 * @param previous Version supplying the backing and untouched bytes.
 * @return True if recorded. Cross-encoder references are checked at compilation.
 */
bool vrx_graph_replace(vrx_encoder_t encoder, vrx_version_id_t id, vrx_version_id_t previous);
/** @brief Hot path. Define a group for zero or more draws.
 * @param encoder Exclusive encoder of the recording generation.
 * @param group Group ID, attachment action and order.
 * @return True if recorded. Cross-encoder references are checked at compilation.
 */
bool vrx_graph_render(vrx_encoder_t encoder, const vrx_graph_render_t *group);
/** @brief Hot path. Record one array draw.
 * @param encoder Exclusive encoder of the recording generation.
 * @param draw Group ID, named inputs, bindings and optional inline color action.
 * @return True if recorded. Cross-encoder references are checked at compilation.
 */
bool vrx_graph_draw_array(vrx_encoder_t encoder, const vrx_graph_array_t *draw);
/** @brief Hot path. Record one indexed draw.
 * @param encoder Exclusive encoder of the recording generation.
 * @param draw Group ID, named inputs, bindings and optional inline color action.
 * @return True if recorded. Cross-encoder references are checked at compilation.
 */
bool vrx_graph_draw_indexed(vrx_encoder_t encoder, const vrx_graph_indexed_t *draw);
/** @brief Hot path. Record one device copy.
 * @param encoder Exclusive encoder of the recording generation.
 * @param copy Transfer endpoints, ranges and work ID.
 * @return True if recorded. Cross-encoder references are checked at compilation.
 */
bool vrx_graph_copy(vrx_encoder_t encoder, const vrx_graph_copy_t *copy);
/** @brief Hot path. Record one dispatch with ordered storage selections.
 * @param encoder Exclusive encoder of the recording generation.
 * @param dispatch Pipeline, group counts and ordered storage bindings.
 * @return True if recorded. Cross-encoder references are checked at compilation.
 */
bool vrx_graph_dispatch(vrx_encoder_t encoder, const vrx_graph_dispatch_t *dispatch);
/** @brief Hot path. Copy ordered phase membership for a pass. Other groups have independent phases.
 * @param encoder Exclusive encoder of the recording generation.
 * @param pass Pass ID with nonempty phases and group memberships.
 * @return True if recorded. Cross-encoder references are checked at compilation.
 */
bool vrx_graph_pass(vrx_encoder_t encoder, vrx_logical_pass_t pass);
/** @brief Hot path. Order two operations without making either live.
 * @param encoder Exclusive encoder of the recording generation.
 * @param before Predecessor work ID.
 * @param after Successor work ID.
 * @return True if recorded. Cross-encoder references are checked at compilation.
 */
bool vrx_graph_edge(vrx_encoder_t encoder, vrx_work_id_t before, vrx_work_id_t after);
/** @brief Hot path. Select one externally visible version.
 * @param encoder Exclusive encoder of the recording generation.
 * @param kind Presentation, export or readback.
 * @param version Selected version ID.
 * @return True if recorded. Cross-encoder references are checked at compilation.
 */
bool vrx_graph_root(vrx_encoder_t encoder, vrx_root_kind_t kind, vrx_version_id_t version);
