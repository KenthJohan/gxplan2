#include "lower.h"
#include <stdlib.h>
#include <string.h>

void run_store(vrx_indexed_packet_t *draw, RunInput input)
{
	vrx_packet_t *p = (vrx_packet_t *)draw - 1;
	p->flags |= RUN_PACKET | (input.distributed ? DISTRIBUTED : 0);
	Run *run    = (void *)(draw + 1);
	run->length = input.length;
	memcpy(run->members, input.members, input.length * sizeof(Member));
}

/* Called after graph resolution but before any graph analysis or culling.
 * The join supplies the selected slice. Its size bounds each read, not
 * the sum. Multiple members may read exactly the same bytes. */
bool run_resolve(vrx_packet_t *p, const vrx_recording_t *r, size_t remaining)
{
	size_t fixed = sizeof(*p) + sizeof(vrx_indexed_packet_t);
	if (remaining < fixed + sizeof(Run) || p->tag != VRX_INDEXED || !(p->flags & RUN_PACKET) ||
	    (p->flags & ~(RUN_PACKET | DISTRIBUTED | VRX_BOUNDARY_BEFORE | VRX_SIDE_EFFECT)))
		return false;
	vrx_indexed_packet_t    *d    = (void *)(p + 1);
	Run                     *run  = (void *)(d + 1);
	const vrx_upload_plan_t *plan = r->ring->uploads;
	if (!run->length || run_bytes(run->length) > remaining - fixed ||
	    !d->instance_owner || d->instance_owner > plan->producers.owners ||
	    !(d->flags & VRX_GCMD_INDEXED_LOGICAL_IDS) || (run->length > 1 && !vrx_divisible(p, d)))
		return false;
	run->stride    = plan->owners[d->instance_owner - 1].layout.stride;
	uint32_t limit = d->instance_bytes / run->stride;
	uint64_t total = 0;
	for (uint32_t i = 0; i < run->length; ++i) {
		Member m = run->members[i];
		if (!m.count || m.first >= limit || m.count > limit - m.first ||
		    (i && run->members[i - 1].sequence >= m.sequence))
			return false;
		total += m.count;
	}
	if (total > UINT32_MAX)
		return false;
	d->instance_count = total;
	if (r->graph)
		r->joined->payloads[p->group].render.reads += run->length - 1;
	return true;
}

/* The optional state distribution is a separate, narrower proof. Only
 * dense logical IDs and stable ties in a complete zero-depth phase.
 * Ranks are checked independently of the original member IDs. */
static bool distribution(const vrx_phase_plan_t *phase, uint64_t *next)
{
	uint32_t base = phase->entries[0].packet->sequence;
	if (base < *next || (phase->order != VRX_PHASE_OPAQUE && phase->order != VRX_PHASE_UNORDERED))
		return false;
	uint64_t n = 0;
	for (uint32_t i = 0; i < phase->count; ++i) {
		const vrx_packet_t *p   = phase->entries[i].packet;
		const Run          *run = run_of(p);
		if (p->flags != (RUN_PACKET | DISTRIBUTED) || p->depth || p->sequence != base + n)
			return false;
		if (i) {
			const vrx_packet_t *prev  = phase->entries[i - 1].packet;
			const Run          *a     = run_of(prev);
			uint32_t            prior = phase->entries[i - 1].key >> 32, state = phase->entries[i].key >> 32;
			if (prior > state || (prior == state && a->members[a->length - 1].sequence >= run->members[0].sequence))
				return false;
		}
		n += run->length;
	}
	if (base + n > (uint64_t)UINT32_MAX + 1)
		return false;
	uint8_t *seen = calloc((n + 7) / 8, 1);
	if (!seen)
		return false;
	for (uint32_t i = 0; i < phase->count; ++i) {
		const Run *run = run_of(phase->entries[i].packet);
		for (uint32_t j = 0; j < run->length; ++j) {
			uint32_t id  = run->members[j].sequence - base;
			uint8_t  bit = 1u << (id % 8);
			if (id >= n || (seen[id / 8] & bit)) {
				free(seen);
				return false;
			}
			seen[id / 8] |= bit;
		}
	}
	free(seen);
	*next = base + n;
	return true;
}

/* After restoring sequence order, prove that the *last* member precedes
 * the next header, including the first header of a later graph group. */
bool run_order(const vrx_phase_plan_t *phase, uint64_t *next)
{
	if (phase->entries[0].packet->flags & DISTRIBUTED)
		return distribution(phase, next);
	for (uint32_t i = 0; i < phase->count; ++i) {
		const vrx_packet_t *p   = phase->entries[i].packet;
		const Run          *run = run_of(p);
		if ((p->flags & DISTRIBUTED) || p->sequence != run->members[0].sequence || p->sequence < *next)
			return false;
		*next = (uint64_t)run->members[run->length - 1].sequence + 1;
	}
	return true;
}

size_t run_selection_count(const vrx_workspace_t *w)
{
	size_t n = 0;
	for (uint32_t p = 0; p < w->schedule.phase_count; ++p)
		for (uint32_t j = 0; j < w->phases[p].count; ++j)
			n += run_of(w->phases[p].entries[j].packet)->length;
	return n;
}

void run_freeze(const vrx_phase_plan_t *phase, vrx_upload_plan_t *plan)
{
	for (uint32_t j = 0; j < phase->count; ++j) {
		const vrx_packet_t         *packet = phase->entries[j].packet;
		const vrx_indexed_packet_t *draw   = vrx_payload(packet);
		const Run                  *run    = run_of(packet);
		for (uint32_t i = 0; i < run->length; ++i) {
			Member m                                  = run->members[i];
			plan->selections[plan->selection_count++] = (vrx_selection_t){
			.owner = draw->instance_owner, .logical = true, .count = m.count, .first = draw->instance_offset + m.first * run->stride, .sequence = m.sequence};
		}
	}
}

/* The CPU table suffix is dense across physical cuts. Generate from T1,
 * independently of the frozen selections. No split restarts a member scan. */
bool run_instances(const vrx_workspace_t *w, const vrx_gring_allocator_t *ring)
{
	for (uint32_t p = 0; p < w->schedule.phase_count; ++p) {
		const vrx_phase_plan_t *phase = w->phases + p;
		if (!phase->count)
			continue;
		const vrx_upload_request_t *table = &ring->uploads->requests[phase->batches[0].request];
		vrx_instance_record_t      *out   = (void *)vrx_record_address(ring, table->source_offset);
		for (uint32_t i = 0; i < phase->count; ++i) {
			const vrx_packet_t         *packet = phase->entries[i].packet;
			const vrx_indexed_packet_t *d      = vrx_payload(packet);
			const Run                  *run    = run_of(packet);
			for (uint32_t j = 0; j < run->length; ++j) {
				Member m = run->members[j];
				for (uint32_t k = 0; k < m.count; ++k)
					*out++ = (vrx_instance_record_t){.byte_offset = d->instance_offset + (m.first + k) * run->stride, .sequence = m.sequence, .local_id = k};
			}
		}
	}
	return true;
}
