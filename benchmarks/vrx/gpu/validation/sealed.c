/* Extra walks of the exact frame accepted by the submitting validator.
 * Only its result reaches replay. Keep clocks outside command loops. */
#include "backend/internal.h"
#include <SDL3/SDL.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern __typeof__(vrx_validate_commands) __real_vrx_validate_commands;
#ifdef FRAGMENT
extern __typeof__(vrx_validate_commands) fragment_validate;
#endif

typedef struct {
	uint64_t ns[3];
	unsigned entry, records, selections, inputs, owners, tables, logical, bytes, slot;
	unsigned changes, words, frozen;
} Sample;

static Sample   samples[208];
static unsigned written, readback;

static void compare(const vrx_validated_frame_t *a, const vrx_validated_frame_t *b)
{
	if (a->list != b->list || a->slot != b->slot || a->uniform_count != b->uniform_count ||
	    a->material_span != b->material_span || a->dispatches != b->dispatches ||
	    a->buffers != b->buffers || a->renders != b->renders || a->targets != b->targets ||
	    memcmp(a->compute, b->compute, sizeof a->compute) || memcmp(a->pipelines, b->pipelines, sizeof a->pipelines) ||
	    memcmp(a->materials, b->materials, sizeof a->materials))
		abort();
#ifdef FRAGMENT
	if (a->generated_bindings != b->generated_bindings || memcmp(a->writes, b->writes, sizeof a->writes))
		abort();
#endif
}

void observe_sealed(const vrx_backend_t *b, const vrx_t2cmd_list_t *list, const vrx_validated_frame_t *original)
{
	if (written >= SDL_arraysize(samples))
		abort();
	Sample                            *s       = samples + written;
	__typeof__(vrx_validate_commands) *walks[] = {
	__real_vrx_validate_commands,
	__real_vrx_validate_commands,
#ifdef FRAGMENT
	fragment_validate,
#endif
	};
	s->entry = (uintptr_t)walks[0] % 4096;
	for (unsigned j = 0; j < SDL_arraysize(walks); ++j) {
		unsigned i = (j + written) % SDL_arraysize(walks);
		if ((uintptr_t)walks[i] % 4096 != s->entry)
			abort();
		vrx_validated_frame_t scratch;
		uint64_t              start = SDL_GetTicksNS();
		const char           *error = walks[i](b, list, &scratch);
		s->ns[i]                    = SDL_GetTicksNS() - start;
		if (error)
			abort();
		compare(original, &scratch);
	}
	++written;
	const vrx_upload_plan_t *p = b->ring.uploads;
	s->slot                    = b->ring.frame_index;
	s->inputs                  = p->selection_count;
	s->tables                  = p->table_count;
	s->owners                  = p->used.owners;
	s->bytes                   = p->table_bytes;
	s->logical                 = p->selections[0].logical;
	s->records                 = (uintptr_t)vrx_record_address(&b->ring, p->requests[p->producers.count].source_offset) % 4096;
	s->selections              = (uintptr_t)p->selections % 4096;
	if (getenv("VRX_WALK_AUDIT")) {
		for (unsigned i = 0; i < p->selection_count; ++i) {
			const vrx_selection_t *input    = p->selections + i;
			uint32_t               fields[] = {input->owner, input->logical, input->count, input->first, input->sequence};
			s->frozen                       = SDL_crc32(s->frozen, fields, sizeof fields);
			s->changes += !i || input->owner != input[-1].owner;
			if (input->logical != s->logical)
				abort();
		}
		for (unsigned i = p->producers.count; i < p->used.count; ++i) {
			const vrx_upload_request_t *r = p->requests + i;
			s->words                      = SDL_crc32(s->words, vrx_record_address(&b->ring, r->source_offset), r->bytes);
		}
	}
}

void print_sealed(void)
{
	if (readback >= written)
		abort();
	const Sample *s = samples + readback++;
	printf("sealed_ns=%" PRIu64 " self_ns=%" PRIu64 " fragment_ns=%" PRIu64
	       " entry=%u records_mod=%u selections_mod=%u inputs=%u owners=%u tables_count=%u logical=%u table_bytes=%u frame_slot=%u changes=%u words=%u frozen=%u ",
	s->ns[0], s->ns[1], s->ns[2], s->entry, s->records, s->selections, s->inputs, s->owners,
	s->tables, s->logical, s->bytes, s->slot, s->changes, s->words, s->frozen);
}
