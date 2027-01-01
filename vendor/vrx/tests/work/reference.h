#ifndef WORK_TESTS_REFERENCE_H
#define WORK_TESTS_REFERENCE_H

#include <stdbool.h>

enum {
	REF_OPS      = 5,
	REF_VERSIONS = 6,
	REF_CELLS    = 4,
	REF_OUTPUTS  = 4,
	REF_RECORDS  = 4,
	REF_READS    = 3,
	REF_WRITES   = 3,
	REF_EVENTS   = 2,
	REF_TOTAL    = 8,
	REF_ORDERS   = 120,
	REF_MASKS    = 1 << (REF_TOTAL - 1)
};

typedef struct {
	int      name, extent, parent;
	bool     imported;
	unsigned entry[REF_CELLS];
} RefVersion;

typedef struct {
	int      version;
	unsigned region;
} RefSelection;

typedef struct {
	int          ordinal, label, local;
	unsigned     constant;
	int          nreads;
	RefSelection read[REF_READS];
} RefRecord;

typedef struct {
	int      version;
	unsigned possible, guaranteed;
} RefWrite;

typedef enum {
	REF_LITERAL,
	REF_ADD,
	REF_MAXIMUM
} RefFunction;

typedef struct {
	int         name;
	RefFunction function;
	unsigned    parameter[REF_CELLS];
	int         nrecords, nwrites;
	RefRecord   record[REF_RECORDS];
	RefWrite    write[REF_WRITES];
} RefStep;

typedef struct {
	int  kind;
	bool payload;
} RefEffect;

typedef struct {
	RefStep   step;
	int       nevents;
	RefEffect event[REF_EVENTS];
	int       batch_class;
	bool      before, after;
	unsigned  splits;
} RefOperation;

typedef struct {
	int          name;
	RefSelection select;
} RefOutput;

typedef struct {
	int first, second;
} RefPair;

typedef struct {
	int          nversions, nops, noutputs, npairs;
	RefVersion   version[REF_VERSIONS];
	RefOperation op[REF_OPS];
	RefOutput    output[REF_OUTPUTS];
	RefPair      pair[REF_OPS * REF_OPS];
} RefProgram;

typedef struct {
	unsigned allocation, offset;
} RefLocation;

typedef struct {
	RefLocation cell[REF_VERSIONS + 1][REF_CELLS]; /* Indexed by name, then cell. */
} RefBinding;

typedef struct {
	unsigned capacity;
	bool     carry, binding_supported;
	bool     unsupported[REF_OPS + 1];
} RefProfile;

/* The requested index is implicit in the array slot. The observed index
 * is part of the actual source, even when two values compare equal. */
typedef struct {
	int      version, index, writer;
	unsigned value;
} RefCell;

typedef struct {
	RefStep  step;
	RefCell  read[REF_RECORDS][REF_READS][REF_CELLS];
	unsigned result[REF_WRITES][REF_CELLS]; /* Paired with this step's own write list. */
} RefExecution;

typedef struct {
	int       op, ordinal;
	RefEffect effect;
	unsigned  value;
} RefEvent;

typedef struct {
	RefOutput request;
	RefCell   cell[REF_CELLS];
} RefExit;

typedef struct {
	int          nsteps, nevents, noutputs;
	RefExecution run[REF_OPS];
	RefEvent     event[REF_OPS * REF_EVENTS];
	RefExit      output[REF_OUTPUTS];
} RefTrace;

typedef enum {
	REF_BAD_CUT = 0, /* Default for masks outside the permitted gaps. */
	REF_LIMIT,
	REF_INVALID,
	REF_WRONG_TRACE,
	REF_UNSAFE,
	REF_UNSUPPORTED,
	REF_OK,
	REF_NONMINIMAL
} RefVerdict;

typedef struct {
	int begin, end;
} RefLifetime;

enum {
	REF_NO_BINDING    = 1,
	REF_NO_OPERATION  = 2,
	REF_NO_SNAPSHOT   = 4,
	REF_MIXED_CLASSES = 8,
	REF_OVER_CAPACITY = 16
};

typedef struct {
	RefTrace    trace;
	RefLifetime life[REF_VERSIONS + 1][REF_CELLS];
	bool        safe;
	int         minimum, partitions;
	RefVerdict  cuts[REF_MASKS];    /* REF_OK for every feasible mask before ranking. */
	unsigned    blocked[REF_MASKS]; /* Capability failures on unsupported partitions. */
} RefOrder;

typedef struct {
	RefVerdict  verdict;
	const char *error;
	int         logical, safe, partitions, minimum;
	RefOrder    order[REF_ORDERS];
} RefAnswers;

void       ref_enumerate(const RefProgram *program, const RefBinding *binding, const RefProfile *profile, RefAnswers *answers);
RefVerdict ref_check(const RefAnswers *answers, const RefTrace *actual, unsigned cuts);

#endif
