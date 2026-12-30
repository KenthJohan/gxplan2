#pragma once
/** @file
 * @brief Portable T0 declarations, independent of scheduling and command encoding.
 */
#include "vrx/vrx_compute.h"
#include "vrx/vrx_encoder.h"
#include "vrx/vrx_t2.h"
#include "vrx/vrx_texture.h"

/** @brief Application-assigned nonzero logical pass name. */
typedef uint32_t vrx_pass_id_t;
/** @brief Nonzero phase name unique across passes. */
typedef uint32_t vrx_phase_id_t;
/** @brief Nonzero result name, independent of handles and frame slots. */
typedef uint64_t vrx_version_id_t;

/** @brief Kind of a resource range. */
typedef enum {
	VRX_WHOLE_VERSION, /**< Access shorthand only. */
	VRX_BUFFER_RANGE,  /**< Bytes. */
	VRX_TEXTURE_RANGE  /**< Image subresources. */
} vrx_range_kind_t;

/** @brief Half-open range in allocation coordinates. Accesses may leave the backing handle zero. */
typedef struct {
	vrx_range_kind_t kind; /**< Active member. */
	union {
		vrx_buffer_slice_t buffer;  /**< Useful bytes. */
		vrx_texture_view_t texture; /**< Image subresources. */
	};
} vrx_region_t;

/** @brief Origin of one logical result. */
typedef enum {
	VRX_PRODUCED,             /**< Written by logical work. Backing can be assigned later. */
	VRX_IMPORTED_INITIALIZED, /**< Caller promises the entire backed extent is initialized. */
	VRX_HOST_WRITE,           /**< Joined producer reservation. */
	VRX_GENERATED_WRITE       /**< Compiler-generated instance records. */
} vrx_origin_t;

/** @brief Physical facts about one write in the original reservation log. */
typedef struct {
	const vrx_gring_allocator_t *ring;              /**< Borrowed while the write remains current. */
	uint64_t                     generation;        /**< Frame generation. */
	uint64_t                     revision;          /**< Frozen plan revision or zero for joined producers. */
	uint32_t                     slot;              /**< Fenced destination partition. */
	uint32_t                     request;           /**< Reservation index before grouping. */
	uint32_t                     source;            /**< Offset in the logical source. */
	uint32_t                     initialized_bytes; /**< Includes only the useful range and initialized tail. */
} vrx_frame_write_t;

/** @brief One logical version. A handle alone never selects a version. */
typedef struct {
	vrx_version_id_t  id;       /**< Stable result name. */
	vrx_origin_t      origin;   /**< Specifies initialization. */
	uint32_t          slot;     /**< Nonzero abstract storage identity for handle-free analysis or planning. */
	vrx_region_t      extent;   /**< Bounds and optional backing. */
	vrx_frame_write_t write;    /**< Only for host and generated writes. */
	vrx_version_id_t  previous; /**< Partial buffer update. Inherit bytes outside explicit writes from this version. */
} vrx_version_t;

/** @brief Where an access occurs. */
typedef enum {
	VRX_STAGE_INPUT,      /**< Vertex and index fetch. */
	VRX_STAGE_VERTEX,     /**< Vertex shader. */
	VRX_STAGE_FRAGMENT,   /**< Fragment shader. */
	VRX_STAGE_ATTACHMENT, /**< Attachment operations. */
	VRX_STAGE_COMPUTE,    /**< Compute shader. */
	VRX_STAGE_INDIRECT,   /**< Argument or count fetch. */
	VRX_STAGE_TRANSFER    /**< Device copy. */
} vrx_stage_t;

/** @brief Role of a resource at one stage. */
typedef enum {
	VRX_ACCESS_VERTEX,     /**< Vertex data. */
	VRX_ACCESS_INDEX,      /**< Index data. */
	VRX_ACCESS_UNIFORM,    /**< Uniform buffer. */
	VRX_ACCESS_STORAGE,    /**< Shader buffer or image. */
	VRX_ACCESS_INDIRECT,   /**< Indirect arguments or count. */
	VRX_ACCESS_SAMPLED,    /**< Sampled image. */
	VRX_ACCESS_ATTACHMENT, /**< Attachment load or write. */
	VRX_ACCESS_TRANSFER    /**< Copy source or destination. */
} vrx_access_role_t;

/** @brief Read or write intent and validity guarantee. */
typedef enum {
	VRX_READ,        /**< May read anywhere within the range. */
	VRX_MAY_WRITE,   /**< Can change the range without guaranteeing initialization. */
	VRX_WRITE,       /**< Guarantees the entire range. */
	VRX_READ_PREFIX, /**< Reads only records below the selected count. */
	VRX_WRITE_PREFIX /**< Derived from a bounded output. */
} vrx_intent_t;

