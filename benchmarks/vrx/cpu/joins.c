/* Untimed. Keep one copy live while the number of version bindings
 * crosses the point where alias sorting needs more space than operands. */
#include "test_gpu.h"
#include "plan_inputs.h"
#include "backend/internal.h"
#include "compiler/execution.h"
#include "recording/declarations.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned allocations, joins, growth, bindings, binding_calls;
void           *__real_malloc(size_t);
void           *__real_calloc(size_t, size_t);
void           *__real_realloc(void *, size_t);

void *__wrap_malloc(size_t bytes)
{
	++allocations;
	return __real_malloc(bytes);
}

void *__wrap_calloc(size_t n, size_t bytes)
{
	++allocations;
	return __real_calloc(n, bytes);
}

void *__wrap_realloc(void *old, size_t bytes)
{
	++allocations;
	return __real_realloc(old, bytes);
}

extern __typeof__(vrx_recording_join_inputs) __real_vrx_recording_join_inputs;
bool                                         __wrap_vrx_recording_join_inputs(vrx_recording_t *r, const vrx_logical_t *definition, const vrx_plan_buffer_t *rules,
                                        uint32_t max_operands, const vrx_snapshot_t *snapshot, vrx_compile_stats_t *stats)
{
	unsigned before   = allocations;
	size_t   capacity = r->graph_capacity;
	++joins;
	bool ok = __real_vrx_recording_join_inputs(r, definition, rules, max_operands, snapshot, stats);
	growth  = allocations - before;
	assert(growth == (r->graph_capacity > capacity));
	return ok;
}

extern __typeof__(vrx_instantiate) __real_vrx_instantiate;
bool                               __wrap_vrx_instantiate(const vrx_recording_t *r, const vrx_snapshot_t *snapshot)
{
	unsigned before = allocations;
	++bindings;
	bool ok = __real_vrx_instantiate(r, snapshot);
	binding_calls += allocations - before;
	return ok;
}

enum { PEAK = 128 };

static vrx_execution_plan_t *definition(unsigned n)
{
	vrx_version_t v[PEAK];
	for (unsigned i = 0; i < n; ++i)
		v[i] = plan_buffer(i + 1, i + 1, 16, i == 1 ? VRX_PRODUCED : VRX_IMPORTED_INITIALIZED);
	const vrx_access_t   uses[] = {plan_device(1, true, VRX_READ), plan_device(2, true, VRX_WRITE)};
	const vrx_work_t     copy   = {.id = 1, .kind = VRX_WORK_COPY, .accesses = uses, .access_count = 2, .observable = true};
	const vrx_root_set_t empty  = {0};
	return vrx_plan_compile(&(vrx_graph_definition_t){.versions = v, .version_count = n, .work = &copy, .work_count = 1, .choices = &empty, .choice_count = 1});
}

static void measure(bool reuse, vrx_compile_mode_t mode)
{
	vrx_backend_t b;
	test_backend_init(&b, 1024);
	vrx_frame_t f;
	assert(vrx_frame_init(&f, &(vrx_encoder_desc_t){1, 1, 65536}));
	vrx_t2cmd_list_t      list = {0};
	vrx_buffer_handle_t   src = test_buffer(&b, VRX_BUFFER_VERTEX, PEAK * 16), dst = test_buffer(&b, VRX_BUFFER_VERTEX, 16);
	vrx_execution_plan_t *small = reuse ? definition(2) : NULL, *large = reuse ? definition(PEAK) : NULL;
	assert(!reuse || (small && large));
	const unsigned counts[] = {2, 2, PEAK, PEAK, 2, PEAK};
	for (unsigned i = 0; i < SDL_arraysize(counts); ++i) {
		unsigned n  = counts[i];
		allocations = joins = growth = bindings = binding_calls = 0;
		assert(vrx_backend_begin(&b));
		if (reuse)
			assert(vrx_frame_begin_plan(&f, b.resources, &b.ring, n == PEAK ? large : small, 0, (vrx_texture_view_t){0}));
		else
			assert(vrx_frame_begin_graph(&f, b.resources, &b.ring, (vrx_texture_view_t){0}));
		unsigned      begin = allocations;
		vrx_encoder_t e     = vrx_frame_encoder(&f, 0);
		/* Descending offsets force the merge sort to use its second array. */
		for (unsigned j = 0; j < n; ++j) {
			vrx_buffer_slice_t slice = j == 1 ? (vrx_buffer_slice_t){dst, 0, 16} : (vrx_buffer_slice_t){src, (PEAK - 1 - j) * 16, 16};
			assert(vrx_graph_buffer(e, j + 1, slice, j == 1 ? VRX_PRODUCED : VRX_IMPORTED_INITIALIZED));
		}
		if (!reuse)
			assert(vrx_graph_copy(e, &(vrx_graph_copy_t){.id = 1, .source = 1, .destination = 2, .observable = true}));
		assert(allocations == begin);
		assert(vrx_frame_compile(&f, &list, mode, NULL) && list.stats.emitted_copies == 1 && list.stats.transferred_bytes == 16);
		unsigned total = allocations;
		assert(joins == 1 && growth == (i == 0 || i == 2) && bindings == reuse && !binding_calls);
		const vrx_joined_t *s        = f.recording->joined;
		size_t              scratch  = reuse ? (n == PEAK ? 2 * n * sizeof(uint32_t) : 2 * sizeof(vrx_access_t)) : 0;
		const void         *tail     = reuse ? (const void *)s->operands : (const void *)(s->desc.work->accesses + 2);
		size_t              occupied = (const unsigned char *)tail - (const unsigned char *)s + scratch;
		size_t              retained = f.recording->graph_capacity;
		assert(occupied <= retained && (i == 4 || occupied == retained));
		vrx_validated_frame_t checked;
		assert(!vrx_validate_commands(&b, &list, &checked));
		printf("%s,%u,%u,%u,%u,%u,%u,%u,%zu,%zu,%zu\n", reuse ? "plan" : "fresh", mode, i, n, begin, total, growth, binding_calls, scratch, occupied, retained);
		assert(vrx_backend_cancel(&b));
	}
	if (reuse) {
		vrx_plan_release(small);
		vrx_plan_release(large);
	}
	vrx_t2cmd_list_fini(&list);
	vrx_frame_fini(&f);
	assert(vrx_backend_fini(&b));
}

int main(void)
{
	puts("path,mode,frame,versions,begin_allocations,total_allocations,join_allocations,binding_allocations,scratch_B,joined_B,capacity_B");
	for (int mode = 0; mode <= VRX_COMPILE_REFERENCE; ++mode) {
		measure(false, mode);
		measure(true, mode);
	}
}
