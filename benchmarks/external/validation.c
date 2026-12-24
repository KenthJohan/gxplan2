/* Built only in validation benchmark trees. All diagnostic walks follow
 * successful validation and discard their private result before replay. */
#include "scene.h"
#include <inttypes.h>

bool validation_audit, validation_stages;

#ifdef VRX_LAYOUT
extern __typeof__(vrx_validate_commands) repeat_full;
#else
extern __typeof__(vrx_validate_commands) __real_vrx_validate_commands;
#define repeat_full __real_vrx_validate_commands
#endif
extern __typeof__(vrx_validate_commands) no_registry, no_draw, no_mask;

/* Stable explicit command vocabulary. Reject graph and unknown commands.
 * Operand layouts are identical in the five archives. */
static void audit(const vrx_t2cmd_list_t *list, Validation *v)
{
#define KIND(name) [VRX_T2OP_##name] = #name
	static const char *const names[] = {
	KIND(BEGIN_COPY_PASS), KIND(UPLOAD_BUFFER), KIND(END_COPY_PASS),
	KIND(BEGIN_RENDER_PASS), KIND(END_RENDER_PASS), KIND(BIND_PIPELINE),
	KIND(BIND_MATERIAL), KIND(BIND_SAMPLERS), KIND(BIND_VERTEX_BUFFER),
	KIND(BIND_INDEX_BUFFER), KIND(BIND_VERTEX_STORAGE_BUFFER),
	KIND(BIND_INSTANCE_INDEX_BUFFER), KIND(PUSH_INSTANCE_INDEX_OFFSET),
	KIND(PUSH_LOGICAL_ID_OFFSET), KIND(DRAW_INDEXED)};
#undef KIND
	for (size_t cursor = 0; cursor < list->head;) {
		uint32_t       op;
		const uint8_t *p = list->buffer + cursor;
		memcpy(&op, p, sizeof op);
		REQUIRE(op < SDL_arraysize(names) && names[op]);
		size_t size = vrx_t2_op_size(op);
		v->decoded  = SDL_crc32(v->decoded, names[op], strlen(names[op]) + 1);
		v->decoded  = SDL_crc32(v->decoded, p + sizeof op, size - sizeof op);
		cursor += size;
	}
	const vrx_upload_plan_t *plan = list->ring->uploads;
	REQUIRE(plan->used.count > plan->producers.count);
#ifdef VRX_SELECTION_AUDIT
	unsigned rank = 0, permuted = atoi(getenv("VRX_PERMUTED"));
#endif
	for (unsigned i = plan->producers.count; i < plan->used.count; ++i) {
		const vrx_upload_request_t *r     = plan->requests + i;
		const uint8_t              *bytes = vrx_record_address(list->ring, r->source_offset);
#ifdef VRX_SELECTION_AUDIT
		REQUIRE(r->bytes % 16 == 0);
		for (unsigned j = 0; j < r->bytes; j += 16) {
			uint32_t words[4];
			memcpy(words, bytes + j, 16);
			unsigned selection = permuted ? 7919 * rank % 10000 : rank;
			unsigned base      = list->ring->frame_index * plan->limits.storage_bytes;
#ifndef VRX_BYTES
			REQUIRE(words[0] <= UINT32_MAX / 64);
			words[0] *= 64;
#endif
			REQUIRE(words[0] == base + 64 * selection && !(words[1] | words[2] | words[3]));
			words[0]   = base + 64 * rank++;
			v->records = SDL_crc32(v->records, words, 16);
		}
#else
		v->records = SDL_crc32(v->records, bytes, r->bytes);
#endif
	}
#ifdef VRX_SELECTION_AUDIT
	REQUIRE(rank == 10000);
#endif
}

#ifdef VRX_RESERVATIONS
void observe_validation(const vrx_backend_t *b, const vrx_t2cmd_list_t *list, Validation *v)
{
	(void)b;
	REQUIRE(validation_audit && !validation_stages);
	audit(list, v);
}
#else
/* Isolate the serial opcode/size dependency without instrumenting the loop. */
static size_t decode(const vrx_t2cmd_list_t *list)
{
	size_t cursor = 0;
	while (cursor < list->head) {
		uint32_t op;
		REQUIRE(list->head - cursor >= sizeof op);
		memcpy(&op, list->buffer + cursor, sizeof op);
		size_t size = vrx_t2_op_size(op);
		REQUIRE(size && size <= list->head - cursor);
		cursor += size;
	}
	return cursor;
}

void observe_validation(const vrx_backend_t *b, const vrx_t2cmd_list_t *list, Validation *v)
{
	if (validation_audit)
		audit(list, v);
	if (!validation_stages)
		return;

	static unsigned                    rotation;
	vrx_validated_frame_t              scratch;
	__typeof__(vrx_validate_commands) *walks[] = {repeat_full, no_registry, no_draw, no_mask};
	uint64_t                          *times[] = {&v->full_ns, &v->no_registry_ns, &v->no_draw_ns, &v->no_mask_ns, &v->decode_ns};
#ifdef VRX_LAYOUT
	unsigned offset = (uintptr_t)walks[0] % 64;
	for (unsigned i = 1; i < SDL_arraysize(walks); ++i)
		REQUIRE((uintptr_t)walks[i] % 64 == offset);
	v->offset = offset;
#endif
	uint64_t start = SDL_GetTicksNS();
	for (unsigned i = 0; i < SDL_arraysize(times); ++i) {
		unsigned j = (rotation + i) % SDL_arraysize(times);
		uint64_t t = SDL_GetTicksNS();
		if (j == SDL_arraysize(walks))
			REQUIRE(decode(list) == list->head);
		else
			REQUIRE(!walks[j](b, list, &scratch));
		*times[j] = SDL_GetTicksNS() - t;
	}
	++rotation;
	v->probes_ns = SDL_GetTicksNS() - start;
}

#endif

void print_validation(Validation v)
{
#ifdef VRX_SELECTION_TIMING
	printf("allocate_ns=%" PRIu64 " reserve_ns=%" PRIu64 " walk_ns=%" PRIu64 " selection_B=%" PRIu64 " capacity_B=%" PRIu64 " ",
	v.allocate_ns, v.reserve_ns, v.walk_ns, v.selection_bytes, v.capacity_bytes);
#endif
	if (validation_audit)
		printf("decoded=%" PRIu64 " records=%" PRIu64 " ", v.decoded, v.records);
#ifdef VRX_LAYOUT
	if (validation_stages)
		printf("offset=%" PRIu64 " ", v.offset);
#endif
	if (validation_stages)
		printf("decode_ns=%" PRIu64 " full_ns=%" PRIu64 " no_registry_ns=%" PRIu64 " no_draw_ns=%" PRIu64 " no_mask_ns=%" PRIu64 " probes_ns=%" PRIu64 " ",
		v.decode_ns, v.full_ns, v.no_registry_ns, v.no_draw_ns, v.no_mask_ns, v.probes_ns);
}
