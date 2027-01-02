#pragma once
#include "../equivalence/observations.h"
#include "../../src/rendering/backend/vulkan/internal.h"

/* Stable names for allocations, independent of registry and descriptor IDs.
 * All byte offsets are relative to the named buffer in frame slot zero. */
typedef enum {
	NONE,
	STAGING,
	UNIFORMS,
	FRAME,
	VERTEX,
	INDEX,
	RESIDENT_INDEX,
	SEED_BUFFER,
	SHARED,
	LEFT_BUFFER,
	RIGHT_BUFFER,
	UNUSED_BUFFER,
	ARGUMENTS,
	OVERFLOW,
	RECORDS
} Buffer;

enum {
	WIDTH        = 80,
	HEIGHT       = 48,
	ALIGNMENT    = 256,
	MAX_CALLS    = 96,
	MAX_SETS     = 8,
	SLOTS        = 3,
	CANDIDATES   = 4,
	COUNT_AT     = 32,
	ARG_AT       = COUNT_AT + 8,
	ARG_STRIDE   = 20,
	RECORD_AT    = 48,
	FLAG_AT      = 12,
	VERTEX_AT    = 20,
	INDEX_AT     = 4,
	ARG_BYTES    = 8 + SLOTS * ARG_STRIDE,
	RECORD_BYTES = 16 * CANDIDATES
};

typedef struct {
	Buffer       buffer;
	VkDeviceSize offset, size;
} Range;

typedef struct {
	VkPipelineStageFlags from, to;
	VkAccessFlags        writes, accesses;
	VkImageLayout        old, next;
} Barrier;

typedef struct {
	Buffer       arguments, count_buffer;
	VkDeviceSize offset, count_offset;
	uint32_t     capacity, stride;
} Indirect;

typedef enum {
	BARRIER,
	TRANSITION,
	BEGIN,
	END,
	VIEWPORT,
	SCISSOR,
	COPY,
	PIPELINE,
	VERTICES_BIND,
	INDICES_BIND,
	STORAGE_SET,
	UNIFORM_SET,
	DRAW,
	COMPUTE_PIPELINE,
	COMPUTE_SETS,
	DISPATCH,
	INDIRECT,
	INDIRECT_COUNT
} Kind;

typedef struct {
	Kind kind;
	union {
		Barrier barrier;
		struct {
			Buffer       src, dst;
			VkBufferCopy region;
		} copy;
		struct {
			Buffer       buffer;
			VkDeviceSize offset;
			VkIndexType  type;
		} bind;
		struct {
			uint32_t ids[3], dynamic;
		} sets;
		VkDrawIndexedIndirectCommand draw;
		Indirect                     indirect;
		unsigned                     pipeline;
		uint32_t                     groups[3];
	};
} Call;

typedef struct {
	Call     calls[MAX_CALLS];
	unsigned count, allocated;
	Range    sets[MAX_SETS + 1][VRX_COMPUTE_BINDINGS];
	_Alignas(256) uint8_t staging[ARENA], uniforms[REF_TOTAL * ALIGNMENT];
} Recording;

extern Recording recording;
void             label(const vrx_backend_t *, vrx_buffer_handle_t, Buffer);
void             capture(const vrx_backend_t *, const vrx_validated_frame_t *, bool first_index);

/* Only inputs to the oracle. A separate prefix plan uses mode instead of
 * the bounded work program. No T2 operands or counters enter this check. */
typedef struct {
	const RefAnswers   *answers;
	const Profile      *profile;
	vrx_indirect_mode_t mode;
	vrx_capabilities_t  caps;
} Fixture;

void check_recording(const Fixture *);
void report_recordings(void);

typedef struct {
	unsigned    at;
	const char *error;
	Difference  excess;
} Result;

Result inspect(const Recording *, const Fixture *);