/** @brief One potential access. Use separate versions for reads and writes. */
typedef struct {
	vrx_version_id_t  version; /**< Selected result. */
	vrx_stage_t       stage;   /**< Pipeline stage. */
	vrx_access_role_t role;    /**< Binding or operation. */
	vrx_intent_t      intent;  /**< Required access and validity. */
	vrx_region_t      range;   /**< Zero selects the whole extent. */
	vrx_version_id_t  count;   /**< Guard for prefix reads and writes only. */
} vrx_access_t;

/** @brief Execution of one ordered indexed output. */
typedef enum {
	VRX_INDIRECT_SINGLE,     /**< Original one-command guard, zero base. */
	VRX_INDIRECT_INDIVIDUAL, /**< One call per packed command. */
	VRX_INDIRECT_FIXED,      /**< One fixed-width call. */
	VRX_INDIRECT_COUNTED     /**< One call using the generated count. */
} vrx_indirect_mode_t;

/** @brief Automatically declares a bounded compute output, its guard and overflow. */
typedef struct {
	vrx_version_id_t    records;          /**< Capacity times stride bytes. */
	vrx_version_id_t    count;            /**< Scalar, indexed command or count pair followed by commands. */
	vrx_version_id_t    overflow;         /**< Observable flag, or command and instance flags for runs. */
	uint32_t            capacity;         /**< Maximum valid records. */
	uint32_t            stride;           /**< Positive bytes per record. */
	uint32_t            index_count;      /**< Bound index count for indexed outputs. Word one guards records. */
	vrx_version_id_t    instances;        /**< Whole candidate payload version for indexed output. */
	uint32_t            command_capacity; /**< Packed command slots for runs only. */
	vrx_indirect_mode_t mode;             /**< How to consume the indexed output. */
} vrx_prefix_t;

/** @brief Standalone render analysis inputs. Execution derives these reads from recorded draws. */
typedef struct {
	vrx_geometry_t          geometry;         /**< Geometry with the actual slices. */
	vrx_version_id_t        vertices;         /**< Vertex version. */
	vrx_version_id_t        indices;          /**< Index version or zero for arrays. */
	vrx_material_views_t    material;         /**< Portable views of borrowed sampler slots. */
	const vrx_version_id_t *samples;          /**< One selected version per slot. */
	vrx_buffer_slice_t      instances;        /**< Indexed instance slice, zero for arrays. */
	uint32_t                instance_stride;  /**< Bytes per selected record, zero for arrays. */
	vrx_version_id_t        instance_version; /**< Selected instance input or zero for arrays. */
	uint32_t                flags;            /**< Ordering flags from vrx_order_flags_t. */
	uint32_t                instance_count;   /**< Number of selected instances. */
} vrx_logical_draw_t;

/** @brief Attachment operation for one render group. */
typedef struct {
	vrx_texture_view_t view;     /**< Affected subresources. */
	vrx_load_op_t      load;     /**< Initialization. */
	vrx_store_op_t     store;    /**< Preservation. */
	vrx_version_id_t   input;    /**< Required exactly for VRX_LOAD. */
	vrx_version_id_t   output;   /**< Destination version, even for discarded writes. */
	float              clear[4]; /**< Clear value. */
} vrx_attachment_t;

/** @brief Draws sharing one dependency boundary. Allows clear-only work. */
typedef struct {
	const vrx_attachment_t   *attachments;      /**< Attachment operations. */
	uint32_t                  attachment_count; /**< Number of attachments. */
	const vrx_logical_draw_t *draws;            /**< Common draw bindings. */
	uint32_t                  draw_count;       /**< Number of binding descriptions. */
} vrx_render_group_t;

/** @brief Logical work category. */
typedef enum {
	VRX_WORK_RENDER, /**< Phase group. */
	VRX_WORK_COPY,   /**< One transfer read and one equal-length complete buffer write. */
	VRX_WORK_COMPUTE /**< Shader operation. */
} vrx_work_kind_t;

/** @brief Capability requirements, independent of lowering. */
typedef enum {
	VRX_REQUIRE_COMPUTE        = 1u, /**< Compute dispatch. */
	VRX_REQUIRE_INDIRECT       = 2u, /**< Indirect commands. */
	VRX_REQUIRE_INDIRECT_COUNT = 4u, /**< Count supplied by device storage. */
	VRX_REQUIRE_STORAGE_IMAGE  = 8u  /**< Shader image storage. */
} vrx_requirement_t;

/** @brief One operation with zero, one or many physical commands. */
typedef struct {
	vrx_work_id_t             id;                /**< Unique work identity. */
	const char               *name;              /**< Optional diagnostic label. */
	vrx_work_kind_t           kind;              /**< Logical operation. */
	const vrx_access_t       *accesses;          /**< All accesses beyond derived bindings. */
	uint32_t                  access_count;      /**< Number of explicit accesses. */
	const vrx_render_group_t *render;            /**< Required exactly for render work. */
	const vrx_prefix_t       *prefix;            /**< Optional bounded compute output. */
	uint32_t                  requirements;      /**< Combination of vrx_requirement_t. */
	uint64_t                  scratch_bytes;     /**< Temporary storage needed during this operation. */
	uint32_t                  scratch_alignment; /**< Power of two for nonempty scratch. */
	bool                      unordered;         /**< Permission to reorder internal records. Phase policy still applies. */
	bool                      observable;        /**< External effect makes this work a root. */
	const vrx_dispatch_t     *dispatch;          /**< Compute execution. Reads then writes in binding order, followed by any in-place reads. */
} vrx_work_t;

