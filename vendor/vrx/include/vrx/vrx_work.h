#ifndef VRX_WORK_H
#define VRX_WORK_H

/** @file
 *  @brief Portable C11 interface for planning operations at a fixed storage binding.
 */

#include <stdbool.h>
#include <stddef.h>

/** Nonzero name local to the operation, version or output namespace. */
typedef size_t work_id;

/** A logical array of cells, either imported or produced by an operation. */
typedef struct {
	work_id     id;       /**< Version name. */
	size_t      extent;   /**< Number of cells. */
	work_id     parent;   /**< Source of untouched cells, or zero for no inheritance. */
	bool        imported; /**< True for a value supplied at entry. */
	const void *entry;    /**< Opaque domain data for an import. */
} work_version;

/** A set of cells in a single version. */
typedef struct {
	const size_t *cells; /**< Distinct zero-based indices in increasing order. */
	size_t        count; /**< Number of indices. */
} work_region;

/** One read slot. Declare additional slots to repeat a read. */
typedef struct {
	work_id     version; /**< Version to read. */
	work_region region;  /**< Required cells. */
} work_read;

/** Cells an operation may overwrite and the subset it guarantees to define. */
typedef struct {
	work_id version; /**< Produced version. */
	/** Cells the operation may overwrite. */
	work_region possible, guaranteed; /**< Subset guaranteed to hold results. */
} work_write;

/** One ordered record of an operation. */
typedef struct {
	size_t           ordinal;     /**< Zero-based position in the operation. */
	const void      *payload;     /**< Immutable domain parameters for this record. */
	const work_read *reads;       /**< Ordered input slots. */
	size_t           read_count;  /**< Number of slots. */
	bool             split_after; /**< Allow a batch cut here if another record follows and the executor carries the snapshot. */
} work_record;

/** One snapshot of the inputs, simultaneous writes and an ordered sequence of events. */
typedef struct {
	work_id            id;           /**< Operation name. */
	const void        *function;     /**< Domain descriptor including immutable parameters. */
	const work_record *records;      /**< Nonempty record sequence. */
	size_t             record_count; /**< Number of records. */
	const work_write  *writes;       /**< Result declarations. */
	size_t             write_count;  /**< Number of results. */
	const void        *events;       /**< Ordered observable effects described by the domain. */
	size_t             event_count;  /**< Number of events. */
	/** Require a batch boundary before this operation. */
	bool break_before, break_after; /**< Require one after it. */
} work_operation;

/** Named observation at program exit. */
typedef struct {
	work_id   id;   /**< Output name. */
	work_read read; /**< Cells observed. */
} work_output;

/** Directed precedence constraint on two operations. */
typedef struct {
	/** Predecessor name. */
	work_id before, after; /**< Successor name. */
} work_pair;

/** Complete declarations, including work that may be omitted from the plan. */
typedef struct {
	const work_version   *versions;        /**< Imports and produced versions. */
	size_t                version_count;   /**< Number of versions. */
	const work_operation *operations;      /**< Operation declarations. */
	size_t                operation_count; /**< Number of operations. */
	const work_output    *outputs;         /**< Exit observations. */
	size_t                output_count;    /**< Number of outputs. */
	const work_pair      *order;           /**< Explicit precedence constraints. */
	size_t                order_count;     /**< Number of constraints. */
	bool (*valid)(const work_operation *); /**< Validate domain semantics even for omitted operations. */
} work_program;

/** Physical identity of a defining cell. */
typedef struct {
	work_id allocation; /**< Allocation name, or zero for an unassigned cell. */
	size_t  offset;     /**< Position in the allocation. */
} work_location;

/** Fixed storage assignment supplied by the caller. */
typedef struct {
	work_location (*locate)(const void *context, work_id version, size_t cell); /**< Map a defining cell to its location. */
	const void *context;                                                        /**< Borrowed input to locate. */
} work_binding;

/** Executor capabilities for one operation. */
typedef struct {
	bool   supported;   /**< Whether this operation is executable. */
	size_t batch_class; /**< Only equal classes can share a batch. */
} work_support;

