#pragma once

#include "test_gpu.h"
#include "../../src/vrx_t2.h"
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
	STRIDE          = 64,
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

typedef struct {
	RefTrace trace;
	unsigned cuts, records;
	int      batches;
} Expansion;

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

vrx_encoder_t worker(vrx_frame_t *frame, Layout layout, unsigned i, unsigned n);
void          describe(const char *name, Path path, Layout layout, vrx_compile_mode_t mode);
void          describe_setup(const char *name);
void          report(const RefAnswers *answers, const Expansion *actual);
void          reject_fault(const RefAnswers *answers, const Expansion *actual, RefVerdict why);
void          cut(Expansion *actual);
size_t        command_size(const vrx_t2cmd_list_t *list, size_t at, uint32_t *op);
void          decode(const vrx_t2cmd_list_t *list, Device device, Expansion *actual);
typedef enum {
	CHANGE_SEQUENCE,
	RESET_LOCAL,
	CHANGE_OWNER,
	CHANGE_BASE,
	CHANGE_MESH,
	REVERSE_EFFECTS,
	EARLY_COPY,
	SPLIT_FIXED,
	REMOVE_BREAK,
	CHANGE_GROUP,
	CHANGE_LOAD,
	SWAP_INDEPENDENT
} Mutation;

void exercise(Mutation change, const vrx_t2cmd_list_t *list, Device device,
const RefAnswers *answers, const Expansion *original);
void test_compiler(void);
void test_graph(void);