/** @brief Phase policy and ordered work boundaries. */
typedef struct {
	vrx_phase_id_t       id;          /**< Stable phase identity. */
	vrx_phase_order_t    order;       /**< Ordering inside each group. */
	const vrx_work_id_t *groups;      /**< Render work IDs in required order. */
	uint32_t             group_count; /**< Number of groups. */
} vrx_logical_phase_t;

/** @brief Render pass independent of declaration and execution positions. */
typedef struct {
	vrx_pass_id_t              id;          /**< Stable pass identity. */
	const vrx_logical_phase_t *phases;      /**< Required phase order. */
	uint32_t                   phase_count; /**< Number of phases. */
} vrx_logical_pass_t;

/** @brief Required sequencing. Does not by itself make work observable. */
typedef struct {
	vrx_work_id_t before; /**< Predecessor. */
	vrx_work_id_t after;  /**< Successor. */
} vrx_edge_t;

/** @brief Observable use of a version. */
typedef enum {
	VRX_ROOT_PRESENT, /**< Presentation. */
	VRX_ROOT_EXPORT,  /**< External consumer. */
	VRX_ROOT_READBACK /**< Host readback. */
} vrx_root_kind_t;

/** @brief External read of a complete version at exit. Observable operations are also roots. */
typedef struct {
	vrx_root_kind_t  kind;    /**< External use. */
	vrx_version_id_t version; /**< Selected output. */
} vrx_root_t;

/** @brief Immutable T0 inputs. All arrays are borrowed. */
typedef struct {
	const vrx_version_t      *versions;      /**< Results and initialized inputs. */
	uint32_t                  version_count; /**< Number of versions. */
	const vrx_logical_pass_t *passes;        /**< Unordered render passes. */
	uint32_t                  pass_count;    /**< Number of passes. */
	const vrx_work_t         *work;          /**< Unordered logical operations. */
	uint32_t                  work_count;    /**< Number of operations. */
	const vrx_edge_t         *edges;         /**< Explicit order constraints. */
	uint32_t                  edge_count;    /**< Number of constraints. */
	const vrx_root_t         *roots;         /**< Selected observable results. */
	uint32_t                  root_count;    /**< Number of roots. */
} vrx_logical_desc_t;

/** @brief Expanded accesses for one operation. */
typedef struct {
	const vrx_work_t   *work;         /**< Borrowed declaration. */
	vrx_pass_id_t       pass;         /**< Enclosing pass or zero. */
	vrx_phase_id_t      phase;        /**< Enclosing phase or zero. */
	vrx_phase_order_t   order;        /**< Enclosing phase policy for render groups. */
	uint32_t            requirements; /**< Explicit and implied capability requirements. */
	bool                observable;   /**< External effect or isolated side-effect draw. */
	const vrx_access_t *accesses;     /**< Explicit and derived accesses with concrete ranges. */
	size_t              access_count; /**< Number of accesses. */
} vrx_work_group_t;

/** @brief Validated declaration set. No GPU work or scheduling takes place. */
typedef struct {
	const vrx_logical_desc_t *desc;   /**< Borrowed through vrx_logical_free. */
	const vrx_work_group_t   *groups; /**< One per work item, in declaration order. */
} vrx_logical_t;

/** @brief Frame boundary. Expand declarations without resolving producer order.
 * @param desc Immutable inputs, retained through destruction.
 * @return Owned description or NULL on invalid declarations or allocation failure.
 */
vrx_logical_t *vrx_logical_build(const vrx_logical_desc_t *desc);

/** @brief Release the description and its expanded accesses.
 * @param logical Result of vrx_logical_build or NULL.
 */
void vrx_logical_free(vrx_logical_t *logical);

/** @brief Inspect a failed declaration or graph build on this thread.
 * @return Diagnostic text valid until the next build on this thread.
 */
const char *vrx_logical_error(void);

/** @brief Test whether two concrete ranges share backing bytes or subresources.
 * @param a First resolved range.
 * @param b Second resolved range.
 * @return True only for overlapping ranges of the same nonzero backing.
 */
bool vrx_regions_overlap(vrx_region_t a, vrx_region_t b);

/** @brief Frame boundary. Describe one frozen write while its mapping is current.
 * @param list Successful compilation.
 * @param request Original reservation index.
 * @param id Application-assigned result name.
 * @param out Write version on success.
 * @return False for an expired list, invalid ID or nonexistent request.
 */
bool vrx_upload_version(const vrx_t2cmd_list_t *list, uint32_t request, vrx_version_id_t id, vrx_version_t *out);