/** Executor constraints on the binding, operations and batches. */
typedef struct {
	size_t capacity; /**< Maximum records per batch. */
	/** Allow internal cuts that preserve the input snapshot. */
	bool carry_snapshot, binding_supported;                                /**< Whether the binding is supported. */
	work_support (*classify)(const void *context, const work_operation *); /**< Classify a live operation. */
	const void *context;                                                   /**< Borrowed input to classify. */
} work_profile;

/** Dependency reason bits. */
enum {
	WORK_DATA  = 1, /**< The successor reads a result of the predecessor. */
	WORK_ORDER = 2  /**< Explicit order, possibly through omitted work. */
};

/** One semantic edge between live operations. */
typedef struct {
	work_pair pair;    /**< Ordered operation names. */
	unsigned  reasons; /**< Bitwise union of WORK_DATA and WORK_ORDER as applicable. */
} work_dependency;

/** A cell definition, including a possible clobber, with its inclusive storage lifetime. */
typedef struct {
	const work_version *version;  /**< Defining version after resolving inheritance. */
	size_t              cell;     /**< Index in the defining version. */
	work_id             writer;   /**< Operation name, or zero for an import. */
	work_location       location; /**< Assigned storage. */
	/** First use. Entry is 0 and operation i writes at 2i. */
	size_t first, last; /**< Last use. Operation i reads at 2i-1 and exit is 2n+1. */
} work_source;

/** One live operation. Snapshot all reads before applying any write. */
typedef struct {
	const work_operation *operation; /**< Original declaration. */
	/** Source indices in record, slot and cell order. */
	size_t *reads, *writes; /**< Destination indices in write and possible-cell order. */
	/** Number of read indices. */
	size_t read_count, write_count; /**< Number of write indices. */
} work_step;

/** Resolved exit observation. */
typedef struct {
	const work_output *output; /**< Original output declaration. */
	size_t            *reads;  /**< Source indices in increasing cell order. */
} work_exit;

/** Consecutive slice of the concatenated live records. */
typedef struct {
	/** Zero-based start. */
	size_t first, count; /**< Number of records. */
	size_t batch_class;  /**< Common executor class. */
} work_batch;

/** Immutable compilation result owning its arrays and borrowing program declarations. */
typedef struct {
	work_step       *steps;            /**< Execution order. */
	size_t           step_count;       /**< Number of live operations. */
	work_exit       *outputs;          /**< Exit observations ordered by name. */
	size_t           output_count;     /**< Number of outputs. */
	work_source     *sources;          /**< Cell definitions referenced by step and exit indices. */
	size_t           source_count;     /**< Number of definitions. */
	work_dependency *dependencies;     /**< Semantic edges only, sorted by pair. */
	size_t           dependency_count; /**< Number of edges. */
	work_batch      *batches;          /**< Record partition in execution order. */
	size_t           batch_count;      /**< Number of batches. */
} work_plan;

/** Outcome for this program, binding and executor. */
typedef enum {
	WORK_OK,          /**< A feasible plan, possibly empty. */
	WORK_INVALID,     /**< Invalid declaration or callback contract. */
	WORK_CYCLE,       /**< Cyclic data or explicit order constraints. */
	WORK_UNSAFE,      /**< Missing storage, collision or no safe execution order. */
	WORK_UNSUPPORTED, /**< Executor cannot realize the work or binding. */
	WORK_EXHAUSTED    /**< Storage or count limit reached before a decision. */
} work_status;

/** Compilation outcome and details of a rejection when available. */
typedef struct {
	work_status status;  /**< Outcome code. */
	const char *message; /**< Static diagnostic text. */
	/** Cycle predecessor or first offending name when known. */
	work_id  first, second; /**< Cycle successor or second name. */
	unsigned reasons;       /**< Dependency reason bits for a cycle edge. */
} work_diagnostic;

/** Plan work without executing operations or emitting events.
 *  @param program Keep declarations and opaque data immutable until work_plan_fini.
 *  @param binding Fixed mapping of defining cells to storage.
 *  @param profile Executor capabilities for the supplied binding.
 *  @param[out] plan Fresh output storage. Failure leaves an empty plan.
 *  @return Status and any rejection details.
 */
work_diagnostic work_compile(const work_program *program, work_binding binding,
work_profile profile, work_plan *plan);

/** Release owned arrays and clear the caller-owned plan.
 *  @param plan Result of work_compile or an empty plan.
 */
void work_plan_fini(work_plan *plan);

#endif
