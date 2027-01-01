# 9.4 Compute visibility and argument generation

Measured 2026-12-29 on `milestone-9` against `a3c5b97`.
[Contract](../../vendor/vrx/README.md#compute-generated-indexed-draws) ·
[Samples](../data/vrx-9/visibility/) · [Reproduction](#reproduction)

## What one plan guarantees

A [bounded compute output](../../vendor/vrx/include/vrx/vrx_logical.h)
can now put its guard in word one of a five-word indexed command.
The other outputs are a 32-bit overflow flag and a fixed allocation of
16-byte index records. The flag is a root in every projection. Each
[plan](../../vendor/vrx/src/rendering/compiler/execution.c) owns these declarations.
Only the prefix below the clamped count is initialized. A draw must name
the associated whole payload, index count and command. The reader needs
both the complete indirect fetch and the guarded vertex storage read.

[Frame instantiation](../../vendor/vrx/src/rendering/compiler/instantiate.c) binds
the concrete ranges. Geometry, maximum instance count, payload type,
capacity, usages, record alignment and compute pipeline bindings must
fit. [Compilation](../../vendor/vrx/src/rendering/compiler/instances.c) freezes the
selection, physical draw and both output slices. There is no host table
reservation for a generated draw. The
[submission check](../../vendor/vrx/src/rendering/backend/validate.c) compares the
actual dispatch, argument fetch, geometry, payload, effective index
binding, uniform base and ID mode before unmap. Vulkan now binds both
members of the storage pair. Only CPU tables can share a descriptor
by payload alone. Descriptor pools grow with the number of validated
generated bindings per fenced slot. The CPU indirect path still checks
all five mapped words. GPU values are a shader contract. A pipeline
writing an invalid offset or count cannot be verified from host bindings
alone.

The [fixture](../../vendor/vrx/tests/support/visibility.h) uses independently
moving orthographic cameras. Six normalized planes test spheres, including
tangencies. A CPU interval test walks candidates in input order.
The [first dispatch](../../vendor/vrx/tests/visibility.comp) scans
128 flags per block and writes visible ranks and block totals. It also
passes on the absolute payload base and view sequence. The second sums
preceding blocks and scatters the first `min(requested, capacity)` records
in stable order. The last block writes `{3, kept, 0, 0, 0}` and
`requested > capacity` even on empty frames. Each dispatch needs 512 B of
shared memory per workgroup. Summing preceding block totals is quadratic
in the number of blocks. This design bounds the experiment at 79 blocks
per view. It establishes no scaling result for larger candidate sets.

### Observable output and lifetime

The [image tests](../../vendor/vrx/tests/support/visibility_images.h)
record consumers before producers. Each schedule has two classifications,
two compactions and two ordered render groups. A second schedule reuses
the same physical argument and record slices between views. It requires
both previous readers and the previous writer to finish before the next
write. Tests inspect the actual live edges and stage masks. Native
[Vulkan barriers](../../vendor/vrx/src/rendering/backend/vulkan/compute.c) cover
compute writes to shader, transfer and indirect access and wait on
graphics including indirect fetch before subsequent compute. SDL GPU
ends the passes and binds without cycling. Full image and buffer checks
run on both implementations with synchronization validation.

With 197 candidates and capacity 131, each of three slots sees full,
empty, partial and overflowing output. One trace ends with both views
empty. Old records above the count remain in memory. All visible IDs,
absolute addresses, local IDs, ranks, block sums, command words and flags
are compared after completion where still live. The first view's pixels
and separate overflow flag survive the overwrite. The first draw is an
isolated declared effect. A second draw in its group must fail. A direct
draw recorded early in the second view must paint over a generated pixel
in sequence order. The test checks its exact color and the entire image.
This covers declared group effects and actual attachment writes. Arbitrary
render shader storage writes remain outside the execution contract.

The tests reject malformed plans, an insufficient device limit, misaligned
records and mutations to dispatch ranges, argument offsets, record buffers
and bases. They recompile sealed frames after release, fail a wait with
three pending submissions, then verify retirement and stale handle
rejection at each successful fence. Linked allocation calls are trapped
while workers record. The benchmark uses a separate plan instance per
process, always the same projection. Temporal selection is off.

## Matched workloads

The [benchmark](../../benchmarks/vrx/gpu/driven/visibility.c) renders
two views of 10,000 candidates into disjoint halves of a 256 × 256
RGBA8 target. Capacity is 8,192 per view. Each kept candidate shades one
pixel. IDs and stable rank affect the color. Both backends use the same
geometry, [vertex shader](../../vendor/vrx/tests/visibility.vert),
materials, clear, load, order and final output. Candidate positions for
the visibility test are separate from the diagnostic pixel grid.

| Scene | Four successive requested populations A / B | CPU input |
|---|---|---|
| 0 populated | 8192 / 6000, 1537 / 9900, 6000 / 6000, 10000 / 512 | Scan permuted candidates |
| 1 sparse | 0 / 0, 512 / 0, 0 / 6000, 0 / 0 | Scan permuted candidates |
| 2 sorted | Same populations as 0 | Already visible first, known contiguous length |

Strategy 0 issues a direct draw per kept object. Strategy 1 uses one
instanced draw per populated view. Strategy 2 uses the
[9.3 CPU indirect path](driven.md#cpu-generated-indirect-draws).
These are frame-local graphs. They pack the visible run followed by the
remaining input, once per candidate. Strategy 3 uses a reusable plan
with four dispatches and two single-command indirect fetches. Its input
order stays unchanged. No CPU visibility list or count drives submission.
All strategies upload 1,280,224 B of objects and view parameters per
frame. The CPU paths additionally upload 16 B per kept instance and
strategy 2 adds 20 B per populated view.

The [audit](../data/vrx-9/visibility/final/results/audit.log.gz) runs
12 frames per case before timing, drains, reads back both images as
one frame, counts lit pixels by view, checks the uploaded payloads
and compares every defined GPU output word against the CPU oracle.
The runner compares all 12 complete images byte for byte with the
direct SDL sequence for each scene and retains SHA-256 digests.
It uses debug devices for inspection only. GPU generation changes
planning, table construction, validation and transfer volume together.
The comparison measures those combined effects.

### Timing and units

The [runner](../../benchmarks/vrx/gpu/driven/visibility.py) visits all
24 cases forward and in reverse with fresh processes. API 0 is VRX on
SDL GPU using Vulkan, API 1 is VRX on native Vulkan. Each process runs
six initial frames, 101 continuous frames through a final drain and
101 separately drained frames for nearest-rank P50/P95/P99 latency.
Each window restarts at the first population. No readback participates.
All CSV durations are ns. Setup after base initialization includes
plan compilation, compute pipeline creation and output allocation.
Cold is the first frame through submission. CPU uses process time over
the continuous window divided by 101. Preparation computes the frusta
and any host lists. Pack includes reservations and copies. Recording
includes acquisition and any slot wait. Compiler counters include
resolution, instance processing and emission. Validation and replay
are nested in submission. CPU and device intervals can overlap.

The [Vulkan layer](../../benchmarks/support/gpu/vrx_gpu_time.c) reads
timestamps after the run. There are two extra SDL setup clears.
Command-buffer time includes transfers and transitions. Generation
runs from a bottom-of-pipe stamp before the first dispatch to the
stamp before the first render pass, including intervening barriers
and transitions. Rendering extends to command-buffer end. Generation
is part of `pre_ns`. These stamps can affect overlap. Direct and
indirect calls are counted separately. Native instance counts in
the layer cover only direct calls. For indirect draws the actual
population comes from the untimed audits. The second series disables
draw counting while keeping timestamps, dispatch and copy counters.
Each timed case must identify the same device within its series.
[Negative tests](../../benchmarks/vrx/gpu/driven/test_visibility.py) reject
missing, ambiguous and inconsistent labels and mixed counter settings.
Run `python3 -B benchmarks/vrx/gpu/driven/test_visibility.py` from the root.
Short windows make P99 sensitive to individual stalls. Never sum
independent percentiles.


## Results at fixed command count

[Counted samples](../data/vrx-9/visibility/final/results/) ·
[Without draw counters](../data/vrx-9/visibility/final/nocounter/summary.csv) ·
[Raw windows](../data/vrx-9/visibility/final/nocounter/samples.log.gz)

Completed FPS below is 101 divided by elapsed seconds through drain.
Cells show forward / reverse without draw counters.

| Scene | Backend | Direct | Instanced | CPU indirect | GPU indirect |
|---|---|---:|---:|---:|---:|
| Populated | SDL | 333 / 332 | 7020 / 7381 | 7317 / 6933 | 9393 / 9952 |
| Populated | Vulkan | 457 / 459 | 7608 / 7530 | 7602 / 7306 | 9616 / 9818 |
| Sparse | SDL | 2293 / 2296 | 10085 / 9922 | 10359 / 10322 | 10340 / 9848 |
| Sparse | Vulkan | 2441 / 2578 | 10102 / 10746 | 10046 / 9655 | 10242 / 10944 |
| Sorted | SDL | 328 / 338 | 9175 / 9027 | 8835 / 9280 | 9932 / 9375 |
| Sorted | Vulkan | 471 / 466 | 8785 / 9128 | 8749 / 8801 | 10295 / 9822 |

**Keep compute available for host-limited visibility.** When both
batches were populated, two generated calls beat two CPU indirect calls
by 26–44% in these runs and 29–36% with counters. They also beat two
direct instanced draws by 26–35% without counters. At unchanged native
draw count, the application avoids a list scan, and the renderer avoids
generating, transferring and checking host index tables. The GPU spends
longer on the frame. Sorted inputs removed most of the SDL advantage.
For that case compute ranged from −0.1% to +12.4% against CPU indirect
on SDL across counter settings. Vulkan gained 11.6–17.7% but packing
times also differed. These short traces with little shading give no
evidence for a universal default or a device-bound win.

**Empty draws still cost work.** For sparse inputs the CPU paths can
omit both draws, while compute still submits two commands per frame
and four dispatches. Mean visible counts drop from 11,186.31 to
1,611.88. The CPU indirect path averages 50 calls per 101 frames.
Against CPU indirect, sparse SDL gains of 5–7% with counters became
losses of 0.2–4.6% without them. On Vulkan compute beat instancing by
only 1–2% without counters. Sparse drained P50 increased from 153–155
to 161 µs on SDL and 141–142 to 151–154 µs on Vulkan against CPU
indirect. Defer selection for sparse work.

### Costs and tails

Populated forward run, counters off, µs rounded. CPU is process time
per frame. Other single columns are continuous frame medians. Latency
is drained P50 / P95 / P99. Raw files also retain resolution, emission,
instance preparation, submission, CPU wall, setup and first frame.

| Backend and strategy | CPU | Prepare | Pack | Record | Compile | Validate | Replay | Generate | Render | GPU | Latency |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| SDL direct | 3007 | 36 | 45 | 265 | 2207 | 174 | 668 | 0 | 147 | 206 | 3515 / 4064 / 4353 |
| SDL instanced | 137 | 36 | 53 | 3 | 7 | 20 | 7 | 0 | 12 | 75 | 204 / 234 / 274 |
| SDL CPU indirect | 132 | 31 | 55 | 3 | 7 | 20 | 6 | 0 | 11 | 81 | 206 / 232 / 274 |
| SDL GPU indirect | 88 | <1 | 51 | 25 | 2 | 1 | 14 | 23 | 13 | 90 | 170 / 191 / 232 |
| Vulkan direct | 2186 | 40 | 42 | 271 | 1307 | 177 | 385 | 0 | 127 | 183 | 2430 / 2945 / 3058 |
| Vulkan instanced | 128 | 29 | 57 | 1 | 7 | 20 | 5 | 0 | 11 | 69 | 195 / 215 / 275 |
| Vulkan CPU indirect | 127 | 34 | 51 | 3 | 7 | 20 | 5 | 0 | 10 | 67 | 195 / 210 / 283 |
| Vulkan GPU indirect | 86 | <1 | 54 | 19 | 3 | 1 | 12 | 18 | 12 | 88 | 161 / 195 / 233 |

Recording includes queue pressure. For example, Vulkan compute recording
fell to 2 µs in reverse order. Extra compute setup took 409 / 532 µs
on SDL and 1,273 / 1,026 µs on Vulkan. Cold frame time was 729 / 850 µs
and 488 / 377 µs respectively. One reverse CPU indirect Vulkan P99
reached 657 µs. Do not select by a single tail observation.

### Physical work and memory

Populated means per continuous frame on both backends. Two passes
render in every case. The last column is peak occupied compiler memory.
The GPU table is outside the upload arena.

| Strategy | Draws | Dispatches | Regions | Transfer B | T1 B | T2 B | Peak B |
|---|---:|---:|---:|---:|---:|---:|---:|
| Direct | 11186.31 | 0 | 2 | 1459205 | 894905 | 224102 | 6735108 |
| Instanced | 2 | 0 | 2 | 1459205 | 160 | 416 | 1513188 |
| CPU indirect | 2 | 0 | 3 | 1459245 | 240 | 456 | 1514204 |
| GPU indirect | 2 | 4 | 2 | 1280224 | 240 | 776 | 1290572 |

GPU buffers reserve 342,904 B per slot. This includes 80,648 B for
visibility and ranks, 262,144 B for records, 40 B of arguments, 8 B
of flags and four 16 B leading gaps. Three slots retain 1,028,712 B.
The frame-local indirect extension remains 40 B per packet. Frozen
indirect selections grew from 24 to 40 B. Peak Vulkan allocations on
native VRX rose from 13,489,584 B for CPU indirect to 14,519,136 B for
GPU indirect. SDL's allocator retained 107,596,336 B for both. In the
forward run process RSS peaks changed from 119.8 to 122.5 MB on SDL
and 114.6 to 115.0 MB on Vulkan. RSS and native allocation peaks include
setup and driver behavior.

## Validation regression and correction

[Unchanged 9.3](../data/vrx-9/visibility/control/) ·
[First build](../data/vrx-9/visibility/trial/after/) ·
[Paired experiment](../data/vrx-9/visibility/resolution/) ·
[Final light controls](../data/vrx-9/visibility/final/light/)

For a single 10k-instance draw the first build lost 8–9% against the
unchanged light controls. The generated selection added a second use
of `vrx_instance_range`. With GCC 15.3 at `-O3` the hot host record
loop acquired a function call per instance. The accepted version
[resolves the whole owner](../../vendor/vrx/src/rendering/resources/upload.h)
once for a generated draw and on cache misses for CPU records. It
keeps the CPU address, owner binding, alignment, sequence, local ID
and reserved word checks. The cold lookup is shared.

The [experiment](../../benchmarks/external/paired_tables.py) alternated
three builds on resident explicit draws with and without counters for
four rounds. `previous` is unchanged, `current` is the first build and
`selected` is the accepted one. Validation columns show medians of
eight P50s in µs. FPS columns give medians of paired host rate ratios
against unchanged.

| 10k inputs | Previous | First | Selected | First FPS ratio | Selected FPS ratio |
|---|---:|---:|---:|---:|---:|
| Repeated SDL | 16.4 | 25.3 | 16.8 | 0.930 | 0.990 |
| Repeated Vulkan | 16.3 | 25.2 | 16.9 | 0.954 | 0.981 |
| Unique SDL | 270.3 | 264.1 | 254.2 | 1.012 | 1.010 |
| Unique Vulkan | 258.9 | 261.1 | 270.1 | 1.011 | 0.997 |

The first build lost all 16 repeated pairs. Five SDL and six Vulkan
pairs were still slower after correction. Repeated GPU P50 stayed near
42 µs. Median SDL P99 rose from 242 to 481 µs. The Vulkan unique
validation increase warrants retaining the direct controls. This does
not resolve the [older direct cost](driven.md#direct-costs-after-93).

### Standard CPU series

[Unchanged](../data/vrx-9/visibility/control.csv) ·
[Six alternating pairs](../data/vrx-9/visibility/rounds/)

All 32 cases matched on inputs, physical draws, T1, T2, transfers and
peak bytes. Median of per-case median elapsed ratios was 1.003 against
9.3. Against [M1](../data/vrx-baseline.csv) the median ratio across
22 common cases was 0.806 using the final six-run medians. M1 differs
in validation, uploads and setup. Optimized 100k identical inputs with
four workers measured 0.993 with gather at 1.005. Reference mixed
16 MiB uploads rose 1.9% across six slower pairs. Recording accounted
for the difference in that draw-free case. The optimized ratio was
1.000. Keep the existing upload investigation open.

## Permanent comparisons

[Core](../data/vrx-9/visibility/final/core/) ·
[Graphs](../data/vrx-9/visibility/final/graphs/) ·
[Threads](../data/vrx-9/visibility/final/threads/) ·
[Scaling](../data/vrx-9/visibility/final/scale/) ·
[Run log](../data/vrx-9/visibility/integrated.log.gz)

The [integrated protocol](../../benchmarks/external/README.md#integrated-controls)
uses a cold frame, four warm-ups, 101 continuous and 101 individually
drained frames. Unlike the new visibility workload these are unchanged
direct controls. Each row below gives the median ratio of matched
host FPS by workload and order against the
[historical 9.3 series](driven.md#cpu-generated-indirect-draws).
Use `n * 1e9 / (window_end - window_start)` through the final drain.
The CSV `fps` field uses GPU completion intervals. These separate
historical windows include machine variation and 9.3's
[documented build differences](driven.md#verification-of-93).

| Group | Matched / timed | VRX SDL | VRX Vulkan | SDL | Vulkan | bgfx |
|---|---:|---:|---:|---:|---:|---:|
| Core | 142 / 142 | 0.990 | 0.982 | 0.993 | 0.987 | 0.991 |
| Graphs | 226 / 226 | 0.998 | 0.996 | — | — | 0.995 |
| Threads | 88 / 88 | 0.972 | 0.966 | — | — | 0.984 |
| Scale | 112 / 114 | 0.977 | 0.970 | 0.975 | 0.985 | 0.967 |

The 1M grid repeats ten times. bgfx exceeded 65,535 draws at 100k
and 1M unique and 1M mixed. Exclude both 1M repeated bgfx rows with
changed source flags 6. At 1M unique, VRX achieved 1.45 / 6.32 FPS,
direct SDL / Vulkan 1.65 / 8.61. VRX replay P50 was 596 / 69 ms and
GPU P50 was 21 / 20 ms. Direct SDL recording took 587–588 ms. Fixed
commands alone leave the cost of one call per mesh in place.

With 50k unique dynamic inputs and competing simulation, the
coordinator alone completed 89.3 / 124.0 FPS on VRX SDL / Vulkan.
One extra worker reached 87.1 / 121.0 and four reached 92.2 / 134.0.
Renderer process CPU grew from 11.22 / 8.06 to 13.10 / 9.73 ms per
frame at four workers. Competing tick P99 ranged from 0.119 to 0.199
ms for these VRX cases. Sequential bgfx at the same three budgets
with no render thread reached 141.2, 129.4 and 115.5 FPS. These
[threading samples](../data/vrx-9/visibility/final/threads/) include
other render-thread budgets and the asteroid control.

### Explicit and graph recording

Mean completed FPS across orders for
[recording paths](../data/vrx-9/visibility/final/graphs/).
VRX cells give SDL / Vulkan. The 10k cases upload 800 kB. Asteroids
use 50k inputs and 4 MB. Ordinary materials deliver 10k inputs for
grouping. Binned materials deliver 256. Sequential bgfx uses resident
groups for both and ordered slices for binned asteroids.

| Workload | Draws | Explicit | Fresh | Reused | bgfx |
|---|---:|---:|---:|---:|---:|
| Repeated | 1 | 7626 / 7538 | 7572 / 7158 | 7511 / 7544 | 7798 |
| Unique | 10000 | 559 / 704 | 392 / 454 | 393 / 470 | 722 |
| Materials | 256 | 2170 / 2388 | 804 / 835 | 895 / 930 | 4183 |
| Binned materials | 256 | 4347 / 5501 | 3798 / 4506 | 3887 / 4665 | 4183 |
| Asteroids | 1000 | 553 / 556 | 491 / 505 | 497 / 497 | 543 |
| Binned asteroids | 1000 | 542 / 558 | 501 / 510 | 522 / 509 | 565 |
| UI | 10000 | 538 / 653 | 381 / 436 | 386 / 445 | 478 |

Repeated fresh Vulkan lost 6.1% against the two historical windows.
The reverse run fell to 6,738 FPS with 6.37 µs compile, 16.83 µs
validation and 42.18 µs device P50 against 6.44, 16.54 and 43.62 µs
previously. Median stages alone do not account for that window.
Use the paired controls above for small differences.

### Direct rendering with compute disabled

[Paired builds](../data/vrx-9/visibility/final/pairs/) cover four
alternating rounds with both draw counter settings. All 48 placements
matched. The table gives selected / unchanged median ratios by pair.
Elapsed rates include the drain. Stages are P50.

| Inputs | Backend | FPS | Compile | Validation | Replay | GPU | Drained P50 |
|---|---|---:|---:|---:|---:|---:|---:|
| 10k unique explicit | SDL | 0.999 | 1.008 | 0.952 | 1.011 | 0.999 | 0.997 |
| 10k unique fresh | SDL | 1.005 | 1.006 | 0.930 | 1.005 | 1.000 | 0.998 |
| 10k unique explicit | Vulkan | 0.996 | 1.009 | 1.036 | 0.992 | 1.000 | 1.005 |
| 10k unique fresh | Vulkan | 0.992 | 1.014 | 0.999 | 0.996 | 0.998 | 1.009 |
| 50k unique with simulation | SDL | 0.965 | 1.022 | 1.111 | 1.003 | 1.000 | 1.027 |
| 50k unique with simulation | Vulkan | 0.969 | 1.023 | 1.137 | 0.994 | 0.999 | 1.011 |

One worker recorded the 50k dynamic scenes. Both backends lost six of
eight FPS pairs there. Validation P50 rose in 15 of 16 pairs while
device P50 barely changed. Recording and replay also varied across
runs. For example, first-round light SDL replay rose from 5.62 to
7.06 ms and fell slightly in the next round.

For the [idle repeat](../data/vrx-9/visibility/idle/) keep that worker,
disable draw counters and remove competing simulation. Four alternating
rounds gave median FPS ratios of 1.007 / 1.008. Validation P50 medians
changed from 1.573 to 1.562 ms on SDL and 1.481 to 1.563 ms on Vulkan.
The first implementation measured 1.521 / 1.527 ms. Thus the 50k
throughput loss did not persist, while Vulkan validation remained
slower. The 10k and 50k tests also differ in geometry residency and
upload size. Isolate those inputs, worker placement and the shared
validation loop in [9.6](../../TODO-DONE.md#96-integrated-verification-and-strategy-selection)
before assigning the residual cost to a particular check.

## Verification

The [selected tests and generation runs](../data/vrx-9/visibility/generation.log.gz)
and [shared checks](../data/vrx-9/visibility/checks.log.gz) cover both
pass policies in both compiler modes, the full warnings-as-errors
GPU suite, Vulkan lifetime and recovery, Bake library and recursive
rebuilds, Flecs rebuild and 75 checks, eight placement policies in both
modes on RTX and integrated Radeon, example rebuilds and smoke tests,
the standard CPU series, a 480,000-pixel comparison and 12 timestamp
frames. The separate desktop `--windows` check timed out waiting for
minimization. All four backend and compiler combinations passed with
Xvfb, JWM 2.4.6 and lavapipe. This leaves real desktop minimization
unconfirmed. See the [verification record](../data/vrx-9/visibility/verification.log)
for build and shader identities. Formatting, GCC and Clang 19 standalone
headers, installed header comparisons, module boundaries, Doxygen,
strict Python types, 20 sample tests, shell syntax and rendering all
11 Mermaid diagrams passed.

## Reproduction

Linux x86-64, Ryzen 7 7800X3D, RTX 5080, NVIDIA 620.73.04, SDL 3.5.0
on X11, Vulkan headers 1.4.357, GCC 15.3.0, shaderc 2026.3.
All performance data is from RTX. Use the
[pinned external dependencies](../../benchmarks/external/README.md)
including absolute `BGFX_DIR` and `FLECS_DIR`. Start at the repository
root. The [builder](../../benchmarks/vrx/gpu/driven/visibility.sh)
uses GNU C11 `-O3` with assertions and link wrappers. The CPU baseline
and library tests use `-O2`. Keep runs serial.

```sh
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
out=$(mktemp -d)
src=benchmarks/vrx/gpu/driven
for mode in results nocounter; do
    flags=()
    if test "$mode" = nocounter; then flags=(--light); fi
    bash "$src/visibility.sh" "$out/$mode-bin" "${flags[@]}"
    python3 -B "$src/visibility.py" "$out/$mode-bin" "$out/$mode" "${flags[@]}"
    python3 -B "$src/visibility.py" "$out/$mode/samples.log.gz" "${flags[@]}" | cmp - "$out/$mode/summary.csv"
done
```

For the owner experiment build the previous checkout, the trial
and the selected revision separately. The [trial patch](../data/vrx-9/visibility/trial/combined.patch)
restores the combined lookup and address check. Build paths use the
same names as the three-way comparison.

```sh
mkdir "$out/base" "$out/trial"
git archive a3c5b97 vendor/vrx benchmarks support/rendering | tar -xf - -C "$out/base"
git archive HEAD vendor/vrx benchmarks support/rendering | tar -xf - -C "$out/trial"
patchfile="$PWD/docs/data/vrx-9/visibility/trial/combined.patch"
(cd "$out/trial" && git apply --unidiff-zero "$patchfile")
(cd "$out/base" && bash benchmarks/external/build.sh "$out/previous" --vulkan --controls)
(cd "$out/trial" && bash benchmarks/external/build.sh "$out/current" --vulkan --controls)
bash benchmarks/external/build.sh "$out/selected" --vulkan --controls
python3 -B benchmarks/external/paired_tables.py "$out" "$out/resolution" previous current selected
python3 -B benchmarks/external/paired_tables.py --indirect "$out" "$out/pairs" previous selected
python3 -B benchmarks/external/indirect.py light "$out/previous" "$out/control"
python3 -B benchmarks/external/indirect.py light "$out/selected" "$out/light"
python3 -B benchmarks/external/indirect.py audit "$out/selected" "$out/audit"
for group in core graphs threads scale; do
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" "$out/selected"
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" | cmp - <(zcat -f "$out/$group"/summary.csv*)
done
```

The [trial](../data/vrx-9/visibility/trial/) also retains earlier
measurements before the owner split. Repeat the commands above
with `current` in place of `selected` in fresh directories. The
first integrated series stopped before scale. Only the selected build
ran scale. For the six standard CPU pairs use the
[9.3 protocol](driven.md#cpu-baselines-and-packet-traversal).
Here `current-*.csv` in `rounds` denotes the accepted code.
Use the [shared commands](windows.md#reproduction), the
[window test requirements](../../vendor/vrx/README.md#tests)
and the [permanent comparison protocol](../../benchmarks/external/README.md#integrated-controls).

Reproduce the idle comparison in the same shell. To verify the stored
summaries instead, point `out` at `docs/data/vrx-9/visibility`.

```sh
PYTHONPATH=benchmarks/external python3 -B - "$out" <<'PY'
from pathlib import Path
import sys
import gzip
from paired_tables import cases, measure, report

out = Path(sys.argv[1]).resolve()
trials = [(phase, i, t._replace(busy=0)) for phase, i, t in cases(True)
          if t.inputs == 50000 and phase in ("probe", "light")]
names = ["previous", "current", "selected"]
dest = out / "idle"
if not dest.exists():
    measure(out, dest, names, trials)
for name in names:
    p = dest / name
    raw = gzip.decompress((p / "samples.log.gz").read_bytes())
    assert report("scale", raw, iter(trials)) == (p / "summary.csv").read_bytes()
PY
```

## Independent review of 9.4

**Pass after one measurement correction.** On 2026-12-29 the read-only
review of `da63781` reproduced a reader defect. Removing or changing the
first `timestamp_device` line still produced the same CSV. The archived
runs each contained one consistent RTX 5080 label per timed case.
`b687378` requires a single matching device name and consistent counter
fields. A second clean export rejected changes at the end of both series
and reproduced all three archived summaries byte for byte. The renderer,
workload and samples are unchanged. [Review log](../data/vrx-9/visibility/review.log.gz)

| Criterion from [the checklist](https://github.com/KenthJohan/gxplan2/blob/a3c5b97/TODO.md#94-compute-visibility-and-argument-generation) | Independent check |
|---|---|
| Equivalent full uploads and command counts | [Frame producer, line 191](../../benchmarks/vrx/gpu/driven/visibility.c) and raw CPU and GPU ordinals. Two calls per populated frame for each grouped strategy. Zero-count commands persist only on the GPU path. |
| Bounded writes, ordering and strict effects | [Expansion, line 469](../../vendor/vrx/src/rendering/recording/logical.c), [frame checks, line 141](../../vendor/vrx/src/rendering/compiler/instantiate.c) and [live dependencies, line 29](../../vendor/vrx/tests/support/visibility_images.h). One draw in the observable group. Reversing producer order still leaves the expected final overlapping pixel. |
| Submit, retry and lifetime | [Effective bindings, line 300](../../vendor/vrx/src/rendering/backend/validate.c), [generated selection, line 414](../../vendor/vrx/src/rendering/backend/validate.c), [Vulkan synchronization, line 108](../../vendor/vrx/src/rendering/backend/vulkan/compute.c), [slot completion, line 65](../../vendor/vrx/src/rendering/backend/submit.c) and [released objects, line 179](../../vendor/vrx/tests/support/visibility_images.h). Corruption, release and failed waits passed again under both pass policies. |
| Stable visibility, capacity and stale records | The [kernel, line 25](../../vendor/vrx/tests/visibility.comp) writes complete guards and scatters only live ranks below capacity. The [oracle, line 154](../../benchmarks/vrx/gpu/driven/visibility.c) checks after drain. Full, empty, partial and overflowing states reached all three slots in both views. |

**Fresh observations.** From a clean export run
`bash vendor/vrx/tests/run.sh --offscreen`. Build the visibility benchmark
as above. For each scene, run `visibility API STRATEGY SCENE FILE` with
`VK_LAYER_VALIDATE_SYNC=1`. All 24 RTX processes loaded the validation
device layer. Six additional native Radeon runs used the RADV ICD with
strategies 0 and 3. All 30 twelve-frame files matched byte for byte
within each scene, including across devices. The fresh hashes matched
the stored audits. Only RTX supplies timings.

**Recalculation.** An independent pass over the raw lines checked
9,984 frames per series including warm-ups and both windows. It
reconstructed populations, calls, passes, dispatches, transfers, CPU
stages, GPU intervals, throughput and drained tails. Matched populated
GPU / CPU indirect rate ratios with counters disabled were 1.284 and
1.436 on SDL and 1.265 and 1.344 on Vulkan. The corresponding sparse
SDL ratios were 0.998 and 0.954. Recalculating the 50k direct pairs
gave 0.965 / 0.969 with simulation and 1.007 / 1.008 without it.
The full external matrix, desktop failure and shared builds use the
implementation session's logs. The review did not rerun those workloads.

**Architecture verdict.** The fixed-call path is ready as a control
for [9.5](../../TODO-DONE.md#95-multi-draw-indirect-gpu-counts-and-occlusion).
Its host savings accompany more device work. Vary empty batches at
fixed visible work before varying occlusion. Separate plan reuse from
visibility generation and repeat disabled-path controls in 9.6.
A 79-block scan and one-pixel diagnostic objects cannot establish
large-scene scaling, a GPU-bound scheduling benefit or the value of
dynamic state and work expansion.

Keep the dependency order. [9A](../../TODO.md#9a-evaluate-gpu-bound-temporal-scheduling)
still needs GPU-bound scenes because generation increased device time
here. Test retained views with different update ages, including all
generated buffers. [10](../../TODO.md#10-evaluate-gpu-generated-commands-and-dynamic-state-selection)
needs matched visibility to isolate the additional value of selecting
state on the device. [11](../../TODO.md#11-evaluate-gpu-work-graphs-and-dynamic-work-expansion)
needs a compute comparison that scales to the same expansion workload.
Otherwise the cost of summing previous blocks could dominate that comparison.
