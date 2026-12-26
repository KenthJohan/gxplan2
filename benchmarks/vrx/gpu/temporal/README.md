# Two views sharing a deferred minimap

Run the [correctness checks](../../../../vendor/vrx/README.md#tests) first.
Use one timestamp-capable GPU, the same prerequisites as the [graph
runner](../graph/README.md) and a fresh output directory.

```sh
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
bash benchmarks/vrx/gpu/temporal/run.sh /tmp/temporal-results
python3 -B benchmarks/vrx/gpu/temporal/replay.py /tmp/temporal-results
```

All policies receive the same two required views, observable copy, map update
and skippable overlay each frame. A refresh copies 512 triangles once.
Reuse still draws the map twice. The second reader allows two older frames,
the first allows four. A map request is due within two frames. Superseding
the pending request retains its deadline. The overlay has a ranking deadline
but may only run in the current frame. The interval control alternates the
map and overlay. Round-robin alternates first choice within budget. The
priority candidate orders by deadline, descending priority and job ID.
All policies force missing or expired inputs and due updates.

Use 32 warm frames and 512 measured frames. Compare both orders twice.
Time wall through device idle, process CPU, command-buffer GPU time and
scheduler wall separately. Include revision publication, input packing and
both views. Do readback in a separate replay. Require exact images against
repacked selected versions and report different pixels against full updates.

Calibrate in a separate run, cycling both contributions independently for
three main workloads. Use medians at the middle workload for the CPU, GPU
and completed wall budgets, allowing the more expensive single contribution.
Estimate the marginal cost of each contribution over the base separately.
Test replacing just the CPU estimate, just the GPU estimate, then both.
Keep nominal costs for unmeasured axes. Freeze estimates before comparison.
Count actual misses on all three clocks regardless of prediction policy.

Only consider retention at the same age bounds and within two percentage
points of both application update rates, without higher mean pixel error.
Require repeatably fewer completed budget misses or lower tails across both
orders against the best application control. A reduction from skipping
more contributions alone does not qualify.
