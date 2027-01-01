# 9A.3 Check whether shared costs change admission

[Benchmark index](../benchmarks.md) · [Request contract and reproduction](../../benchmarks/vrx/gpu/admission/README.md) ·
[Evidence](../data/vrx-9a/admission/) · [GPU-bound frame scheduling](../../TODO.md#gpu-bound-frame-scheduling)

**Counting shared prerequisites once changed no selected view in 288
paired replays.** Of [72 cases](../data/vrx-9a/admission/decision.csv),
68 gave stable identical decisions. Four heavy SDL 4K cases at 8.33 ms
selected just the required view but could not establish whether that
view fit. The [private display repeat](#private-display-control) reproduced
the disagreement on the same shared GPU. Keep 9A.3 open. This trace
cannot distinguish the estimates for a policy comparison.

## What is actually optional

Start with the union of the producers of **required versions and
effects**. Subtract that union from each optional request's dependencies.
Only a version still present in multiple requests can produce a duplicate
charge. Two consumers of a mandatory producer have zero incremental
producer cost. Two versions of the same operation are distinct work.

The original [six-view plan](../../benchmarks/vrx/gpu/bottleneck/plan.h)
exports six stored colors and roots every overflow. It has **no optional
work**. Even deleting all secondary exports would leave every declared
prefix live. [Logical expansion](../../vendor/vrx/src/rendering/recording/logical.c)
rejects a missing overflow root in *any* choice. Emptying a draw list
also preserves its [plan reads](../../vendor/vrx/README.md#reusable-execution-plans).
Counting a whole generation phase per draw would charge required work
repeatedly. Switching from two to six readers also changes the frustum
and [submitted instances](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/bottleneck.md#scene-and-observations).

The separate trace uses the [application's permission to skip an
expiring contribution](../architecture.md#target-temporal-scheduling).
View 0 is mandatory. The five other requests descend in priority by ID.
A reader accepts only this frame's source. If refused, its output expires
and no one samples it. Each step requests all six again. No client
requires independent telemetry for an unrequested frustum. If it did,
that frustum would stay in the required set. No retained image, delayed
update or occlusion history participates.

| Input or effect | Required with view 0 alone | Additional work as requests enter |
|---|---|---|
| Terrain, two shadow maps, lighting, configured filter, full expansion | All of it. Geometry and albedo stay resident. | None. The filter setting is fixed within the workload. |
| Single enclosing frustum | One 80×44 classification and scatter, guarded command, records and flag | Every additional draw reuses the mandatory result, including all 7,040 instances. |
| Three tight frusta | First 64×36 frustum and flag. View 1 shares it. | View 2 first requires frustum 1, view 4 frustum 2. Views 3 and 5 share respectively. Each draw uses 4,608 instances. |
| Colors | Main clear, draw, store and export | An independent half-width, half-height export per admitted reader. No composite or presentation. |

The [benchmark](../../benchmarks/vrx/gpu/admission/profile.h) builds a
distinct definition for each prefix of the priority list. Every declared
frustum uploads 112 B, classifies 16,384 candidates, sums preceding
blocks, scatters one command with a guarded prefix and publishes one
overflow word. This [single-command strategy](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md#selected-controls)
has one instance count and one flag per producer. The two counts and
two flags of compact runs belong to a different workload. Keep each
command, records, flag, table and camera from the same source. The CPU
always prepares all cameras. Dropping later branches leaves earlier
IDs, input offsets, ranges and render order intact.

Keep storage for every potential producer in each of three fenced slots.
A cheaper plan creates no entitlement to overwrite another slot's
inputs. Rebind in the retired slot, regenerate its candidate table and
submit fresh commands. Read published exports only after successful
completion and before that slot's next begin. No transient output key
extends this lifetime. Audits check the flag and all five argument words
even when the only obligation for that frustum is the flag.

## Pricing one additional frustum

For each tight layout add just the next flag obligation to the plan with
two or four views. This adds the complete producer and no render work.
Keep colors, other producers and camera inputs matched. One merged
transfer grows by 112 B, two dispatches and their dependencies become
live. Subtract the ordinary plan's median GPU start-to-first-render time
from the extra branch's median in the same process. This difference
prices the branch in its actual context including transfers and
transitions. No absolute pre-render total enters a request price.
Compare first-dispatch-to-render and whole command-buffer differences
separately. The latter include the much larger unchanged raster work.

Let `T(n)` be the measured price of n exports and `P(j)` the paired
increment for optional producer j. Fit the private part of reader i
by differencing `T(i+1) − T(i)` and subtracting the new producer price
if it first becomes live at i. This conditions private costs on the
given priority order and retains the observed cost of interactions.
It makes no prediction about arbitrary subsets. The two totals differ
by exactly the duplicated charges.

| Exports in priority order | Charge each producer once | Charge each optional reader independently, tight layout |
|---|---|---|
| 1 to 3 | T(n) | T(n) |
| 4 or 5 | T(n) | T(n) + P(1) |
| 6 | T(6) | T(6) + P(1) + P(2) |

For the enclosing frustum both estimates are T(n) everywhere. Prices
are frozen for the 11-step cycle. The [replay](../../benchmarks/vrx/gpu/admission/decide.py)
tests each next job until the first refusal, keeping the main view even
if it alone overruns. Every admitted prefix has its own measured execution.
No duplicate dispatch is issued. Changing a bill never changes the
underlying request. This checks an admission premise, without comparing
policies or measuring delivery after selection.

## Measurement boundaries

2026-12-31, `work-model` starting at `786d840`, unchanged `cc82332`
renderer and Vulkan timing layer sources. Linux 7.3.0-27-generic, Ryzen
7 7800X3D, CPUs 4–7, RTX 5080, NVIDIA 620.85.02, Vulkan 1.4.357, SDL
3.5.0 on X11, GCC 15.3 GNU C11 `-O3` with assertions and shaderc 2026.3.
One worker and one queue. No isolated desktop or locked clocks. Other
graphical applications were active. The synthetic fragment shaders,
resolutions, reader layouts, post settings and dense CPU control are
from [9A.1](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/bottleneck.md#timing-boundaries).

- Use four fresh pairs per workload. Traverse the plans ascending,
  descending, descending, ascending. Alternate which process enables
  the layer. Warm 11 frames after each change and price the next 22.
  Drain once per process. The repeats are processes. Frames sharing
  slots and queue state are correlated.
- Test the same 8.33 and 16.67 ms limits separately on command-buffer
  duration and active host elapsed time, using window medians.
  Host work starts before preparation and ends after submit, deducting
  the slot fence wait. It includes digests, validation and any stalls
  inside submit. Neither clock measures request latency. The two can
  overlap. No per-sample retuning or sum of host and GPU costs.
- Measure host start spacing and active work both with and without
  the entire Vulkan layer. Retain the same binary and host clocks.
  The paired difference includes ordinary run variation. Frame spacing
  includes queue and host effects and tests the decision's sensitivity
  to observation. It cannot isolate individual timestamp instructions.
- Apply the [fixed decision rule](../../benchmarks/vrx/gpu/admission/README.md#measurement-and-decision-rule)
  to both estimates. Preserve signed producer differences, floor prices
  at zero and widen the observed interval at both ends by the larger
  unchanged range. Include both layer settings for host bounds. Test
  the extremes of prefix medians and separately the extremes of frame
  spacing. Require agreement across all repeats and bounds. These
  are empirical sensitivity limits on this trace, without a statistical
  coverage guarantee.

## Marginal cost and precision

Across 288 timing processes the [1,024 paired windows](../data/vrx-9a/admission/windows.csv.gz)
include 45,056 measured frames and 22,528 warm frames. Each row below
summarizes eight [increment estimates](../data/vrx-9a/admission/producers.csv)
in µs, two frusta × two filter settings × two shader costs. The price
range spans medians of four paired differences. Noise gives the largest
unchanged range in either matched plan. The last column counts estimates
where even the smallest increase exceeded that noise for the **whole**
command buffer, a separate, less precise timing boundary.

| Tight layout | GPU branch price | Maximum noise before rendering | Widened price limits | Whole-buffer separation |
|---|---:|---:|---:|---:|
| 1440p SDL | 7.79–8.82 | 1.79 | 5.55–11.34 | 2/8 |
| 1440p native | 8.12–8.58 | 2.58 | 5.60–12.18 | 2/8 |
| 4K SDL | 7.62–8.90 | 3.46 | 4.10–16.22 | 3/8 |
| 4K native | 8.17–8.76 | 1.44 | 6.16–10.62 | 3/8 |

All 32 paired GPU increments cleared unchanged variation before
rendering. Measuring from the first dispatch instead gave 7.56–9.06 µs
and the same 32 passes. These are differences between plans. Neither
clock isolates a shader from synchronization. At whole-buffer scope
only 10/32 passed, with signed paired differences from −575 to +314 µs.
Only 6/32 passed for frame spacing with the layer off. There is
insufficient precision to claim that saving one dispatch chain would
deliver its measured price in frame time.

Active host differences were also imprecise. All 32 host price envelopes
included zero. Their upper ends reached 84 µs. Including both layouts,
both prices and the dense 360p controls, even the highest six-view
host estimate stayed below 2.35 ms. The two optional producers in the
CPU controls cost 8.06–8.36 µs each on the GPU by median paired change.

### Observation cost

[Unchanged ranges](../data/vrx-9a/admission/variation.csv) and observation
deltas in µs. Each row includes 56 distinct plans and settings, each with
four pairs. Range columns give the median and maximum within-setting
range. The last two columns give median timing enabled minus disabled
across those 224 paired windows.

| Workload | GPU duration range | Bare spacing range | Active host delta | Frame spacing delta |
|---|---:|---:|---:|---:|
| 1440p SDL | 21.5 / 496 | 28.6 / 405 | +3.31 | +1.49 |
| 1440p native | 23.6 / 387 | 21.1 / 424 | +2.78 | +2.05 |
| 4K SDL | 32.9 / 629 | 42.7 / 592 | +2.95 | +2.22 |
| 4K native | 27.1 / 276 | 23.8 / 517 | +3.60 | +1.79 |

Each high-resolution workload has two filter settings × two
shader costs × (eight tight plans + six wide plans). The paired spacing
deltas span −479 to +589 µs. A global overhead correction would hide
this variation. Keep both observations in the sensitivity check.

## Admission results

Use the [same requests](../data/vrx-9a/admission/requests.csv) for
both [price replays](../data/vrx-9a/admission/choices.csv.gz). Each cell
gives the number of views starting with ID 0. Both estimates agreed
for every repeat, each filter setting and both layouts, including the
sensitivity endpoints. Uncertainty concerns the mandatory budget
margin across different timing boundaries.

| Workload | 8.33 ms SDL | 8.33 ms native | 16.67 ms SDL | 16.67 ms native |
|---|---:|---:|---:|---:|
| 360p, either shader | 6 | 6 | 6 | 6 |
| 1440p or 4K, light | 6 | 6 | 6 | 6 |
| 1440p, heavy | 5 | 5 | 6 | 6 |
| 4K, heavy | 1, fit uncertain | 1, overrun | 4 | 4 |

For the 32 cases with the enclosing frustum the accounting is identical
by construction. In the 40 tight-layout cases the six-view total can
differ by at most 27.41 µs on the GPU across all widened bounds.
At high demand some choices already stop before a duplicate charge.
All light and all CPU controls retained at least 5.98 ms at the tighter
budget. Heavy 1440p retained at least 7.19 ms at 16.67 ms.

Two budget and workload combinations rejected work after sharing an optional producer.
Use heavy shading and the tight layout. All margins in µs. The middle
columns give median-price headroom for the chosen prefix and the next
one, independent / once. The last column is the smallest selected
margin across both estimates, repeats, price bounds and cadence tests.

| Target and budget | Filter | Views | Selected | Next | Smallest |
|---|---|---:|---:|---:|---:|
| 1440p SDL, 8.33 ms | Off | 5 | 474.7 / 482.9 | −663.4 / −647.2 | 83.9 |
| 1440p SDL, 8.33 ms | On | 5 | 256.4 / 264.7 | −550.7 / −533.7 | 191.9 |
| 1440p native, 8.33 ms | Off | 5 | 356.3 / 364.9 | −1015.6 / −998.5 | 40.3 |
| 1440p native, 8.33 ms | On | 5 | 193.4 / 201.7 | −1049.4 / −1033.0 | 53.2 |
| 4K SDL, 16.67 ms | Off | 4 | 958.0 / 966.8 | −1319.8 / −1311.0 | 874.0 |
| 4K SDL, 16.67 ms | On | 4 | 1011.9 / 1020.0 | −1276.0 / −1268.0 | 909.0 |
| 4K native, 16.67 ms | Off | 4 | 945.6 / 953.7 | −1354.2 / −1346.0 | 900.5 |
| 4K native, 16.67 ms | On | 4 | 976.5 / 984.6 | −1283.8 / −1275.6 | 911.0 |

## Unresolved mandatory cost

At 8.33 ms the first optional draw on heavy SDL 4K already puts the
frame at least 2.20 ms over budget. **No optional sharing can change
this refusal.** The unresolved question is whether the main view alone
fits. The four-repeat ranges below use ms. A warm frame supplies the
first predecessor on both clocks.

| Readers | Filter | Command buffer P50 | GPU completion spacing P50 | Host spacing P50, layer off |
|---:|---|---:|---:|---:|
| 2 | Off | 8.274–8.322 | 8.620–8.887 | 8.586–8.884 |
| 2 | On | 8.267–8.323 | 8.273–8.846 | 8.326–8.732 |
| 6 | Off | 8.279–8.323 | 8.588–8.914 | 8.526–8.621 |
| 6 | On | 8.278–8.325 | 8.545–8.832 | 8.536–8.820 |

All 16 GPU duration medians fit by 4.8–62.6 µs. Completion spacing
exceeded the budget in 14 of those windows and host spacing without
the layer exceeded it in 15. Native Vulkan's main view was over
budget throughout the sensitivity test, by at least 38 µs.

Compare individual consecutive bottom stamps with each corresponding
top-to-bottom duration. In 176 of 352 SDL observations the duration fit
while completion spacing exceeded 8.33 ms. The difference between these
intervals is the time from the previous bottom stamp to the next top
stamp. It ranged from 4.8 to 654 µs on SDL and 5.7 to 15.3 µs on native.
The boundary difference is observable. These timestamps cannot identify
the cause of a gap. Median spacing minus median duration would lose the
pairing. This is separate from the [9A.2 retirement bound](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md#implications-for-scheduling).

### Checking the internal timestamps

The whole-layer comparison has no device clock in its uninstrumented
arm. For the four disputed cases make a separate [paired check](../../benchmarks/vrx/gpu/admission/boundary.py)
with the byte-identical executable. Keep top and bottom stamps, native
pass, copy and draw counting. Remove the dispatch hook and the two
internal markers by compiling the same layer source without the split
and visibility options. Alternate order within the same four traversals.
Keep both raw series. This diagnostic cannot replace the original
admission check.

In the [16 fresh pairs](../data/vrx-9a/admission/boundary.csv), four
minus two markers changed GPU duration medians by −5.14 to +3.94 µs
with a median of +0.17 µs. Completion spacing changes ran from −245
to +279 µs. Removing the internal markers left all 16 duration medians
under 8.33 ms and all 16 completion spacing medians above it. The
additional markers do not explain the disagreement. This check also
removes dispatch counting, so it cannot price a timestamp instruction
in isolation. See the [recalculation](../data/vrx-9a/admission/checks/diagnostic.log).

## Private display control

**Changing X servers did not remove the gaps.** On 2026-12-31, starting
at `e2190cd`, we repeated just the four disputed cases with the
[same hardware and build](#measurement-boundaries). No change to
requests, declared effects, shaders, producer, queue or timing layer.
The [offscreen path](../../vendor/vrx/src/rendering/backend/sdlgpu/submit.c)
skips swapchain acquisition. SDL claimed its hidden window on either
the desktop X server or a fresh Xvfb server. The exported main image
remained 3840×2160 on both. We reversed display order halfway through
the [four pairs](../data/vrx-9a/display/checks/time.log), balancing
traversal and layer order. Compare within each setting.

The [connector inventory](../data/vrx-9a/display/checks/topology.log)
shows both physical displays on the only RTX 5080. The desktop remained
active throughout [device sampling](../data/vrx-9a/display/time-gpu.csv).
[Process samples](../data/vrx-9a/display/time-clients.csv) showed positive
SM utilization by another client in 49/107 observations containing the
desktop probe and 42/104 containing the private probe. That covered
27/32 processes on **each** display. A missing reading cannot establish
idleness. Both observers ran outside CPUs 4–7 on both arms. One-second
sampling cannot locate competing work inside any particular gap. The
original run had only device snapshots before and after timing.

### What crossed the budget

Each cell spans four [main-view window medians](../data/vrx-9a/display/main.csv)
in ms. GPU observations use the four-stamp layer. Host spacing is between
frame starts, including slot waits. The two host columns keep both arms.

| X server | Readers | Filter | GPU duration | Completion spacing | Host spacing, on | Host spacing, off |
|---|---:|---|---:|---:|---:|---:|
| Desktop | 2 | Off | 8.234–8.321 | 8.484–8.853 | 8.486–8.935 | 8.397–8.926 |
| Desktop | 2 | On | 8.280–8.324 | 8.604–8.630 | 8.582–8.879 | 8.616–8.893 |
| Desktop | 6 | Off | 8.279–8.335 | 8.566–8.856 | 8.573–8.870 | 8.549–8.630 |
| Desktop | 6 | On | 8.281–8.327 | 8.606–8.870 | 8.568–8.864 | 8.801–8.880 |
| Private | 2 | Off | 8.271–8.323 | 8.562–8.955 | 8.542–8.890 | 8.567–8.645 |
| Private | 2 | On | 8.280–8.322 | 8.339–8.853 | 8.353–8.878 | 8.578–8.875 |
| Private | 6 | Off | 8.280–8.324 | 8.539–8.610 | 8.354–8.611 | 8.575–8.607 |
| Private | 6 | On | 8.282–8.325 | 8.397–8.859 | 8.363–8.861 | 8.558–8.858 |

All 16 private GPU medians fit by 4.5–58.8 µs. On the desktop one
six-reader unfiltered repeat exceeded budget by 5.2 µs. Active host
medians stayed below 126 µs. All 32 GPU completion spacing medians and all
64 host spacing medians exceeded budget. The [paired display changes](../data/vrx-9a/display/comparison.csv)
in completion spacing ranged from −291 to +313 µs. Only six readers
without filtering improved in all four pairs. Its smallest improvement
of 27 µs fell inside the 290 µs unchanged range.

The [original replay](../../benchmarks/vrx/gpu/admission/decide.py)
uses duration and active host cost, then separately tests the extremes
of host spacing. Completion spacing remains diagnostic. Both estimates
kept view 0 alone in all [144 fresh selections](../data/vrx-9a/display/choices.csv)
including the median and sensitivity bounds. Even the cheapest two-view
candidate exceeded budget by 2.22 ms. The mandatory overrun changed
within every [case on each display](../data/vrx-9a/display/decision.csv).
The 68 original stable cases stand.

### Locating the gap

In the [desktop](../data/vrx-9a/display/desktop/time.log.gz) and
[private](../data/vrx-9a/display/private/time.log.gz) repeats respectively,
177 and 192 of 352 measured main frames fit by duration and missed by
completion spacing, versus 176 originally. The gap reached 666 and
673 µs. It lies between the previous bottom and the current top.
The [layer](../../benchmarks/support/gpu/vrx_gpu_time.c) records a
query reset before the top and reports only render buffers. This
interval need not be GPU idle time.

The gaps often alternate. For each frame of the second measured
cycle compare the gap with earlier gaps. On the private display
the median absolute change was **573 µs one frame back and 4.9 µs
two frames back**, taking medians within each window then across
16 windows. Returning to the same slot (three frames) gave 571 µs
and to the same scene step (eleven) 541 µs. This exploratory check
suggests that neither slot nor scene identity alone explains the
pattern. Eleven long and eleven short gaps can put the window median
between clusters. Keep the original window length and rule.

Late application submission also looks unlikely. At nominal clock
rates, anchor the first GPU top at the earliest possible instant,
entry to the first submit. Accumulate device intervals, then compare
the previous bottom with the current submit return. Across both fresh
primary arms with stamps, submit returned at least 15.18 ms before
that lower bound for every measured main frame. All available
[slot reuse bounds](../../benchmarks/vrx/gpu/admission/display.md#replay-without-a-gpu)
were consistent. This uses elapsed times without calibrated clocks.
It cannot tell when the driver dispatched work or which client ran.

The [separate marker check](../data/vrx-9a/display/checks/boundary.log)
reproduced the split in all 32 four-stamp windows. With two stamps
the duration fit while spacing exceeded budget in 15/16 windows on
the [desktop](../data/vrx-9a/display/desktop/boundary.log.gz) and
14/16 on the [private display](../data/vrx-9a/display/private/boundary.log.gz).
One duration exceeded budget on each display. In one private filtered
two-reader window both medians fit even though eight individual
frames crossed the budget between stamps. Removing the internal
markers did not reliably remove the gaps. Other clients still registered
[activity](../data/vrx-9a/display/boundary-clients.csv) on the
[same device](../data/vrx-9a/display/boundary-gpu.csv).

## Roadmap decision

Keep **9A.3 and 9A open**. There are two separate limits on the next
decision.

1. Require **adapter isolation** for the desktop contention test.
   The private X server still shared the RTX. Repeat these four cases
   with the desktop absent or served by another GPU, verifying client
   activity. This requires a separate session. Persistence of the gaps
   would show that desktop competition is unnecessary. If they disappear,
   restore sharing and repeat before attributing the difference. Keep
   both orders and probe controls. Require agreement on selected work
   and mandatory overrun across repeats and bounds for each case.
2. Keep [policy comparisons](../../TODO.md#gpu-bound-frame-scheduling)
   blocked. The main view cannot benefit from sharing with optional
   readers. Even if its mandatory margin is resolved, the existing
   trace gives no accounting contrast. A new application trace would
   have to request genuinely optional shared work whose repeated price
   changes a feasible choice beyond variation at a fixed budget.
   Retaining this trace as a negative control limits extrapolation
   but avoids attributing ordinary variation to scheduling, as in
   [8C](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/temporal.md#decision). Do not choose a budget from an observed
   sample or increase the producer's cost to force separation.

## Reproduction and verification

Follow the [collection and replay commands](../../benchmarks/vrx/gpu/admission/README.md#reproduction).
The [build](../data/vrx-9a/admission/checks/build.log) and [checks](../data/vrx-9a/admission/checks/controls.log)
cover the pinned sources, shader hashes, original readers, C format
and tooling. [Source hashes](../data/vrx-9a/admission/checks/protocol.sha256)
identify the primary collection and decision code before timing.
[Device snapshots](../data/vrx-9a/admission/checks/device.log) bracket
the primary timing processes only.

- The [36 audits](../data/vrx-9a/admission/audit.log.gz) checked
  8,448 frames and 28,908 complete images against the CPU. All defined
  projected observations matched both archived controls. Generation
  numbers change with the additional plan revisions. Compare the
  timed commands against their corresponding new audit, including
  order and slot. The [original single-plan checks](../data/vrx-9a/admission/checks/smoke.log)
  also reproduced all 154 historical command digests on 360p for both
  scans on each backend. The preflight and pilot logs are separate.
- The [primary raw timing](../data/vrx-9a/admission/time.log.gz)
  preserves host frame phases and process totals including drain.
  The layer adds GPU timestamps, transfers, dispatches, passes and
  indirect calls. The [independent calculation](../data/vrx-9a/admission/checks/independent.log)
  reproduced 576 selections and 6,912 per-axis margins. The [six tests](../data/vrx-9a/admission/checks/tests.log)
  include missing, extra and corrupted observations, equality, ordering,
  zero and unresolved increments.
- For the [additional raw diagnostic](../data/vrx-9a/admission/boundary.log.gz)
  run the following after collection in the same shell. Omit the
  collection line when verifying only the archive. The
  [paired build hashes](../data/vrx-9a/admission/checks/boundary.log)
  distinguish the layers.

```bash
record_admission_check boundary taskset -c 4-7 python3 -B "$a/boundary.py" "$o/data" --build "$o/build"
python3 -B benchmarks/vrx/gpu/admission/boundary.py docs/data/vrx-9a/admission
```

[Check statuses](../data/vrx-9a/admission/checks/status.txt) and
[archive verification](../data/vrx-9a/admission/checks/verification.log)
cover the retained run. The first diagnostic type check reused the name
of a timestamp list for a scalar. Renaming that local variable passed
strict checking without changing measurements. The original 9A.1 and
9A.2 series remain intact. There is no matched Milestone 1 admission
control. This benchmark changes no renderer implementation, public
header, shader, work compiler or production selection. Shared renderer
closure checks remain due at the parent milestone.

### Display repeat verification

Follow the [display protocol](../../benchmarks/vrx/gpu/admission/display.md#reproduction).
The [original replay](../data/vrx-9a/display/checks/controls.log)
reproduced the 72 decisions, 576 repeat selections, 6,912 margins and
the marker diagnostic before timing. The [first rebuild](../data/vrx-9a/display/checks/build-compare.log)
embedded a different temporary directory in assertion messages. Mapping
that path in GCC reproduced the [original binary, layer and shader hashes](../data/vrx-9a/display/checks/pinned.log).
Only matching binaries ran. The [Xvfb preflight](../data/vrx-9a/display/checks/xvfb-preflight.log.gz)
is excluded. A [type check](../data/vrx-9a/display/checks/pre-types.log)
after the audit prompted an explicit boolean conversion of the display
environment check before timing.

The [desktop](../data/vrx-9a/display/desktop/audit.log.gz) and
[private](../data/vrx-9a/display/private/audit.log.gz) audits matched
the original observations byte for byte, including commands in both
orders. The CPU oracle checked 3,696 frames and 12,672 images in all.
The [primary series](../data/vrx-9a/display/windows.csv) covers 224
paired plan windows. Each of the two timing series used 64 fresh
processes, 4,928 warm frames and 9,856 measured frames across all
plans. The main view contributes 352 measured frames per display and
instrument setting in each series. Validation and readback ran only
in the audits.

The [initial monitor script](../data/vrx-9a/display/extra-polling/checks/initial.sha256)
stopped `stdbuf` but its two NVIDIA samplers outlived the primary
series. The primary trials had one monitor pair throughout. Split
off the continuing samples after 19:23:00 local time, before the next
series. The first marker diagnostic therefore had two pairs. Keep
[that run and both polling streams](../data/vrx-9a/display/extra-polling/)
separate and exclude them from comparisons. The [cleanup change](../data/vrx-9a/display/extra-polling/checks/cleanup.diff)
gives each observer its own process group and verifies termination.
After a [cleanup test](../data/vrx-9a/display/checks/observer-test.log)
we repeated the entire marker diagnostic with [one pair](../data/vrx-9a/display/checks/protocol.sha256)
and identical probe hashes.

See the [recalculation](../data/vrx-9a/display/checks/report.log),
[tests](../data/vrx-9a/display/checks/tests.log),
[exit statuses](../data/vrx-9a/display/checks/status.txt) and
[archive checks](../data/vrx-9a/display/checks/verification.log).
Only the benchmark tools and documentation changed. The original
9A.1, 9A.2 and 9A.3 snapshots and decision code are unchanged.
