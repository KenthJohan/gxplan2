#include "temporal.h"

static demand_t request(uint64_t f)
{
	return (demand_t){.frame = f, .epoch = 1, .max_age = {5, 4}, .limit = {3, 3}, .base = {1, 1}, .extra = {{2, 1}, {1, 2}}, .requests = {{MAP_UPDATE, DEFER, f, f + 2, 1}, {CONTRIBUTION, SKIP, f, f + 2, 2}}, .count = 2};
}

static selection_t select_shuffled(timeline_t *t, demand_t d, temporal_policy_t policy)
{
	timeline_t  other = *t;
	selection_t s     = temporal_select(t, &d, policy);
	update_t    u     = d.requests[0];
	d.requests[0]     = d.requests[1];
	d.requests[1]     = u;
	selection_t b     = temporal_select(&other, &d, policy);
	assert(s.source == b.source && s.refresh == b.refresh && s.effect == b.effect && s.buffer == b.buffer && s.over == b.over);
	assert(s.cost.cpu == b.cost.cpu && s.cost.gpu == b.cost.gpu && t->pending.deadline == other.pending.deadline);
	return s;
}

static void schedules(void)
{
	for (unsigned policy = FULL; policy <= PRIORITY; policy++) {
		timeline_t t = {0};
		for (unsigned i = 1; i <= 10000; i++) {
			demand_t d = request(i);
			if (i % 8 < 4)
				d.limit = (budget_t){0, 0};
			if (i % 17 == 0)
				d.requests[1].permission = REQUIRED;
			if (i % 13 == 0)
				d.max_age[i % 2] = 0;
			uint64_t    last = t.latest;
			selection_t s    = select_shuffled(&t, d, policy);
			assert(s.refresh || (s.source == last && i - last <= 2));
			assert(i % 17 || s.effect);
			assert(i % 13 || s.refresh);
			assert(s.cost.cpu == 1u + 2 * s.refresh + s.effect && s.cost.gpu == 1u + s.refresh + 2 * s.effect);
			assert(s.over == exceeds(s.cost, d.limit));
			if (policy == FULL)
				assert(s.refresh && s.effect);
			temporal_issue(&t, s);
			assert(temporal_complete(&t, i, true));
			assert(!!t.pending.source != s.refresh);
		}
	}
}

static void independent_budgets(void)
{
	demand_t d = request(2);
	/* CPU admits only the overlay. GPU admits only the map. */
	timeline_t cpu = {.epoch = 1, .latest = 1}, gpu = cpu;
	d.requests[MAP_UPDATE].priority = 3;
	d.limit                         = (budget_t){2, 3};
	selection_t s                   = select_shuffled(&cpu, d, PRIORITY);
	assert(!s.refresh && s.effect && !s.over);
	d.requests[MAP_UPDATE].priority = 1;
	d.limit                         = (budget_t){3, 2};
	s                               = select_shuffled(&gpu, d, PRIORITY);
	assert(s.refresh && !s.effect && !s.over);

	/* A long reader tolerance cannot starve the pending update. */
	timeline_t queue = {.epoch = 1, .latest = 1};
	for (unsigned frame = 2; frame <= 4; frame++) {
		d            = request(frame);
		d.max_age[0] = d.max_age[1] = 100;
		d.limit                     = (budget_t){1, 1};
		s                           = select_shuffled(&queue, d, PRIORITY);
		assert(s.update.deadline == 4 && s.refresh == (frame == 4) && s.over == s.refresh);
		assert(s.superseded == (frame > 2) && !s.effect);
		temporal_issue(&queue, s);
		assert(temporal_complete(&queue, frame, true));
	}
	assert(queue.latest == 4 && !queue.pending.source);
}

static void failure_with_pending_input(void)
{
	timeline_t t           = {.epoch = 1, .latest = 1};
	demand_t   d           = request(2);
	d.requests[0].priority = 3;
	selection_t s          = select_shuffled(&t, d, PRIORITY);
	assert(s.refresh && s.update.deadline == 4);
	temporal_issue(&t, s);
	d = request(3);
	s = select_shuffled(&t, d, PRIORITY);
	assert(!s.refresh && s.effect);
	temporal_issue(&t, s);
	assert(temporal_complete(&t, 2, false));
	assert(t.latest == 1 && t.pending.source == 3 && t.pending.deadline == 4);
	d       = request(4);
	d.limit = (budget_t){0, 0};
	s       = select_shuffled(&t, d, PRIORITY);
	assert(s.forced && s.over && s.refresh && s.source == 4);
	temporal_issue(&t, s);
	assert(temporal_complete(&t, 4, true) && temporal_complete(&t, 3, true));
	assert(t.latest == 4 && !t.pending.source);
}

int main(void)
{
	failure_with_pending_input();
	independent_budgets();
	schedules();
	timeline_t  t = {0};
	selection_t a = select_shuffled(&t, request(1), PRIORITY);
	assert(a.refresh && a.forced && !a.effect);
	temporal_issue(&t, a);
	selection_t b = select_shuffled(&t, request(2), PRIORITY);
	assert(b.refresh && b.buffer != a.buffer);
	temporal_issue(&t, b);
	assert(temporal_complete(&t, 2, true) && temporal_complete(&t, 1, true));
	assert(t.latest == 2 && t.buffer == b.buffer && !temporal_complete(&t, 1, true));

	demand_t    d      = request(3);
	timeline_t  before = t;
	selection_t c      = select_shuffled(&t, d, PRIORITY);
	assert(!c.refresh && c.effect && c.source == 2);
	d.requests[0].priority = 2;
	assert(select_shuffled(&before, d, PRIORITY).refresh); /* stable ID */
	temporal_issue(&t, c);
	d                = request(4);
	selection_t next = select_shuffled(&t, d, PRIORITY);
	assert(next.refresh && !next.effect && next.buffer != c.buffer && next.superseded && next.update.deadline == 5);
	temporal_issue(&t, next);
	assert(temporal_complete(&t, 4, false) && t.latest == 2 && t.pending.source == 4);
	d       = request(5);
	d.count = 0; /* quiet frame, retry the failed writer with its original age */
	d.limit = (budget_t){1, 1};
	next    = temporal_select(&t, &d, PRIORITY);
	assert(next.refresh && next.forced && next.over && !next.effect && next.source == 4);
	temporal_issue(&t, next);
	assert(temporal_complete(&t, 5, true) && t.latest == 4);
	d            = request(6);
	d.max_age[1] = 1;
	c            = select_shuffled(&t, d, PRIORITY);
	assert(c.forced && c.refresh && c.buffer != b.buffer);
	temporal_issue(&t, c);
	d = request(7);
	d.epoch++;
	d.requests[1].permission = REQUIRED;
	next                     = select_shuffled(&t, d, PRIORITY);
	assert(next.refresh && next.effect && next.over && next.buffer != c.buffer && next.buffer != b.buffer);
	assert(temporal_complete(&t, 6, true) && !t.latest);
	assert(temporal_complete(&t, 3, true) && !t.latest);
	/* Cancel 7 without issuing. Replacing pending inputs cannot restore
	 * a completion from the invalidated epoch. */
	d.frame = 8;
	d.count = 0;
	next    = temporal_select(&t, &d, PRIORITY);
	assert(next.refresh && next.source == 7 && !next.effect);
	temporal_issue(&t, next);
	assert(temporal_complete(&t, 8, true) && t.latest == 7);
}
