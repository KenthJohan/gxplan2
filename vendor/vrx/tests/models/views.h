#pragma once
#include <vrx.h>

enum { VIEWS  = 2,
	SLOTS     = 70,
	DRAWS     = 2,
	INSTANCES = 3,
	ELEMENTS  = 8,
	ARRAYS    = 2 };

/* Fixed per-view bindings. The same bytes can occur at several offsets
 * or in another version. Array index, owner and slot are distinct. */
typedef struct {
	unsigned owner, base;
	uint64_t version, generation;
	unsigned value[ELEMENTS];
} Binding;

typedef struct {
	unsigned interval, sequence, visible, depth[VIEWS];
	unsigned array, first, count;
} Draw;

typedef struct {
	vrx_element_handle_t handle;
	uint64_t             entity;
	vrx_element_desc_t   desc;
	unsigned             count;
	Draw                 draw[DRAWS];
} Slot;

typedef struct {
	Slot    slot[SLOTS];
	Binding array[VIEWS][ARRAYS];
} Inputs;

enum { OPAQUE,
	AFTER_CUT,
	EFFECT_INTERVAL,
	PAINTER,
	ALPHA,
	FRONT,
	FREE_ORDER,
	INTERVALS };
extern const vrx_phase_order_t policy[INTERVALS];

/* Lossless materialized rows, in execution order. starts marks the
 * first member of each maximal run. Never rehydrate from a slot on read. */
typedef struct {
	unsigned local, offset, value;
} Record;

typedef struct {
	vrx_element_handle_t handle;
	uint64_t             entity;
	vrx_element_desc_t   state;
	unsigned             interval, sequence, depth;
	unsigned             owner, first, count;
	uint64_t             version, generation;
	Record               record[INSTANCES];
	bool                 starts;
} Member;

typedef struct {
	unsigned count;
	Member   rows[SLOTS * DRAWS];
} View;

bool matches_rebuild(const Inputs *inputs, unsigned camera, const View *actual);
