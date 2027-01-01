#pragma once

#include "test_gpu.h"
#include "../../src/rendering/vrx_t2.h"
#include "reference.h"
#include <stdio.h>
#include <string.h>

/* Fixed test device and shader ABI. Slot zero, two consecutive frame
 * reservations, each containing four 64-byte scalar tokens. */
enum {
	VERTICES = 1,
	INDICES,
	FIRST,
	SECOND,
	PATCH,
	TRIANGLE        = 60,
	MESHES          = 3,
	STRIDE          = 64,
	RESERVATIONS    = 2,
	PAYLOAD_BYTES   = RESERVATIONS * REF_CELLS * STRIDE,
	DRAW_CAPACITY   = 2,
	ARENA           = 1024,
	EFFECT_PIPELINE = 3,
	DRAW_EVENT      = 1,
	EFFECT_EVENT    = 2,
	PATCH_OP        = 1,
	PATCH_CELL      = 1
};

typedef struct {
	vrx_buffer_handle_t vertices, indices, storage;
	int                 exit_version;
} Device;

/* P and Q live in the same word. */
enum { SEED = 1,
	P,
	Q,
	LEFT,
	RIGHT,
	UNUSED };
typedef struct {
	vrx_buffer_handle_t seed, shared, left, right, unused;
} Buffers;

typedef struct {
	unsigned draws, instances, pushes;
	unsigned pipeline_binds, material_binds, vertex_binds, index_binds, payload_binds, table_binds;
	unsigned passes, loads, stores, groups, copy_passes;
	unsigned uploads, entry_bytes, table_bytes, copies, copy_bytes;
	size_t   command_bytes;
} Counts;

typedef struct {
	RefTrace trace;
	unsigned cuts, records;
	Counts   counts;
} Expansion;

typedef enum {
	UI,
	UNORDERED_ABA,
	UNORDERED_ABCA,
	UNORDERED_SPLIT,
	UNORDERED_CUT,
	MATERIALS,
	TIES,
	OWNERS,
	SPLIT,
	FIXED,
	EFFECTS,
	BOUNDARY,
	MOVING_CUT,
	INNER_JOIN,
	OVERWRITE,
	EQUAL_WRITE,
	EARLY,
	TOO_LARGE,
	DUPLICATE,
	INTERIOR,
	MIXED_EFFECT,
	REPEATED,
	MEMBER_SPLIT,
	GAPS,
	SEAM,
	RUN_CUT,
	DISTRIBUTION,
	WRITERS
} Scenario;

/* Compiler inputs that are outside the work model. A private T1 header
 * can carry several logical sequence IDs. Copies have no draw packet. */
typedef struct {
	Scenario           scenario;
	vrx_compile_mode_t mode;
	unsigned           declared_groups, copy_size;
	unsigned           packet[REF_OPS + 1];
	bool               separated_repeat;
} Profile;

typedef struct {
	const char *field;
	uint64_t    expected, observed;
} Difference;

typedef struct {
	const vrx_t2cmd_list_t *list;
	Device                  device;
	const RefAnswers       *answers;
	const Profile          *profile;
	const Expansion        *original;
} DrawResult;

typedef struct {
	RefProgram program;
	RefBinding binding;
	RefProfile profile;
} Invocation;

typedef enum { CONTIGUOUS,
	INTERLEAVED,
	SHUFFLED,
	LAYOUTS } Layout;
typedef enum { EXPLICIT,
	GRAPH,
	PLAN } Path;

void fail_check(int line, const char *file, const char *condition);
#define CHECK(c)                                \
	do {                                        \
		if (!(c))                               \
			fail_check(__LINE__, __FILE__, #c); \
	} while (0)

vrx_encoder_t   worker(vrx_frame_t *frame, Layout layout, unsigned i, unsigned n);
void            describe(const char *name, Path path, Layout layout, vrx_compile_mode_t mode);
void            describe_setup(const char *name);
void            report_rejection(const RefAnswers *answers);
void            report(const RefAnswers *answers, const Profile *profile, const Expansion *actual, const vrx_t2cmd_list_t *list);
const RefOrder *matching_order(const RefAnswers *answers, const RefTrace *trace);
Counts          bounds(const RefOrder *order, int minimum, const Profile *profile);
Difference      check_counts(const Profile *profile, const Counts *limit, const Expansion *actual);
Difference      check_counters(const Profile *profile, const Expansion *actual, const vrx_compile_stats_t *stats);
void            count_fault(Difference difference, const char *field);
void            reject_fault(const RefAnswers *answers, const Expansion *actual, RefVerdict why);
void            cut(Expansion *actual);
size_t          command_size(const vrx_t2cmd_list_t *list, size_t at, uint32_t *op);
void            decode(const vrx_t2cmd_list_t *list, Device device, Expansion *actual);
void            check_submission(vrx_backend_t *backend, const vrx_t2cmd_list_t *list, const Counts *counts);
typedef enum {
	CHANGE_SEQUENCE,
	RESET_LOCAL,
	CHANGE_OWNER,
	CHANGE_BASE,
	CHANGE_MESH,
	REVERSE_EFFECTS,
	EARLY_COPY,
	SPLIT_FIXED,
	SPLIT_LEGAL,
	RECUT,
	REBIND_MATERIAL,
	SPLIT_UPLOAD,
	MERGE_OVER_LIMIT,
	REMOVE_BREAK,
	CHANGE_GROUP,
	CHANGE_LOAD,
	SWAP_INDEPENDENT
} Mutation;

void exercise(const DrawResult *result, Mutation change);
void test_compiler(void);
void test_graph(void);

#ifdef VRX_TEST_VULKAN
void check_vulkan_draws(vrx_backend_t *, const vrx_t2cmd_list_t *, Device, const RefAnswers *, const Profile *);
void check_vulkan_copies(vrx_backend_t *, const vrx_t2cmd_list_t *, Buffers, const RefAnswers *, const Profile *);
void test_vulkan_runs(void);
#endif
