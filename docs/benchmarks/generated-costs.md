# 10.4 Measure end-to-end costs

[GPU-generated commands](../../TODO.md#measure-end-to-end-costs) ·
[Benchmark index](../benchmarks.md) · [Capture and replay](../../benchmarks/vrx/gpu/generated/README.md#cost-capture-and-replay) ·
[Per-case results](../data/vrx-10/costs/cases.csv) · [Raw evidence](../data/vrx-10/costs/)

**Keep CPU-grouped indirect draws. Defer generated state selection.**
At equivalent physical draw work, explicit Vulkan device-generated
commands lost completed FPS beyond unchanged variation in 28 of 32
RTX cases and all 16 supported RADV cases. No case established a gain.
[Four RTX comparisons](#open-comparisons) remain open. Collection stopped
after 192 matched pairs and 192 identical-run pairs.

## Decision by distribution

G denotes CPU grouping and D denotes generated commands. The decision
uses the symmetric FPS difference 200 × (D − G) / (D + G) in each
matched pair. Require all four differences to have the same sign and
each magnitude to exceed the largest absolute symmetric difference of
the four identical pairs **in that case**. The range below gives all
individual matched differences for decided cases only. It uses the
pair mean as denominator. A fall from 20,000 to 10,000 FPS gives
−66.7% by this measure, a 50% reduction relative to G.

| Device and varying state | D losses / open | Paired FPS difference | D − G replay P50, µs | D preprocess P50, µs | D − G latency P99, µs |
|---|---:|---:|---:|---:|---:|
| RTX constant | 6 / 2 | −28.56…−4.23% | +1.01…+3.42 | 5.60–6.38 | −21…+32 |
| RTX pipeline | 8 / 0 | −70.18…−33.02% | −4.03…−3.05 | 35.94–44.86 | +108…+217 |
| RTX geometry | 7 / 1 | −36.91…−17.25% | +1.05…+2.53 | 7.94–8.02 | +34…+159 |
| RTX both | 7 / 1 | −73.22…−19.38% | −5.85…−3.83 | 43.31–52.13 | +96…+425 |
| RADV constant | 8 / 0 | −6.87…−1.30% | +0.56…+0.72 | 1.48 | +8…+11 |
| RADV geometry | 8 / 0 | −8.62…−1.71% | +6.35…+7.30 | 3.04–3.08 | +6…+16 |
| RADV pipeline or both | Unsupported | 16 excluded | — | — | — |

For each case, the stage and tail columns use the median of each arm's
four matched run percentiles, then the difference where indicated.
These are descriptive ranges across decided cases. Only completed FPS
has a decision test. The [case table](../data/vrx-10/costs/cases.csv)
keeps each scene, view, fetch, all four signed differences, all four
controls, and both arms' costs. The [run table](../data/vrx-10/costs/runs.csv.gz)
includes every control and the P50, P95 and P99 stage distributions.

**Fewer CPU calls did save replay time with 40 groups on RTX.** In
scene 3 low with both bindings varied, median replay fell from 10.45
to 5.62 µs. D required 47.22 µs of GPU preprocessing and its dependency.
Median device time went from 43.54 to 95.20 µs. Across those four pairs
D delivered 9,445–9,845 FPS against 19,455–19,647 for G. The largest
unchanged difference was 2.38%. In that case even the lower median
process CPU on D hid substantial variation. In the last DG pair D used
127.91 µs per frame against G's 76.26. See RTX runs 385–400. No uniform
process CPU saving follows from the replay measurements.

**Geometry alone gave D no replay advantage in the decided cases.**
On RADV in scene 7 fixed low, execution P50 was 263.7 / 265.0 µs for
G / D. Both consumed all 10,000 slots. With counted fetch in the same
view both consumed 1,248, and execution took 35.3 / 36.7 µs. The
additional partition dispatch was present on both counted arms. Evaluate
state selection within each fetch mode. Switching fetch changes the work.

### Costs at the same input

Scene 3 fixed, low view, all supported distributions. Each cell gives
G / D. Times are µs per frame except for the one-time list build in ns.
Process CPU is the median of run means. Other per-frame times are the
median of the four run P50s unless a percentile is named.

| Device, state | G group build, ns | Process CPU | Record | Replay | Submit | Fence wait | Completed FPS |
|---|---:|---:|---:|---:|---:|---:|---:|
| RTX constant | 25 | 13.2 / 14.9 | 4.7 / 6.1 | 2.0 / 3.1 | 1.8 / 1.8 | 40.2 / 51.4 | 20,317 / 16,056 |
| RTX pipeline | 80 | 22.6 / 120.4 | 13.2 / 12.5 | 9.6 / 6.6 | 2.8 / 2.7 | 30.1 / 79.5 | 20,426 / 10,093 |
| RTX geometry | 50 | 17.4 / 20.4 | 8.0 / 10.6 | 4.2 / 6.0 | 2.1 / 1.9 | 35.9 / 45.6 | 19,664 / 15,591 |
| RTX both | 85 | 25.6 / 19.6 | 14.1 / 10.2 | 10.5 / 5.6 | 2.9 / 1.8 | 29.0 / 85.1 | 19,581 / 9,637 |
| RADV constant | 30 | 16.5 / 18.5 | 3.6 / 4.4 | 1.9 / 2.5 | 8.3 / 9.2 | 50.1 / 52.5 | 15,787 / 14,856 |
| RADV geometry | 65.5 | 17.4 / 26.0 | 4.8 / 11.9 | 3.2 / 9.9 | 8.2 / 9.1 | 49.8 / 47.5 | 15,629 / 14,439 |

| Device, state | GPU generation | D preprocessing | GPU execution | Latency P50 | P95 | P99 |
|---|---:|---:|---:|---:|---:|---:|
| RTX constant | 29.9 / 30.3 | 6.0 | 12.9 / 19.6 | 93.9 / 119.8 | 99.8 / 126.8 | 121.8 / 135.6 |
| RTX pipeline | 29.8 / 31.9 | 44.9 | 12.4 / 17.6 | 92.6 / 191.5 | 105.2 / 200.7 | 125.9 / 342.6 |
| RTX geometry | 29.9 / 30.5 | 8.0 | 13.1 / 16.0 | 93.8 / 120.3 | 105.7 / 131.9 | 252.0 / 285.9 |
| RTX both | 30.1 / 31.8 | 47.2 | 13.4 / 16.6 | 95.2 / 197.2 | 108.8 / 205.0 | 236.6 / 520.5 |
| RADV constant | 25.5 / 26.7 | 1.5 | 34.9 / 36.7 | 125.5 / 134.5 | 134.3 / 141.9 | 145.7 / 156.7 |
| RADV geometry | 25.5 / 26.8 | 3.1 | 35.8 / 37.0 | 126.8 / 137.2 | 135.2 / 146.2 | 143.4 / 159.0 |

### Storage and reuse

Peak and retained Vulkan allocation bytes coincide within a run. The two
slots are allocated before warm-up and held through the last fence. They
include the duplicated resident inputs, uniforms, geometry, masks,
records, commands, flags, any partition, targets and D's token and scratch
buffers. Count the shared sampled image once. The extra bytes below
include scratch alignment and allocation rounding for both slots. The
CPU group list is separate. Opaque driver storage, pipeline and layout
objects, command pools, queries and measurement arrays are excluded.

| Device, state | G list, B | D tokens / slot, B | D scratch / slot, B | Extra Vulkan allocation, B | Peak G / D across scenes, B |
|---|---:|---:|---:|---:|---:|
| RTX constant | 16 | 16 | 12,544 | 25,632 | 4,046,912 / 4,072,544 |
| RTX pipeline | 640 | 800 | 282,880 | 567,872 | 4,447,232 / 5,015,104 |
| RTX geometry | 320 | 960 | 33,024 | 68,480 | 4,447,072 / 4,515,552 |
| RTX both | 640 | 2,080 | 303,360 | 611,392 | 4,447,232 / 5,058,624 |
| RADV constant | 16 | 16 | 768 | 2,080 | 4,046,432 / 4,048,512 |
| RADV geometry | 320 | 960 | 3,072 | 8,576 | 4,446,592 / 4,455,168 |

## Open comparisons

All four are RTX. The columns follow the actual order of matched pairs.
Each percentage uses the same symmetric denominator as the decision.

| Scene, fetch, view and state | GD | DG | GD | DG | Max control | Reason |
|---|---:|---:|---:|---:|---:|---|
| 5 fixed high, constant | +3.17 | +52.47 | −14.48 | −38.73 | 31.12 | Both orders changed sign |
| 7 fixed low, constant | +9.06 | −7.74 | −0.24 | −14.59 | 64.82 | Conflicting signs, all inside variation |
| 7 counted low, geometry | −22.52 | −5.76 | −8.74 | −17.45 | 16.07 | Two differences inside variation |
| 7 counted high, both | −38.03 | −52.86 | −51.74 | −51.13 | 70.86 | All inside variation |

In the last case, [unchanged G runs 499 and 500](../data/vrx-10/costs/nvidia-time.log)
delivered 6,267 and 13,144 FPS. Their generation medians were 124.03
and 46.72 µs while execution stayed at 18.43 and 18.46 µs. In runs
51 and 52 the GPU medians were close, 49.50 and 48.13 µs, while
request P99 changed from 1,157 to 427 µs. The client samples cannot
identify the cause of either change.

Leave these four cases open. If a decision depends on them, move the
desktop off RTX, verify client isolation and retain frame-level
generation intervals and fence tails under the same bounded rule.
This would test the contribution of contention at the cost of a
different display environment. Persistent control spreads there would
argue against desktop isolation as a solution. No further runs are
justified for adoption on this evidence. A future case would have to
show repeated completed-frame gains with acceptable tails and storage
before considering a separate VRX integration study.

## Work and correctness

Each frame is one 256 × 256 RGBA8 view of 10,000 resident candidates,
with 1,248 visible instances. Keep both [step 3 frusta](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated-state.md#matched-groups)
separate. State 0 holds all bindings, 1 changes pipeline every 256 IDs,
2 switches vertex and index banks every 512, and 3 uses both periods.
These give 1, 40, 20 and 40 maximal groups. RADV supports 0 and 2.
Its [compute-only binding stages](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated.md#stage-and-capacity-limits)
exclude 16 graphics selection cases. No software timing.

| Scene and fetch | Command slots | Nonempty | Consumed by each path |
|---|---:|---:|---:|
| 3 mixed fixed | 1,250 | 1,248 | 1,250 |
| 5 mixed fixed | 1,250 | 156 | 1,250 |
| 7 unique fixed | 10,000 | 1,248 | 10,000 |
| 7 unique counted | 10,000 | 1,248 | 1,248 |

The [shared recorder](../../benchmarks/vrx/gpu/generated/matched.h)
uses the 10.2 classify and scatter dispatches with preceding block sums.
Counted runs with multiple groups repartition the compact prefix at
static offsets on **both** paths. Only five of 40 or three of 20 groups
have draws in those cases. Keep every interval, including the short last
one. Both paths use the same fixed-offset uniform at base four, dynamic
8-byte stride, packed geometry, ordinary shaders and pipeline handles.

* **G** precomputes the immutable group list from the known periods
  without visibility. Replay binds only changed state and makes one
  ordinary fixed or device-counted indexed indirect call per group.
* **D** adds one dispatch to build the ordered count tokens, one
  explicit preprocess and one generated execute. The device reads the
  same argument spans with the same counts as G. Sequence count stays
  at the group count. This tests state selection at known boundaries.
  Eliminating groups, changing partitioning or choosing a different
  visibility producer would change the comparison.

[Before collection](../data/vrx-10/costs/checks/status.txt) the original
[10.2](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated-state.md#observable-selections) and
[10.3](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated-execution.md#ordered-effects) logs and compressed captures
matched byte for byte. The [controls](../data/vrx-10/costs/checks/controls.log)
include all 64 binding swaps, 12 order reversals and 72 scratch reuses.
The [new recorder](../../benchmarks/vrx/gpu/generated/cost.c) then ran
each path independently with ordinary and selection shaders. Each
case used both slots twice per path and shader choice. The
[scene replay](../../benchmarks/vrx/gpu/generated/replay.py) derived
ordered ranges, bindings, masks, ranks, every slot, per-group counts,
zero tails, both overflow flags, logical records and complete images
from the scene. The [audit](../data/vrx-10/costs/checks/replay.log)
passed 512 RTX and 256 RADV readbacks, including 192 scratch reuses.
The disjoint pixels alone cannot prove order. The call traces and
token bytes check sequence order here. The separate overlap fixture
checks last-writer effects. Synchronization validation was clean.

## Measurement boundaries

The [protocol](../../benchmarks/vrx/gpu/generated/README.md#fixed-collection-and-decision-rule)
was fixed before collection. Each of 48 supported cases has four
matched pairs alternating G first and D first and four interleaved
identical pairs, two GG and two DD. Each of 768 runs drains 64 warm-ups,
then records 1,024 frames. There are 786,432 measured frames and
98,304 sets of device timestamps. No additional timing series.

The frame clock starts before the first fence reset and recording and
ends when the last execution fence has been observed. Include the
two-slot fill, all submits and waits, and the final drain. One queue,
one submission per frame. The slot's command buffers, target, records,
arguments, tokens and scratch remain live through its execution fence.
The process CPU clock includes driver threads. Group construction
excludes allocation and is timed once per G run outside the frame loop.
These tens of nanoseconds include clock overhead.
Setup, input population, pipeline creation, validation, readbacks,
diagnostic shading, host gates, query retrieval and file I/O stay outside
the measured interval. There is no display presentation.

Host replay starts after recording generation and includes render setup,
any explicit preprocess recording, draw recording and command-buffer
end. Total recording includes replay. Measure the submission call and
time inside fence waits separately. Request latency pairs each frame's
own start with observation of its own fence. That upper bound includes
the following submission when present. It measures neither display
latency nor the interval between consecutive completions.

One frame in eight carries four device timestamps. Successive
stamped frames alternate slots.
Generation spans the reuse dependency, classification, scatter, any
partition and, for D, token emission through publication. Make compute
writes visible to vertex and indirect reads, plus preprocessing on D.
D snapshots initial render state on a second command buffer, records
preprocessing in the first and publishes writes to indirect reads.
D's middle interval includes that dependency. G uses two adjacent
markers and charges the gap to execution. Execution includes the color
transition, clear, drawing and store. Intervals include marker costs,
possible overlap with the peer and competing activity. They do not
isolate shader duration or pure barrier cost. Stamped frames contribute
to completed FPS. Summarize within-frame differences before taking
percentiles. Stage medians need not sum to the median total.

## Host, evidence and limits

Collected 2026-12-31 on `work-model` at `4225f40` with local
[benchmark changes](../data/vrx-10/costs/checks/inputs.sha256) and the
[timing runner and reducer](../data/vrx-10/costs/checks/timing.sha256).
The [build](../data/vrx-10/costs/checks/build.log) used Linux x86-64,
Ryzen 7 7800X3D, GCC 15.3.0, C11 `-O2 -Wall -Wextra -Werror`,
shaderc 2026.3 and Vulkan headers and validation 1.4.357. The
[same binary](../data/vrx-10/costs/checks/binary.sha256) ran both
phases. One timed process per device on CPUs 4–7, validation off.
Both queues exposed 64 timestamp bits, 1 ns per RTX tick and 10 ns per
RADV tick. All runs used coherent mapped application buffers as in 10.2.
Only explicit preprocessing was timed. Implicit preprocessing passed
the separate correctness tests. The production renderer and work package
are unchanged from `cc82332`. No shared renderer path changed, so the
disabled-path comparisons and renderer closure suite were out of scope.

The [display log](../data/vrx-10/costs/checks/desktop.log) shows DP-2
and HDMI-A-2 enabled on RTX 5080, NVIDIA 620.85.02. [Client samples](../data/vrx-10/costs/checks/clients.csv)
showed the benchmark at 69–90% SM utilization, GNOME Shell, Xwayland
and seven other clients. Missing utilization for other clients during
collection cannot establish idleness. See also [GPU clocks and load](../data/vrx-10/costs/checks/nvidia.csv).
The Radeon Raphael, Mesa RADV 26.2.4, had no active connector.
In [32 samples observing the process](../data/vrx-10/costs/checks/radeon.csv)
the GPU was 99–100% busy with five other visible DRM clients.
Open handles do not measure other clients' work. No settings changed.

| Device | Untimed submissions | Completed frame samples | Per-run metadata |
|---|---|---|---|
| RTX | [Trace](../data/vrx-10/costs/nvidia-audit.log) and [bytes](../data/vrx-10/costs/nvidia.bin.xz) | [524,288](../data/vrx-10/costs/nvidia.csv.gz) | [512 runs](../data/vrx-10/costs/nvidia-time.log) |
| RADV | [Trace](../data/vrx-10/costs/radeon-audit.log) and [bytes](../data/vrx-10/costs/radeon.bin.xz) | [262,144](../data/vrx-10/costs/radeon.csv.gz) | [256 runs](../data/vrx-10/costs/radeon-time.log) |

[Run log](../data/vrx-10/costs/checks/time.log) ·
[Restored frame digests](../data/vrx-10/costs/checks/frames.sha256) ·
[Verification](../data/vrx-10/costs/checks/verification.log).
