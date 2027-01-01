# 9.5 Multi-draw indirect, GPU counts and occlusion

Measured 2026-12-30 on `milestone-9` against `d729bb7`.
[Contract](../../vendor/vrx/README.md#compatible-indexed-runs) ·
[Samples](../data/vrx-9/runs/) · [Reproduction](#reproduction)

## What can share a call

A visibility producer knows which objects can share the same pipeline,
descriptors, vertex and index slices, instance storage, order and effect.
VRX cannot infer that from adjacent indirect packets. An application
therefore declares a bounded run inside one ordered draw. A command
selects a submesh of a packed index array and the first record of its
own contiguous instance range. Absolute mesh indices remove the need
for a base vertex adjustment. The shader uses InstanceIndex plus the
pushed record base. A record carries the object address, sequence and
stable per-view rank. For the packed comparison the shader adds the
sequence and local ID. CPU batches advance the sequence at each
new batch and restart local IDs. GPU runs keep a single view sequence
and advance local IDs across batches. The resulting ID and selected
object agree. An application observing the two fields separately must
preserve that convention when changing strategies. DrawIndex would change between individual and
grouped calls. Independent bindings, strict effects and incompatible
ID conventions require separate draws.

The [logical declaration](../../vendor/vrx/include/vrx/vrx_logical.h)
keeps the existing single-command form. A run uses the first two
words of the argument buffer for command and instance counts. Either
can saturate independently. Two more words in a readback root report
overflow separately. One complete indirect dependency covers the count
and argument fetches. The [producer](../../vendor/vrx/tests/runs.comp)
writes every slot, including zeros after the compact prefix. A truncated
command list can leave a valid but undrawn record suffix. Old records
above the instance count must remain inaccessible.

[Workers](../../vendor/vrx/src/rendering/recording/declarations.c) store the mode in
existing packet flags. A [frozen indirect selection](../../vendor/vrx/src/rendering/resources/upload.h)
uses the CPU source field for the device mode. The full byte range
determines the command capacity. Only runs emit the new 32 B T2
instruction. [Validation](../../vendor/vrx/src/rendering/backend/validate.c)
checks actual commands against independent selections before unmap.
The shader owns the generated values. Inspect them after completion,
outside the performance windows. Direct draws keep their original
record validation and need no run allocation.

### Capability boundary

| Path | Enabled operation on this system | Limit per call |
|---|---|---:|
| Owned Vulkan 1.3 and direct Vulkan | First instance, individual, fixed, counted | 4,294,967,295 advertised |
| SDL GPU Vulkan | First instance, individual and fixed | 65,535 in VRX |
| Borrowed native device without enabled feature information | Original zero-base single | 1 |

[Device creation](../../vendor/vrx/src/rendering/backend/vulkan/device.c) queries
and enables the optional Vulkan features. The [timing layer](../../benchmarks/support/gpu/vrx_gpu_time.c)
records the physical limit and enabled device bits. SDL GPU has no
count-buffer draw. Its Vulkan implementation can expand a fixed call
if multi-draw is missing. Require an explicit first-instance guarantee
from SDL borrowers. The measurements require native multi-draw for
both paths. Other SDL drivers remain outside this run contract.
See [API references](../research.md#gpu-generated-work).

A 20-byte stride plus an eight-byte header cannot reach the advertised
native maximum in a VRX 32-bit byte range. Never allocate or claim to
have executed that maximum. The boundary fixture uses 65,535 command
slots and 65,535 records with 65,536 inputs, two views and three slots.
Full, empty, 32,000 and overflowing populations occupy three successive
frames each. Fixed mode has one slot request per candidate even if
empty. Counted mode requests only occupied batches. VRX also reuses
the first view's allocations for the second view in the same frame.

## Correctness and lifetime

The [image suite](../../vendor/vrx/tests/support/visibility_images.h)
checks the dependency reasons and stage masks for compute to indirect
and vertex reads, both reads before overwrite, and two writers.
[Vulkan](../../vendor/vrx/src/rendering/backend/vulkan/compute.c) orders writes
and subsequent fetches in both directions. SDL GPU ends passes and
binds without cycling. The overwrite case preserves the first view's
pixels and its separate flags. The [buffer oracle](../../vendor/vrx/tests/support/visibility.h)
reconstructs the full rank mask, per-block totals, both header words,
all argument words, flags and every initialized record still live.

Three command slots of width 64 and 131 record slots test independent
overflow. In counted mode 180 selected candidates use three commands,
197 use four and a shifted interval of 131 starting at 63 uses four.
The shifted interval draws 129 after truncation. An empty update follows.
Every slot sees each state. A later direct draw must replace a particular
pixel. Adding another draw to the isolated effect must fail. This covers
ordered attachment writes and declared effects. Render shader storage
writes remain unsupported.

The suite corrupts the opcode, argument binding, argument and count
offsets, capacity, stride, mode, dispatch ranges, record binding and
base. It reduces limits and disables features before submission.
It retries sealed compilation after release, fails a fence wait, then
checks stale handles and pool retirement as three slots complete.
Linked allocation calls are trapped during worker recording.

## Workloads and attribution

The [runner](../../benchmarks/vrx/gpu/driven/runs.py) uses two independent
views of 10,000 candidates on a 256 × 256 RGBA8 diagnostic target.
Full uploads cost 1,280,224 B per frame. GPU cases keep one plan and
two ordered render groups across changes to both views. The
[direct Vulkan recorder](../../benchmarks/vrx/gpu/driven/direct_runs.h)
shares device setup, allocator, graphics pipeline, assets and target.
It creates its own compute pipelines and descriptors, records barriers,
copies, dispatches and draws itself and submits with its own fences.
It uses no VRX plan or frame submission. Its initialized descriptors
and shared setup limit comparisons of cold cost.

| Scene | Geometry and visibility | Slots per view |
|---|---|---:|
| 3 / 4 / 5 | 125 meshes, batches of eight, 1,248 visible in 1,248 / 624 / 156 batches | 1,250 |
| 6 | One mesh, 1,248 visible, same partition as 3 or one instanced command | 1,250 or 1 |
| 7 | 10,000 distinct triangles, 1,248 visible | 10,000 |
| 8 / 9 | Mixed / unique, [populated sequence](visibility.md#matched-workloads) with 10,000 record capacity | 1,250 / 10,000 |
| 10–13 | Separate camera and occluder sweep with one mesh | 1 |

Scenes 3–5 change which candidates pass the frustum. Empty fractions
are 0.16%, 50.08% and 87.52%. Compare within each scene. The number
of useful triangles stays fixed across that sweep, while the number
of nonempty batches and the distribution of mesh IDs change.
Scenes 6, 8 and 9 include a direct draw per object (0), instanced
draws (1) and CPU-generated individual indirect draws (2). CPU cases
upload an additional 16 B per visible record and strategy 2 adds 20 B
per command. Scene 6 also uses the original GPU single (3).
CPU cases use frame-local graphs. Changes between CPU and GPU therefore
include planning, packing and table validation.

| Strategy | Generation | Calls per frame | Commands fetched |
|---|---|---:|---|
| 4 individual | Fixed positions | Twice the slot count | All slots |
| 5 grouped | Same as 4 | 2 | All slots |
| 8 compact with padding | Stable command scan and zero tail | 2 | All slots |
| 6 GPU count | Same as 8 | 2 | Occupied batches |

Compare 4 to 5 to isolate grouping, 5 to 8 for compaction including
changed command placement, and 8 to 6 for consuming a device count.
The two-view GPU work always includes four dispatches. Each workgroup
scans 128 candidates. Batches divide a block. Stable scatter sums
preceding block totals, still quadratic in block count. The run kernel
uses 1,024 B of shared storage per group. The timed range has 79 blocks
per view. The boundary test exercises 512 without establishing scaling.
Temporal scheduling, bindless resources and meshlets are disabled.

### Current-frame occlusion

The last draw instance is an opaque foreground triangle. Each background
triangle covers one sample. A CPU camera update projects the foreground
and moves the grid by one quarter of the horizontal displacement.
Two views pan independently. Scene 13 cuts through four positions,
including complete removal of the cover. Scenes 10–12 use widths 9,
150 and 384 pixels. Height is 126 pixels. Geometry and cameras match
across the no-culling reference (1), six-plane frustum (3) and frustum
plus coverage (7). Object colors use stable application IDs independent
of compacted rank. Tests retain input order and always keep the cover.

For one known occluder, the [compute test](../../vendor/vrx/tests/visibility.comp)
can reject only boxes strictly inside all three projected edges,
expanding each center by one pixel in both axes. Coordinates are exact
binary fractions. The CPU oracle uses doubled integer coordinates.
A depth prepass, hierarchy or asynchronous queries would introduce a
new producer for a footprint already available exactly in the current
input. Here their storage and generation cost are zero. The measured
cost includes camera parameters, upload, the extra classification work,
scan, barriers and rendering. There is no history to invalidate.
The complete unculled image is the reference at every step including
the cut. This experiment makes no claim about arbitrary occluders,
perspective, temporal reprojection or hierarchical depth.

## Measurement boundaries

Each audit process checks 12 complete frames after drain. The runner
compares image bytes within each scene and saves SHA-256 digests.
Each timing series visits 121 cases forward then backward in fresh
processes. Six startup frames precede 101 continuous frames through
final drain and 101 individually drained frames for nearest-rank
P50/P95/P99. Each window restarts at step zero. No readback is timed.

CSV durations are ns. API 0 / 1 / 2 denotes VRX SDL, VRX Vulkan and
direct Vulkan. `base` includes common device and resource setup.
`setup` includes any plan compilation, allocation and compute setup.
`cold` ends at first submission. `process` is aggregate process CPU
per continuous frame. Other timed stages are frame medians. Preparation
includes any CPU visibility list. Pack includes reservations and copies.
Record includes acquisition and slot waits. Compile includes frame
instantiation, resolution and emission. The instance counter measures
instance processing. Validation and replay are within VRX submit.
Direct Vulkan reports command recording as replay and queue submission
separately. Do not sum overlapping stages or independent percentiles.

Device timestamps span the command buffer. Generation is part of
`pre_ns`, from the first dispatch to the first render pass. The detailed
series splits this interval before dispatch three and after dispatch
four. Classification includes the intervening dependency. Scatter
includes argument and count writes. `sync_ns` also includes the target
transition and command setup before the pass. It cannot isolate barrier
latency alone. Rendering extends through command buffer end. The light
series removes draw interception and the two intermediate timestamps.

Work columns are means. `draws` counts logical draw operations, `calls`
native API calls, `submitted` the command upper bound and `executed`
commands consumed including fixed empty slots. `nonempty` counts useful
draws. The timing layer counts calls and upper bounds. Device counts
and indirect instance totals come from the deterministic trace checked
by the untimed readbacks. No pipeline statistics query is implied.
`peak` is occupied compiler storage. `stream` and `frozen` are retained
command and draw capacities. `scratch` covers device outputs and gaps
per slot. `peak_vk` and `retained` track native device allocations,
including setup, through the end of timing. RSS is process high water.

## Grouping and count results

[Audit](../data/vrx-9/runs/audit-data/samples.log.gz) ·
[Stage counters](../data/vrx-9/runs/runs-data/) ·
[Light](../data/vrx-9/runs/runs-light-data/) ·
[Confirmation](../data/vrx-9/runs/confirm/)

Completed FPS in the first light series, forward / reverse. Each row
holds visibility fixed across strategies. VRX Vulkan results are shown
throughout the empty-batch sweep. Scene 7 has the same empty fraction
as scene 5 and eight times as many slots. The larger gain there
depends on the absolute amount of work removed.

| Scene and path | Individual | Fixed | Compact padded | GPU count |
|---|---:|---:|---:|---:|
| 3 mixed VRX Vulkan | 5289 / 5587 | 8910 / 8870 | 9346 / 8570 | 9265 / 9022 |
| 4 mixed VRX Vulkan | 5378 / 5470 | 10357 / 10312 | 10252 / 9748 | 10408 / 10306 |
| 5 mixed VRX Vulkan | 5666 / 5607 | 10241 / 10317 | 9787 / 9805 | 9919 / 10717 |
| 7 unique VRX SDL | 845 / 902 | 6084 / 5798 | 5764 / 5830 | — |
| 7 unique VRX Vulkan | 983 / 1005 | 6252 / 6378 | 5840 / 5638 | 7865 / 7961 |
| 7 unique direct Vulkan | 1015 / 988 | 6346 / 6332 | 5875 / 5904 | 8380 / 7667 |
| 8 mixed VRX Vulkan | 5507 / 5600 | 9138 / 9749 | 8627 / 9469 | 9155 / 9886 |
| 9 unique VRX Vulkan | 1010 / 1011 | 5529 / 5651 | 5243 / 5256 | 5843 / 5861 |

The original GPU single remains a stronger control when everything
can instance together. In scene 6 it reached 9336 / 9712 on SDL and
10917 / 10111 on VRX Vulkan. Splitting into fixed slots yielded
8777 / 8323 and 9052 / 8890. Direct instancing reached 7860 / 9218
and 9310 / 9689. CPU indirect reached 9406 / 9057 and 9191 / 9367.
Both GPU strategies already use just two API calls in this comparison.

For changing mixed geometry, scene 8 averaged 12,056.60 instances and
1,558.54 occupied commands out of 2,500. Vulkan VRX direct per object,
direct instanced and CPU indirect reached 420 / 418, 2165 / 2218 and
1659 / 1704 FPS. The latter uploaded 1,504,301 B on average. Unique
geometry kept the same populations but required 12,056.60 commands.
Those three rates were 378 / 384, 381 / 384 and 294 / 297. The CPU
indirect upload rose to 1,714,262 B. The GPU count consumes only the
occupied commands while fixed runs consume all 20,000 slots.

### Time and storage

Scene 7 forward light series in µs. CPU is process time per frame.
Latency is serialized P50 / P95 / P99. Other columns are continuous
medians. Record includes slot pressure, which rises as the GPU
becomes the limiting stage.

| Path | CPU | Pack | Record | Compile | Validate | Replay | Generate | Render | GPU | Latency |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| SDL individual | 1183 | 22 | 1 | 2.9 | 0.8 | 700 | 16 | 354 | 427 | 1226 / 1493 / 3227 |
| SDL fixed | 88 | 52 | 82 | 2.5 | 0.7 | 14 | 23 | 70 | 147 | 232 / 245 / 258 |
| Vulkan individual | 1017 | 22 | 1 | 2.9 | 0.8 | 589 | 18 | 344 | 417 | 1096 / 1226 / 2932 |
| Vulkan fixed | 86 | 54 | 75 | 2.6 | 0.7 | 12 | 18 | 71 | 145 | 220 / 248 / 318 |
| Vulkan compact padded | 88 | 55 | 88 | 2.7 | 0.7 | 12 | 30 | 71 | 154 | 230 / 253 / 358 |
| Vulkan counted | 86 | 54 | 43 | 2.4 | 0.6 | 12 | 30 | 25 | 109 | 188 / 223 / 300 |
| Direct Vulkan fixed | 78 | 54 | 84 | — | — | 11 | 20 | 76 | 144 | 209 / 231 / 326 |
| Direct Vulkan counted | 75 | 54 | 51 | — | — | 10 | 34 | 25 | 107 | 172 / 197 / 269 |

In the detailed series the native VRX fixed, padded and counted
classification medians were 9.4, 9.6 and 9.4 µs. Scatter took 4.8,
10.9 and 10.9 µs. The final synchronization intervals were 3.6,
9.8 and 9.6 µs. The last workgroup also zeros the unused command
tail. Timing attributes that cost to generation as a whole. It
does not measure the cost of a single counter write in isolation.
The light run preserves the same 18 to 30 µs generation increase.
Fetching 2,496 commands instead of 20,000 recovered more than that
cost. With 2,500 mixed slots in scene 5, detailed generation stayed
within 17.6–17.9 µs. Render time fell from 12.3 to 7.5 µs for
fixed to counted with no consistent frame gain.

In the first scene 7 light run on VRX Vulkan, plan compilation
took 18–21 µs inside 1.10–1.30 ms of additional setup. The cold
individual frame took 3.28 ms and the three grouped variants took
0.37–0.46 ms. Per-frame preparation took about 0.1 µs. Grouped
resolution and command emission took 0.6–0.7 and 0.2 µs respectively.
The application records two logical draws, four dispatches and two
upload regions. VRX uses 240 B T1, 808 B T2 and 1,290,604 B peak
occupied compiler storage, with 432 B of frozen draw capacity and
a 1,024 B command stream for the reported slot.

Two-view GPU outputs use 400,760 B per slot for the single-command
10k capacity control, 691,392 B for mixed runs and 1,041,392 B for
unique runs. All run variants at a given capacity reserve the same
scratch. Three unique slots retain 3,124,176 B. Native VRX device
allocations peaked and ended at 16,914,480 B in scene 7. Process
RSS fell from 141.3 MB for individual calls to 115.0 MB fixed and
115.4 MB counted. SDL retained 107,896,288 B of Vulkan allocations
and direct Vulkan 24,596,016 B, including its additional recording
resources. The raw series preserve each setup, per-frame breakdown,
capacity and tail.

## Occlusion results

The first light series compared the same GPU single with and without
analytic coverage. Mean instances include the foreground. FPS columns
give forward / reverse orders. Device time in µs is the forward
native VRX median for frustum / coverage.

| Scene | Instances | SDL frustum | SDL coverage | Vulkan frustum | Vulkan coverage | GPU |
|---|---:|---:|---:|---:|---:|---:|
| Low | 19901 → 19637 | 9121 / 9144 | 9090 / 8783 | 10046 / 10042 | 9830 / 9689 | 91.4 / 91.6 |
| Medium | 19901 → 10820 | 8949 / 8870 | 9907 / 9518 | 9656 / 9848 | 10267 / 10475 | 91.9 / 86.3 |
| High | 19901 → 836 | 8616 / 9043 | 8901 / 9072 | 10039 / 9958 | 9983 / 10650 | 90.3 / 82.0 |
| Cut | 18271 → 5518 | 8551 / 8518 | 8801 / 9236 | 9543 / 9867 | 10151 / 10263 | 90.7 / 84.2 |

The high case cut forward Vulkan rendering from 15.4 to 7.1 µs.
Generation remained 17.7 µs. Precomputing the foreground transform
and camera took about 0.1 µs for both paths. Neither needed a new
buffer. Each retained 14,692,704 B of native allocations. The unculled
reference rendered all 20k instances in 78.0 µs total device time.
It uploaded 1,600,224 B and reached 7265 FPS. Device work alone
cannot predict delivery in these small scenes.

Even medium coverage had a forward Vulkan P99 increase from 481
to 852 µs. The cut rose from 337 to 911 µs. Light low coverage
lost throughput in both orders on both paths. Compare the second
series before attributing isolated stalls or small wins to occlusion.

## Repeatability and selection

We repeated both complete timing matrices with the instrumentation
order reversed. Below are medians of **paired ratios** in the two
light series. Each comparison matches scene, API, matrix and order.
Lower time ratios are better.

| Change | FPS | Wins | Process CPU | GPU | Drained P50 | P99 |
|---|---:|---:|---:|---:|---:|---:|
| Fixed / individual, all runs | 1.876 | 84/84 | 0.427 | 0.728 | 0.570 | 0.626 |
| Fixed / GPU single, repeated | 0.880 | 0/8 | 1.000 | 1.158 | 1.094 | 1.274 |
| Counted / fixed, mixed empty sweep | 1.005 | 13/24 | 0.995 | 0.995 | 0.992 | 0.921 |
| Compact padded / fixed, sparse unique Vulkan | 0.931 | 0/8 | 1.019 | 1.062 | 1.045 | 1.077 |
| Counted / compact padded, sparse unique | 1.354 | 8/8 | 0.963 | 0.700 | 0.795 | 0.836 |
| Counted / fixed, sparse unique | 1.253 | 8/8 | 0.973 | 0.743 | 0.834 | 0.892 |
| Counted / fixed, changing unique | 1.057 | 8/8 | 0.971 | 0.916 | 0.945 | 0.961 |
| Coverage / frustum, low | 0.988 | 3/8 | 1.012 | 1.007 | 1.006 | 1.056 |
| Coverage / frustum, medium | 1.068 | 6/8 | 1.008 | 0.935 | 0.976 | 0.964 |
| Coverage / frustum, high | 1.035 | 6/8 | 1.029 | 0.899 | 0.945 | 0.844 |
| Coverage / frustum, cut | 1.052 | 7/8 | 1.011 | 0.919 | 0.978 | 0.955 |

Detailed / light FPS ratios paired by scene, path, order and campaign
had medians of 0.988 for individual, 1.008 fixed, 1.004 compact padded,
1.002 counted and 1.031 coverage. The detailed runs kept all 84 fixed
wins and all eight sparse unique counted wins. Individual ratios were
noisier. The coverage instrumentation ratio ranged from 0.874 to 1.167.
High coverage gained 12.6% median in the detailed series but only
3.5% in the light series. Both show lower GPU time. The P99 outliers
did not repeat consistently. No comparison here removes all stamps.

**Retain fixed grouping for explicitly compatible runs.** Across both
light sweeps it gained 54–620% with identical arguments, and median
process CPU and GPU time both fell. Keep instancing for the repeated
case. Do not generate batches solely to use multi-draw.

**Use device counts selectively on native Vulkan.** Retain counted
unique geometry as an opt-in control. Sparse unique gained 21–32%
against fixed in the two light sweeps. P99 improved in every light
pair with the same allocations. Changing unique gained 4–9% with
lower median GPU time but less reliable P99. Mixed scene 8 gained
1.6% at the light median and lost two of eight detailed pairs. Keep
fixed as its main control. There is no general empty-ratio threshold
and no automatic strategy switch.

**Keep analytic occlusion in the application experiment.** Medium
and high coverage cut device time in all light pairs and improved
drained medians. CPU, completed FPS and tails varied. Low coverage
provided no repeatable benefit. Keep frustum-only as the portable
control. An occluder with more expensive prerequisites must recover
their full cost before adoption.

## Unchanged controls

[Before](../data/vrx-9/runs/before93-light/) ·
[After](../data/vrx-9/runs/after93-light/) ·
[Counted before](../data/vrx-9/runs/before93-time/) ·
[Counted after](../data/vrx-9/runs/after93-time/) ·
[Reference](driven.md#final-indirect-comparison)

The [9.3 workload](../../benchmarks/external/indirect.py) keeps 10k
objects visible. With draw counters disabled the new build achieved
0.797–0.855× the instanced rate on mixed geometry with one CPU indirect
call per batch and 0.713–0.809× on unique geometry. The clean control
ranges were 0.799–0.860 and 0.704–0.811. This includes independent
Vulkan and both VRX backends in both orders. Median current / historical
9.3 throughput across 18 light cases per API was 1.003 direct Vulkan,
1.002 SDL and 1.000 native VRX. Keep host instancing for known repeated
work. One indirect call per visible mesh remains a poor default.

[9.4 before](../data/vrx-9/runs/before94-light/) ·
[After](../data/vrx-9/runs/after94-light/) ·
[Detailed before](../data/vrx-9/runs/before94-counted/) ·
[Detailed after](../data/vrx-9/runs/after94-counted/) ·
[Alternating builds](../data/vrx-9/runs/paired94/)

With [9.4's original 8,192 record bound](visibility.md#results-at-fixed-command-count)
the first light repeat of populated GPU single / CPU indirect reached
1.315 / 1.378× on SDL and 1.320 / 1.326× on Vulkan. The corresponding
sparse rates were 0.898 / 0.977× and 1.051 / 1.001×. Repeating sorted
inputs yielded 1.036 / 1.015× and 1.193 / 1.153×. These are aggregate
differences with plan reuse. The median current / archived 9.4 light
rate across 24 cases was 1.026 on each backend. Before and after hashes
matched on both 9.3 and 9.4 workloads.

Comparing the two separate detailed windows gave a 3–5% median loss
for CPU instanced and CPU indirect on both backends. Results changed
with counter settings. The shader binaries match. A third measurement
[alternated the binaries](../../benchmarks/vrx/gpu/driven/paired_visibility.py)
case by case, reversing binary and probe order in the second pass.
Paired detailed FPS ratios for instanced / CPU indirect became
0.984 / 1.018 SDL and 0.995 / 1.005 Vulkan. The light equivalents
were 0.983 / 0.980 and 0.972 / 1.013. The original size of the
regression did not hold up, but a smaller host cost is repeatable.
Populated instanced validation moved from about 20.2 to 21.9 µs.
In both light binaries the record loop still checks addresses and
all ID fields. GCC changed the logical-mode comparison from a register
to a stack operand in the loop. Code generation is a candidate cause.
These measurements do not isolate that instruction.

### Disabled costs

[Initial pairs](../data/vrx-9/runs/pairs/) · [Second series](../data/vrx-9/runs/recheck/) ·
[Resident controls](../data/vrx-9/runs/repeated/)

Four paired rounds in alternating build order per series with both
counter settings. Medians of eight current / unchanged ratios per row.
The last two columns are ratios of per-window P50 validation and
P99 latency in the second series.

| Direct workload | FPS first | FPS second | Validation | P99 |
|---|---:|---:|---:|---:|
| 10k unique SDL explicit | 0.993 | 1.009 | 1.024 | 0.949 |
| 10k unique SDL fresh | 0.999 | 0.998 | 0.980 | 0.997 |
| 10k unique Vulkan explicit | 1.000 | 0.986 | 0.969 | 0.958 |
| 10k unique Vulkan fresh | 1.012 | 1.013 | 0.945 | 0.987 |
| 50k unique SDL with simulation | 1.021 | 1.008 | 0.914 | 1.005 |
| 50k unique Vulkan with simulation | 1.015 | 1.029 | 0.898 | 1.007 |

Explicit SDL validation rose from 255.3 to 260.5 µs for 10k unique
draws on the repeat. Vulkan validation fell from 268.8 to 259.9 µs
while light replay rose 3.1% and light throughput fell 2.4%.
At 50k and one extra worker, SDL's repeat split into 0.983× with
counters and 1.011× without. GPU ratios stayed near one. These
short comparisons do not resolve [9.4's contention result](visibility.md#direct-rendering-with-compute-disabled).

The additional 10k repeated pairs recorded validation changes from
16.7 to 17.4 µs SDL and 16.7 to 17.3 µs Vulkan. Host FPS ratios
were 0.972 and 1.001, with five and four losses of eight. Latency
P99 ratios reached 1.127 and 1.099. The compiler still inlines
the CPU record check. Both GCC external binaries have two calls
to `vrx_resolve_owner` in `vrx_validate_commands` and no out-of-line
`vrx_instance_range` call. The validation function grew from 8,486
to 8,659 bytes. Inspect with `nm -S` and
`objdump -d --disassemble=vrx_validate_commands` on each `compare`.
The [owner cache](../../vendor/vrx/src/rendering/backend/validate.c) and exact
record checks remain. Layout, driver and CPU placement effects are
still unresolved. Do not treat disabled overhead as zero.

### Standard CPU controls

[Original](../data/vrx-9/runs/control.csv) · [Current](../data/vrx-9/runs/after.csv) ·
[Six alternating pairs](../data/vrx-9/runs/rounds/) · [Placement repeat](../data/vrx-9/runs/pinned/)

All 32 cases matched physical commands, instance counts, transfer,
T1, T2 and peak bytes. The median of per-case median paired CPU time
ratios was 1.000. Across 22 common [M1](../data/vrx-baseline.csv)
cases the current six-run medians gave a median ratio of 0.792.
Validation, transfer and setup changed since M1. Optimized 100k
identical with four workers measured 1.006× against the previous
build. Reference interleaved uploads were slower in all six pairs,
by 4.2% at the median. The median recording time rose 8.6%, with compilation near
parity. That workload records 8,192 writes and no draws.
Starting with the new binary and constraining both to CPUs 4–7 with
`taskset --cpu-list 4-7` reproduced the reference loss in five of six
pairs (median +6.7%, recording +7.4%). Optimized ratios were 0.995
and 0.996 across the two campaigns. The [small-write loop](../../vendor/vrx/tests/support/replay.h)
is unchanged. After normalizing code addresses, disassembly of
`vrx_gring_alloc` matched. Its entry moved by 224 bytes. Separate
code placement and allocation alignment in the existing small-write
investigation. No change to upload semantics is justified.

## Permanent comparisons

[Core](../data/vrx-9/runs/core/) · [Graphs](../data/vrx-9/runs/graphs/) ·
[Threads](../data/vrx-9/runs/threads/) · [Scale](../data/vrx-9/runs/scale/) ·
[Log](../data/vrx-9/runs/permanent.log.gz)

The [integrated protocol](../../benchmarks/external/README.md#integrated-controls)
uses a cold frame, four warm-ups, 101 continuous and 101 individually
drained frames. Use `n * 1e9 / (window_end - window_start)` for completed
host FPS. The CSV's FPS uses inter-completion device intervals. Ratios
below are medians of matched host rates against [9.4](visibility.md#permanent-comparisons)
by workload and order. The windows are historical. Some low priority
builds and separate software or Radeon checks overlapped portions of
the campaign. No second RTX performance workload ran concurrently.
Use the separate direct pairs for disabled costs.

| Group | Matched rows | VRX SDL | VRX Vulkan | SDL | Vulkan | bgfx |
|---|---:|---:|---:|---:|---:|---:|
| Core | 142 | 0.994 | 1.000 | 0.996 | 1.002 | 1.003 |
| Graphs | 226 | 0.992 | 0.996 | — | — | 0.994 |
| Threads | 88 | 1.015 | 0.987 | — | — | 0.987 |
| Scale | 114 | 0.992 | 1.000 | 0.995 | 0.991 | 0.993 |

The million-input grid repeats ten times. bgfx excludes unique at
100k and 1M and mixed at 1M due to its draw limit. At 1M unique,
VRX SDL / Vulkan completed 1.44 / 6.29 FPS, direct SDL / Vulkan
1.65 / 8.60. VRX replay medians were 597–604 / 69 ms. GPU medians
were 58.8 and 21.1 ms on SDL and 19.4 and 19.6 ms on Vulkan. The
first SDL device interval was unusually long even though its host
rate was slightly higher. This is a direct control. No scan or
multi-draw result at 1M is implied.

Host FPS averaged over orders. The 10k resident inputs use 800 kB
of uploads. VRX columns show SDL / native Vulkan. Binning changes
the order of producer inputs. Compare those rows separately.

| Scene | Explicit | Frame-local | Reused plan | Sequential bgfx |
|---|---:|---:|---:|---:|
| Repeated | 7478 / 7748 | 7243 / 7491 | 7318 / 7459 | 7810 |
| Unique | 546 / 694 | 391 / 460 | 396 / 473 | 718 |
| Materials | 2180 / 2414 | 777 / 826 | 889 / 927 | 4173 |
| Producer-binned materials | 4518 / 5254 | 3819 / 4510 | 3876 / 4595 | — |

With competing simulation and 50k unique inputs, VRX SDL / Vulkan
reached 85.1 / 116.6 FPS with the coordinator, 82.3 / 111.5 with one
extra worker and 90.8 / 132.0 with four. Sequential bgfx without a
render thread reached 128.8, 123.7 and 112.5 respectively.

## Verification

[Builds and Flecs](../data/vrx-9/runs/static.log.gz) ·
[Renderer, placements, examples and windows](../data/vrx-9/runs/checks.log.gz) ·
[Boundary cases](../data/vrx-9/runs/limits.log.gz) ·
[Radeon checks](../data/vrx-9/runs/radv_current.log.gz) ·
[Smoke](../data/vrx-9/runs/smoke.log.gz)

The 121 RTX audit cases matched within each scene over all 1,452
frames. The 78 native Radeon cases on Mesa 26.2.4 reproduced the RTX
digests. All performance measurements use RTX. The boundary cases
matched on both VRX paths and direct Vulkan. SDL rejected the counted
request with status 77. Synchronization validation reported no errors.

An [independent pixel-center rasterizer](../../benchmarks/vrx/gpu/driven/test_runs.py)
reconstructs every RGBA byte from geometry, object IDs, order and
cameras. All 11 scene digests agree. Applying the previous step's
coverage mask to the current camera loses 1,006 / 2,005 / 744 / 14,470
red pixels across four steps and two views in scenes 10–13. This
negative control demonstrates that stale foreground coverage would be
observable even though the correct implementation uses no history.

The warnings-as-errors GPU suite passed both compiler and pass policies,
Vulkan recovery, submission mutations and retirement. Both devices
passed all eight placement policies. Bake rebuild, recursive rebuild,
explicit Flecs rebuild and 75 Flecs checks, example smoke tests,
the standard series, a 480,000-pixel comparison and 12 timestamp frames
passed. The separate window tests used Xvfb, JWM and lavapipe. This
does not resolve the [9.4 desktop minimization issue](visibility.md#verification).
All 11 Mermaid diagrams rendered. Doxygen initially rejected two
in-page links. The corrected references, shell syntax, formatting,
standalone GCC and Clang 19 headers, installed headers, module boundaries,
strict Python types, sample mutations and raw replay are covered by
[static checks](../data/vrx-9/runs/verified_static.log.gz) and [reader checks](../data/vrx-9/runs/validate_logs.log.gz).

## Reproduction

Linux x86-64 on a Ryzen 7 7800X3D, NVIDIA GeForce RTX 5080,
620.73.04, SDL 3.5.0 on X11. See the [inventory](../data/vrx-9/runs/inventory.log.gz)
and [shader and build hashes](../data/vrx-9/runs/actualbuild.log.gz).
Use [pinned prerequisites](../../benchmarks/external/README.md)
including absolute BGFX_DIR and FLECS_DIR. Start in the repository
root and run serially. [Visibility builds](../../benchmarks/vrx/gpu/driven/visibility.sh)
use GNU C11, GCC 15.3, `-O3`, assertions and link wrappers. The standard
CPU and library checks use `-O2`.

```bash
set -euo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
out=$(mktemp -d)
src=benchmarks/vrx/gpu/driven
for kind in runs runs-light limit; do
    bash "$src/visibility.sh" "$out/$kind" "--$kind"
done
for kind in audit runs runs-light; do
    bin=$kind
    if test "$kind" = audit; then bin=runs; fi
    python3 -B "$src/runs.py" "$kind" "$out/$bin" "$out/$kind-data"
done
python3 -B "$src/test_runs.py"
for kind in runs-light runs; do
    python3 -B "$src/runs.py" "$kind" "$out/$kind" "$out/confirm-$kind"
done
```

[Reader tests](../../benchmarks/vrx/gpu/driven/test_runs.py) reproduce
all four archived CSVs and check device identity, features, workload,
sample completeness and counter settings. To regenerate one summary
use `python3 -B "$src/runs.py" runs "$out/runs-data/samples.log.gz"`.
Run the boundary suite in the same shell and check the log for
validation diagnostics.

```bash
(
    export VK_LAYER_VALIDATE_SYNC=1
    for api in 0 1 2; do
        for mode in 5 6; do
            file="$out/limit-$api-$mode"
            if test "$api-$mode" = 0-6; then
                rc=0
                "$out/limit/visibility" 0 6 14 "$file" || rc=$?
                test "$rc" = 77
                continue
            fi
            "$out/limit/visibility" "$api" "$mode" 14 "$file"
            cmp "$out/limit-0-5" "$file"
            if test "$api" != 2; then
                "$out/limit/visibility" "$api" "$mode" 15 "$file-overwrite"
                cmp "$file" "$file-overwrite"
            fi
        done
    done
)
```

Recreate controls in a fresh directory. Repeat the
[standard CPU pairs](driven.md#cpu-baselines-and-packet-traversal)
six times alternating order with `previous` and `selected`.
[Shared checks](../../TODO.md#implementation-and-verification-checklist)
also run the standard series with GPU tests.

```bash
mkdir "$out/base"
git archive d729bb7 vendor/vrx benchmarks support/rendering | tar -x -C "$out/base"
for name in previous selected; do
    (
        if test "$name" = previous; then cd "$out/base"; fi
        bash benchmarks/external/build.sh "$out/$name" --vulkan --controls
        for t in audit time light; do
            python3 -B benchmarks/external/indirect.py "$t" "$out/$name" "$out/$name-93-$t"
        done
        for variant in counted light; do
            flags=()
            if test "$variant" = light; then flags=(--light); fi
            bash "$src/visibility.sh" "$out/$name-$variant" "${flags[@]}"
            python3 -B "$src/visibility.py" "$out/$name-$variant" "$out/$name-94-$variant" "${flags[@]}"
        done
    )
done
python3 -B "$src/paired_visibility.py" "$out"
for label in pairs recheck; do
    python3 -B benchmarks/external/paired_tables.py --indirect "$out" "$out/$label" previous selected
done
python3 -B benchmarks/external/paired_tables.py "$out" "$out/repeated" previous selected
for group in core graphs threads scale; do
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" "$out/selected"
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" | cmp - <(zcat -f "$out/$group"/summary.csv*)
done
```

## Independent review of 9.5

**Pass after a contract correction.** On 2026-12-30 the read-only
review of `2996dda` found that the general draw contract and two
header comments still required zero offsets for every indexed draw.
Following that guidance would select the wrong mesh or restart a
run's instance stream. [The corrected contract](../../vendor/vrx/README.md#draw-contract)
at `2ffd8f3` scopes zero offsets to direct and single-command draws.
It also distinguishes CPU record inspection from checking the permitted
ranges for generated records. The packed benchmark compares the
application ID formed by adding sequence and local ID. Shaders that
observe those fields separately require independent equivalence.

| [Original acceptance criterion](https://github.com/KenthJohan/gxplan2/blob/d729bb7/TODO.md#95-multi-draw-indirect-gpu-counts-and-occlusion) | Review evidence |
|---|---|
| Direct Vulkan and both VRX backends at equal visibility | [Direct recording](../../benchmarks/vrx/gpu/driven/direct_runs.h), [native features](../../vendor/vrx/src/rendering/backend/vulkan/device.c), [SDL ceiling](../../vendor/vrx/src/rendering/backend/sdlgpu/submit.c) and [native replay](../../vendor/vrx/src/rendering/backend/vulkan/replay.c). Identical packed records and arguments for grouping alone. Actual fixed and counted API interception agreed with declared work. Counted SDL rejected. |
| Variable counts, two bounds and strict effects | [Output sizes and overflow roots](../../vendor/vrx/src/rendering/recording/logical.c), [shader](../../vendor/vrx/tests/runs.comp), [readbacks](../../vendor/vrx/tests/support/visibility.h) and [adversarial tests](../../vendor/vrx/tests/support/visibility_images.h). Each slot reached independent overflow states and a later empty frame. Every fixed command was initialized. Both views agreed through overwrite at the portable limit. The hardware maximum is unrepresentable here. |
| Submission and lifetime | [Frozen selections](../../vendor/vrx/src/rendering/compiler/instances.c) precede independent [validation](../../vendor/vrx/src/rendering/backend/validate.c). Draw binding, range, stride, mode, capacity, offset and feature mutations failed. [Compute barriers](../../vendor/vrx/src/rendering/backend/vulkan/compute.c) include indirect and vertex-stage readers on the single queue. [Retirement](../../vendor/vrx/src/rendering/backend/submit.c) follows a successful wait. Releasing before retry and a failed wait with outstanding submissions passed again. |
| Conservative occlusion | Every current-frame result matched the unculled image. Independent CPU rasterization matched all scene hashes. The displaced-camera negative control detected stale coverage. No temporal reuse, meshlet or bindless effect entered these comparisons. |

**Fresh checks.** From a clean export of `2996dda` run
`VK_LOADER_DEBUG=layer bash vendor/vrx/tests/run.sh --offscreen`
and the audit and limit commands above. Both pass policies, compiler
modes and Vulkan validation passed. All 121 RTX cases reproduced the
stored image hashes, view counts and slot sequence. The new benchmark
and boundary binaries, layer and shader headers were byte-identical.
Ten additional RADV sequences matched, using strategy 6 for scenes 5,
7 and 9 on APIs 1 and 2, then strategy 7 for scenes 10–13 on API 1.
The review reused implementation evidence for the other Radeon cases,
full shared suite and performance windows.
[Offscreen log](../data/vrx-9/runs/review-offscreen.log.gz) ·
[Fresh builds and audits](../data/vrx-9/runs/review.log.gz)

**Independent recalculation.** A separate parser read the raw lines
without importing the benchmark readers. It checked case permutations,
device identity, enabled features, frame ordinals, counter modes,
dispatches, copies, transfer bytes, calls, command bounds and occupancy
for 201,344 frame records including warm-ups. It inverted the visibility
permutation to recover occupied mixed batches. It recomputed completed
rates and process CPU from the continuous windows, device medians and
drained ranks 51, 96 and 100. The [ratio log](../data/vrx-9/runs/recompute.log.gz)
lists numerator and denominator strategy, scenes, counter setting,
wins, pairs, then median FPS, CPU, GPU and P50/P95/P99 ratios.
The light grouping ratio was 1.8761. Sparse unique counted / fixed
reached 1.2530 with 0.7434× GPU time and 0.8924× P99. Low coverage
won three of eight light pairs. The [control recalculation](../data/vrx-9/runs/checkcontrols.log.gz)
checked the 9.3 and 9.4 comparisons, elapsed windows in all four
permanent groups, paired active and disabled costs and both standard
CPU campaigns. The interleaved ratios were 1.0421 and 1.0667.

After the [header refresh](../data/vrx-9/runs/contract.log.gz), a
[second clean export](../data/vrx-9/runs/reevaluate.log.gz) of
`2ffd8f3` reproduced both recalculations, Doxygen and the archived
reader and raster tests. GCC and Clang preprocessed the same declarations
as before. Renderer sources, tests, benchmark code and data were
unchanged. The rebuilt runner, timing layer and shader headers matched
the first review byte for byte.

**Roadmap verdict.** [9.6](../../TODO-DONE.md#96-integrated-verification-and-strategy-selection)
can start. Isolate absolute command count from occupancy and measure
the host record loop under controlled placement. The 79-block timing
and 512-block correctness test cannot settle large-scene scan choice.
Keep 9A independent of 10 and 11. GPU scheduling still needs a device
bottleneck at production resolutions. Fixed state already delivers
most of the replay reduction in these cases. Dynamic commands must
justify their extra cost at changing bindings. Work expansion needs
a scale-matched compute producer and grouped consumer. None of these
experiments establishes an advantage for dynamic state, bindless
resources, meshlets or Work Graphs.
