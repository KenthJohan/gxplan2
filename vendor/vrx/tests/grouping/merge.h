/* Common test inputs for the historical and isolated producers. */
static bool share(const Case *c, Path path, Draw a, Draw b)
{
	return !a.indivisible && !b.indivisible && !(a.flags & VRX_SIDE_EFFECT) && !b.flags &&
	       group(c, path, a) == group(c, path, b) && selected(c, a) == selected(c, b) &&
	       a.mesh == b.mesh && a.pipeline == b.pipeline && a.material == b.material && a.depth == b.depth;
}

/* Producers receive reverse declarations. Sort each local list, then
 * merge by sequence. Concatenation is an independent control. */
static bool merge_inputs(const Case *c, Layout layout, vrx_frame_t *frame, Draw *ordered)
{
	Draw     lane[3][REF_OPS];
	unsigned used[3] = {0}, head[3] = {0};
	for (unsigned i = c->n; i-- > 0;) {
		unsigned w = worker(frame, layout, i, c->n).worker - frame->recording->workers;
		unsigned j = used[w]++;
		while (j && lane[w][j - 1].sequence > c->draw[i].sequence) {
			lane[w][j] = lane[w][j - 1];
			--j;
		}
		lane[w][j] = c->draw[i];
	}
	for (unsigned i = 0; i < c->n; ++i) {
		unsigned best = 3;
		for (unsigned w = 0; w < 3; ++w)
			if (head[w] < used[w] && (best == 3 || lane[w][head[w]].sequence < lane[best][head[best]].sequence))
				best = w;
		CHECK(best < 3);
		ordered[i] = lane[best][head[best]++];
		if (i && ordered[i - 1].sequence == ordered[i].sequence)
			return false;
	}
	/* Project both products onto each state key. On the four equal
	 * selections, both noncontiguous layouts must expose the bad merge. */
	bool differs = false;
	for (unsigned i = 0; i < c->n; ++i) {
		unsigned k = 0;
		for (unsigned w = 0; w < 3; ++w)
			for (unsigned j = 0; j < used[w]; ++j) {
				Draw d = lane[w][j];
				if (!share(c, EXPLICIT, ordered[i], d))
					continue;
				while (k < c->n && !share(c, EXPLICIT, ordered[i], ordered[k]))
					++k;
				CHECK(k < c->n);
				differs |= ordered[k++].sequence != d.sequence;
			}
	}
	if (layout == CONTIGUOUS)
		CHECK(!differs);
	if (c->scenario == REPEATED)
		CHECK(differs == (layout != CONTIGUOUS));
	return true;
}
