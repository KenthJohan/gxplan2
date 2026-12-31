#pragma once
#include "recording.h"

typedef enum { COPY_READ,
	COPY_WRITE,
	COMPUTE_READ,
	COMPUTE_WRITE,
	VERTEX_READ,
	INDIRECT_READ } Access;
typedef struct {
	unsigned at;
	Range    range;
	Access   access;
} Use;
typedef struct {
	Use      uses[2 * MAX_CALLS];
	unsigned count;
} History;

static inline void use(History *h, unsigned at, Range range, Access access)
{
	CHECK(h->count < 2 * MAX_CALLS);
	h->uses[h->count++] = (Use){at, range, access};
}

Result dependencies(const Recording *, const History *);
bool   transition(const Barrier *, bool readback);
