#ifndef WORK_H
#define WORK_H

#include <stdbool.h>
#include <stddef.h>

/* Nonzero names, local to the operation, version or output namespace. */
typedef size_t work_id;

typedef struct {
	work_id     id;
	size_t      extent;
	work_id     parent;
	bool        imported;
	const void *entry;
} work_version;

/* A set in increasing order. Repeat a read by declaring another slot. */
typedef struct {
	const size_t *cells;
	size_t        count;
} work_region;

typedef struct {
	work_id     version;
	work_region region;
} work_read;

typedef struct {
	work_id     version;
	work_region possible, guaranteed;
} work_write;

typedef struct {
	size_t           ordinal;
	const void      *payload;
	const work_read *reads;
	size_t           read_count;
	bool             split_after;
} work_record;

typedef struct {
	work_id            id;
	const void        *function; /* Domain descriptor including immutable parameters. */
	const work_record *records;
	size_t             record_count;
	const work_write  *writes;
	size_t             write_count;
	const void        *events;
	size_t             event_count;
	bool               break_before, break_after;
} work_operation;

typedef struct {
	work_id   id;
	work_read read;
} work_output;

typedef struct {
	work_id before, after;
} work_pair;

typedef struct {
	const work_version   *versions;
	size_t                version_count;
	const work_operation *operations;
	size_t                operation_count;
	const work_output    *outputs;
	size_t                output_count;
	const work_pair      *order;
	size_t                order_count;
	/* Domain legality, including dead functions, arguments and result shapes. */
	bool (*valid)(const work_operation *);
} work_program;

typedef struct {
	work_id allocation; /* Zero means unassigned. */
	size_t  offset;
} work_location;

typedef struct {
	work_location (*locate)(const void *context, work_id version, size_t cell);
	const void *context;
} work_binding;

typedef struct {
	bool   supported;
	size_t batch_class;
} work_support;

typedef struct {
	size_t capacity;
	bool   carry_snapshot, binding_supported;
	work_support (*classify)(const void *context, const work_operation *);
	const void *context;
} work_profile;

enum {
	WORK_DATA  = 1,
	WORK_ORDER = 2
};

typedef struct {
	work_pair pair;
	unsigned  reasons;
} work_dependency;

typedef struct {
	const work_version *version;
	size_t              cell;
	work_id             writer; /* Zero for entry. Includes possible clobbers. */
	work_location       location;
	size_t              first, last; /* Inclusive. Entry 0, read 2i-1, write 2i, exit 2n+1. */
} work_source;

/* Operands index plan.sources in record/slot/cell and write/possible-cell order. */
typedef struct {
	const work_operation *operation;
	size_t               *reads, *writes;
	size_t                read_count, write_count;
} work_step;

typedef struct {
	const work_output *output;
	size_t            *reads;
} work_exit;

typedef struct {
	size_t first, count; /* Slice of the concatenated live record sequence. */
	size_t batch_class;
} work_batch;

typedef struct {
	work_step       *steps;
	size_t           step_count;
	work_exit       *outputs;
	size_t           output_count;
	work_source     *sources;
	size_t           source_count;
	work_dependency *dependencies; /* Semantic edges only, sorted by pair. */
	size_t           dependency_count;
	work_batch      *batches;
	size_t           batch_count;
} work_plan;

typedef enum {
	WORK_OK,
	WORK_INVALID,
	WORK_CYCLE,
	WORK_UNSAFE,
	WORK_UNSUPPORTED,
	WORK_EXHAUSTED
} work_status;

typedef struct {
	work_status status;
	const char *message;
	/* A real edge of a dependency cycle, or the offending names when known. */
	work_id  first, second;
	unsigned reasons;
} work_diagnostic;

/* Pass fresh output storage. On success keep program declarations and opaque
 * data immutable until work_free. Failure leaves an empty plan. */
work_diagnostic work_compile(const work_program *program, work_binding binding,
work_profile profile, work_plan *plan);
void            work_free(work_plan *plan);

#endif
