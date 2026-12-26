#pragma once
/* 8C experiment, shared by the library checks and the workload. One coordinator
 * selects between two producer plans and two terminal sets before plan begin.
 * All frame numbers are positive. Source revisions advance with frame number. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <vrx.h>

enum { MAP_UPDATE,
	CONTRIBUTION,
	JOBS,
	MAP_VERSIONS = VRX_FRAMES_IN_FLIGHT + 1 };
typedef enum { FULL,
	INTERVAL,
	ROTATION,
	PRIORITY } temporal_policy_t;
typedef enum { REQUIRED,
	DEFER,
	SKIP } permission_t;

typedef struct {
	uint64_t cpu, gpu;
} budget_t;

typedef struct {
	unsigned     job;
	permission_t permission;
	uint64_t     source, deadline;
	unsigned     priority;
} update_t;

typedef struct {
	uint64_t frame, epoch;
	unsigned max_age[2];
	budget_t limit, base, extra[JOBS];
	update_t requests[JOBS];
	unsigned count;
} demand_t;

typedef struct {
	uint64_t frame, epoch, source;
	unsigned buffer;
	bool     refresh, effect, forced, over, superseded;
	budget_t cost;
	update_t update;
} selection_t;

typedef struct {
	uint64_t    epoch, latest;
	unsigned    buffer;
	update_t    pending;
	selection_t flights[VRX_FRAMES_IN_FLIGHT];
} timeline_t;

static inline bool exceeds(budget_t cost, budget_t limit)
{
	return cost.cpu > limit.cpu || cost.gpu > limit.gpu;
}

/* Rank legal choices only. Stable job ID resolves exact ties. */
static inline bool earlier(update_t a, update_t b)
{
	if (a.deadline != b.deadline)
		return a.deadline < b.deadline;
	if (a.priority != b.priority)
		return a.priority > b.priority;
	return a.job < b.job;
}

/* A failed submission can return an older request after a newer arrival.
 * The input and the service deadline advance independently. */
static inline update_t merge_updates(update_t pending, update_t incoming)
{
	if (!pending.source)
		return incoming;
	if (!incoming.source)
		return pending;
	update_t result = incoming.source > pending.source ? incoming : pending;
	result.deadline = incoming.deadline < pending.deadline ? incoming.deadline : pending.deadline;
	return result;
}

static inline unsigned free_map(const timeline_t *t)
{
	unsigned used = t->latest ? 1u << t->buffer : 0;
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; i++)
		if (t->flights[i].frame)
			used |= 1u << t->flights[i].buffer;
	for (unsigned i = 0; i < MAP_VERSIONS; i++)
		if (!(used & (1u << i)))
			return i;
	abort();
}

static inline selection_t temporal_select(timeline_t *t, const demand_t *d, temporal_policy_t policy)
{
	assert(d->frame && d->epoch && d->epoch >= t->epoch && d->count <= JOBS);
	if (d->epoch != t->epoch) {
		t->epoch   = d->epoch;
		t->latest  = 0;
		t->pending = (update_t){0};
	}
	selection_t s          = {.frame = d->frame, .epoch = t->epoch, .cost = d->base};
	update_t    jobs[JOBS] = {0};
	for (unsigned i = 0; i < d->count; i++) {
		update_t u = d->requests[i];
		assert(u.job < JOBS && !jobs[u.job].source && u.source == d->frame);
		assert(u.permission == REQUIRED || u.permission == (u.job == MAP_UPDATE ? DEFER : SKIP));
		jobs[u.job] = u;
	}
	/* Only the minimap is replaceable. New inputs cannot postpone service. */
	update_t *map = jobs + MAP_UPDATE;
	s.superseded  = t->pending.source && map->source;
	*map          = merge_updates(t->pending, *map);
	uint64_t age  = d->frame - t->latest;
	s.forced      = !t->latest || age > d->max_age[0] || age > d->max_age[1] ||
	           (map->source && (map->permission == REQUIRED || map->deadline <= d->frame));
	if (s.forced && (!map->source || d->frame - map->source > d->max_age[0] || d->frame - map->source > d->max_age[1]))
		*map = (update_t){MAP_UPDATE, REQUIRED, d->frame, d->frame, 0};
	s.update            = *map;
	t->pending          = *map;
	bool     must[JOBS] = {s.forced, jobs[CONTRIBUTION].source && jobs[CONTRIBUTION].permission == REQUIRED};
	unsigned first      = MAP_UPDATE;
	if (policy == ROTATION)
		first = d->frame % 2;
	if (policy == PRIORITY && earlier(jobs[CONTRIBUTION], *map))
		first = CONTRIBUTION;
	if (must[1 - first])
		first = 1 - first;
	for (unsigned i = 0; i < JOBS; i++) {
		unsigned j = first ^ i;
		if (!jobs[j].source)
			continue;
		budget_t total = {s.cost.cpu + d->extra[j].cpu, s.cost.gpu + d->extra[j].gpu};
		if (!must[j] && policy != FULL) {
			if (policy == INTERVAL) {
				if ((d->frame - 1) % 2 != j)
					continue;
			} else if (exceeds(total, d->limit))
				continue;
		}
		s.cost = total;
		if (j == MAP_UPDATE)
			s.refresh = true;
		else
			s.effect = true;
	}
	s.over   = exceeds(s.cost, d->limit);
	s.source = s.refresh ? map->source : t->latest;
	s.buffer = s.refresh ? free_map(t) : t->buffer;
	assert(s.source && d->frame - s.source <= d->max_age[0] && d->frame - s.source <= d->max_age[1]);
	return s;
}

/* Cancellation before issue leaves the pending update intact. Even an
 * unsuccessful submission that reached the queue needs a retirement token. */
static inline void temporal_issue(timeline_t *t, selection_t s)
{
	unsigned i = 0;
	while (i < VRX_FRAMES_IN_FLIGHT && t->flights[i].frame)
		i++;
	assert(i < VRX_FRAMES_IN_FLIGHT && s.epoch == t->epoch);
	t->flights[i] = s;
	if (s.refresh)
		t->pending = (update_t){0};
}

/* Called only with completion proof. Frame tokens avoid ABA on slot reuse. */
static inline bool temporal_complete(timeline_t *t, uint64_t frame, bool success)
{
	for (unsigned i = 0; i < VRX_FRAMES_IN_FLIGHT; i++) {
		selection_t s = t->flights[i];
		if (!frame || s.frame != frame)
			continue;
		t->flights[i] = (selection_t){0};
		if (s.refresh && s.epoch == t->epoch && s.source > t->latest) {
			if (success) {
				t->latest = s.source;
				t->buffer = s.buffer;
				if (t->pending.source <= s.source)
					t->pending = (update_t){0};
			} else
				t->pending = merge_updates(t->pending, s.update);
		}
		return true;
	}
	return false;
}
