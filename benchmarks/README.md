# VRX benchmarks

Run commands from the repository root. CPU experiments need a GNU C11 compiler,
pthreads, SDL3 development files and pkg-config. Python 3 checks the samples.
Use [library tests](../vendor/vrx/README.md#tests) for correctness in isolation.
See the [reports and retained controls](../docs/benchmarks.md) for experimental limits.

| Directory | Contents |
|---|---|
| `vrx/cpu/` | Compiler, resource and recording workloads with SDL doubles |
| `vrx/gpu/` | GPU workloads, graph audits, [draw validation](vrx/gpu/validation/README.md) and the bounded image comparison |
| [flecs](flecs/README.md) | ECS extraction, updates, simulation and replay audits |
| [external](external/README.md#integrated-controls) | Five-path comparisons, placement, [early grouping](external/README.md#early-draw-grouping), [isolated compact recording](external/README.md#isolated-compact-recording), [whole-frame choice](external/README.md#whole-frame-recording-choice), instance controls and [persistent elements](external/README.md#persistent-elements) |
| `support/` | Vulkan measurement layer, shared grid, simulation and shaders |
| `tools/` | Sample checks and summaries |

## Rendering specialization

For the [production batch comparison](../docs/benchmarks/work-batches.md#batch-cpu-time),
run `bash benchmarks/vrx/cpu/batches.sh "$out/cpu"` with a fresh destination.
The runner compares `a862ca2` and the working tree for eight alternating
pairs on logical CPU 4. Set `CPU` to choose another available CPU.
The probes time prepared Work scoring and emission, renderer phase
planning and private trials. They check exact outputs outside the clock.
Use the runner at `a862ca2` for the [earlier comparison](../docs/benchmarks/native-batches.md#reproduction)
against `e7ac1bd`.

For the [untimed consolidation comparison](../docs/benchmarks/consolidation.md#reproduction),
run `bash benchmarks/vrx/cpu/consolidation.sh "$out/cost"` with a fresh
destination. It checks the public Work plans, linked consumers and storage
against `429fd35`.

For [renderer graph compilation](../docs/benchmarks/renderer-graph.md),
run `bash benchmarks/vrx/cpu/specialization.sh "$out/cpu"` with a fresh
destination, full Git history, GNU ld and taskset. Set `CPU` to an available
logical CPU (default 4). The default control is Step 2 at `6f877ae`.
For the [cumulative Milestone 23 comparison](../docs/benchmarks/graph-closure.md#reproduction),
set `VRX_GRAPH_CONTROL=ea437e3` on both the regular and `--profile`
runs. Pass `ea437e3` as the second argument to `consolidation.sh`,
which forwards it to `selection.sh`.
For the [Step 1 measurements](../docs/benchmarks/graph-state.md) use the
runner at `5c82eaf`. Both sides use the same
cell and range cases and the same prepared fixed-order workloads. The
runner compares projections, command reports, frame allocations and
retained bytes. Compare temporary memory separately in the two
`*-space.txt` files. Use a second fresh destination and append `--profile`
to measure public graph stages through GNU linker probes. Each side
uses its own hooks from declaration return through storage preparation.
The [runner](vrx/cpu/specialization.sh) pairs the exported controls with
the Milestone 23 fixtures from `7d3d8c2`. Only the working-tree build of
the `74f110c` graph probe uses the current private headers and
`vrx_build_compact_schedule`.

For [12.4](../docs/benchmarks/specialization.md#reproduction), run both
commands from `cc82332` for the original package layout or `14a38d5`
for the one-library runner. Those revisions compare against `3584321`
and include the original private `work_group` measurement.

## GPU-driven rendering

Use the [matched table controls](../docs/benchmarks/driven.md#reproduction).
The [runner](vrx/gpu/driven/run.py) separates image and buffer inspection
from CPU and GPU timing. Use the [incremental sweep](../docs/benchmarks/driven.md#incremental-updates)
to compare exact, rounded and scatter uploads. Replay its samples with
[audit_updates.py](vrx/gpu/driven/audit_updates.py) to check transferred
bytes and copy counts independently.
The [indexed indirect controls](external/README.md#indexed-indirect-controls)
keep full uploads and visibility fixed across direct, instanced and
indirect draws on VRX and the independent Vulkan reference.
The [two-view comparison](../docs/benchmarks/visibility.md#reproduction)
adds fixed-count GPU generation, separate post-completion audits, and
a [runner](vrx/gpu/driven/visibility.py) for both orders and counter settings.

The [multi-draw experiments](../docs/benchmarks/runs.md#reproduction)
compare individual, fixed, compacted and device-counted commands. The
[runner](vrx/gpu/driven/runs.py) audits both views and tests occlusion
on a separate single-command workload.

Use the [device-generated command probe](vrx/gpu/generated/README.md)
to check logical device enablement and indexed layouts without submitting
work. The [untimed execution controls](vrx/gpu/generated/README.md#102-isolate-state-changes)
compare CPU-grouped and generated Vulkan commands, including deliberate
selection swaps. The [generated-only checks](vrx/gpu/generated/README.md#103-verify-execution)
exercise bounded execution, order and scratch retirement. All run separately from the timing harness.
Use the [bounded comparison](vrx/gpu/generated/README.md#104-measure-end-to-end-costs)
for costs on the two physical profiles. It requires fresh validation and
an independent scene replay before collecting any pairs.

## CPU baseline

```sh
bash benchmarks/run.sh > /tmp/vrx-before.csv
# Repeat after the change on the same machine and build configuration.
bash benchmarks/run.sh > /tmp/vrx-after.csv
diff -u /tmp/vrx-before.csv /tmp/vrx-after.csv
```

Compare rows by scene, worker count and mode. Each row reports the trial
with median CPU time among five measured frames after one warm-up. The two-draw
pair cases use 101 trials to measure the smallest possible merge. CPU
time includes backend and frame begin, recording and worker creation/join.
Independent replay checks and cancellation are outside the timed interval.
Single-worker cases run inline. The runner compares expanded
instances, geometry, state, ordering and uploaded bytes against explicit
expected results. Random materials use fixed inputs. Raw timings vary
between runs. A correctness mismatch fails the run. The mixed workload checks 8 MiB of vertices, 2 MiB of indices and 6 MiB
of storage against three independent destination ranges. The uploads,
fragmented and interleaved cases each replay 8,192 five-byte writes,
checking initialized tails and untouched destination gaps.

For persistent-worker comparisons run twice and keep both CSVs. The
summary script uses Python 3.10 or later.

```sh
bash benchmarks/run.sh --extended > /tmp/vrx-run-1.csv
bash benchmarks/run.sh --extended > /tmp/vrx-run-2.csv
python3 -B benchmarks/tools/vrx_percentiles.py /tmp/vrx-run-{1,2}.csv
```

Extended mode runs 1, 2, 4 and 8 persistent threads, even in the one-worker
case. It retains 101 timed observations per group after one warm-up.
`startup_ns` repeats the group's single creation-to-ready duration outside
the frame interval. `record_ns` measures the longest worker draw loop including
matrix writes. For draw-free cases it covers the inline producer.
`sync_ns` is dispatch through completion minus that longest loop, including
wake-up skew and timer overhead. In the default series it also includes
thread creation and joins for multi-worker scenes. `serial_ns` measures the
whole ordering and compile call, including dispatched jobs in parallel runs. Frame setup and the bulk transform
reservation remain in `cpu_ns`. See the benchmark history in `docs/benchmarks.md`
for workload definitions, historical boundaries and tail measurements.

## Integrated graph execution

For milestone 8, run the [combined plan and historical comparisons](vrx/gpu/graph/README.md#integrated-verification)
and the [five-path and graph controls](external/README.md#integrated-controls).

Run these checks with fresh paths on a GPU host with full Git history.
The [execution guide](vrx/gpu/graph/README.md) covers shader prerequisites,
current audits and the frozen 7F.2 matrix. Only the first command builds the
working library. Run the separate [graph-free comparison](external/README.md#graph-free-history)
on the same device as the five-path suite.

```sh
out=$(mktemp -d)
bash benchmarks/vrx/gpu/graph/current.sh "$out/current"
bash benchmarks/vrx/gpu/graph/run.sh "$out/control" "$out/build" control
```

For 8D measure [array reuse](vrx/cpu/arrays.c) and [join growth](vrx/cpu/joins.c)
separately from [paired recording times](external/paired_graphs.py). The
[array](../docs/benchmarks/arrays.md#reproduction) and
[join](../docs/benchmarks/joins.md#reproduction) commands use the same
probes with both source trees and alternate uninstrumented builds within
each timed case.
The [payload sweep](vrx/gpu/graph/README.md#joined-payloads) varies
declaration count at a fixed transfer size and measures traversal
separately from completed frame time.
The [owner probe](vrx/cpu/refcount.c) tracks a plan and two older
element readers through replacement and final release. See the
[8D.4 commands](../docs/benchmarks/refcount.md#reproduction).

## Temporal scheduling

Start with the [bottleneck experiment](vrx/gpu/bottleneck/README.md) for
continuous delivery at fixed work. It uses no request selection.
The [strategy comparison](vrx/gpu/strategy/README.md) keeps selection
off and pairs both scans, table policies and draw paths by workload.
The [admission replay](vrx/gpu/admission/README.md) prices fixed sets
of current exports with optional visibility producers. Only offline
accounting changes between estimates. Use the [display control](vrx/gpu/admission/display.md)
to reproduce the four open SDL 4K cases and check competing GPU activity.

Run the [8C comparisons](vrx/gpu/temporal/README.md) separately from the
[permanent controls](external/README.md#integrated-controls). Only the
temporal runner enables request selection. It compares whole-frame
latency under burst and sustained demand on SDL GPU and native Vulkan.

## GPU verification

The [Flecs render graph probe](vrx/gpu/asteroids/run.sh) compares the
pinned matrix example and the compact example at three window sizes in
both modes on both backends. Use the resulting directory with
[`fresh.sh`](vrx/gpu/asteroids/fresh.sh) to compare the plan with frame-local
recording at equal resource generations. See the [window checks and commands](../docs/benchmarks/dynamic-lists.md#reproduction).
Run the [offscreen measurements](vrx/gpu/asteroids/measure.py)
with `--run` in its output directory to check final images against the same
controls. The windows record which application uses the graph recorder.
For the [paired recording comparison](../docs/benchmarks/recording.md#reproduction),
use the 7I checkout at `11be242` and build both compact applications with [paired.sh](vrx/gpu/graph/paired.sh). This compares the
same shader and layout before and after the API change.
See the [X11 prerequisites and commands](../docs/benchmarks/compact-asteroids.md#reproduction).

For full integration run both Bake rebuilds after header changes. The
GPU option runs the CPU baseline, compares two independent 800 × 600
offscreen targets, then measures twelve normal swapchain frames.

```sh
bake rebuild
bake rebuild -r
bash benchmarks/run.sh --gpu
```

The optional Linux GPU test requires a display, Vulkan development headers,
a Vulkan loader supporting `VK_ADD_LAYER_PATH` and a timestamp-capable
graphics queue. SDL GPU exposes no timestamp queries in the tested build.
The script builds a temporary explicit Vulkan layer for this bounded,
single-device demo. It measures top to bottom of each render command buffer
(including uploads), reads the query pool after completion and pairs
`gpu_frame` with `frame` by number. It fails on missing samples. The layer
assumes serial recording and one primary render command buffer per frame.
It is never installed or linked into VRX. To check images alone, run
`bake run benchmarks/vrx/gpu/smoke -- --verify`. The backend accepts a borrowed
`offscreen_target` in the swapchain format for this test. Submission still
validates, records and fences the frame, skipping swapchain acquisition.

### Milestone 6 controls

Use fresh output directories to retain each experiment. Run on an idle
machine and keep the same compiler, driver and workload definitions.

```sh
bash benchmarks/run.sh --controls /tmp/vrx-cpu
bash benchmarks/run.sh --gpu-controls /tmp/vrx-gpu
# Recheck saved CPU pairs and regenerate the summary on stdout.
python3 -B benchmarks/tools/vrx_percentiles.py --paired /tmp/vrx-cpu/{on-1,off-1,on-2,off-2}.csv
```

Both commands write `percentiles.csv` in the specified directory. GPU
samples are in `samples.csv` and CPU trials in the four files above.
Use `--parallel-controls DIR` to reuse the persistent recording pool for
compilation. The `serial_ns` column still covers the outer call.

The CPU runner alternates normal and compiler-clock-free binaries twice
with the same inputs, flags and independent oracle. The CSV identifies
the compiler timers as `on` or `off`. Each run covers the original extended
groups, unique geometry and random materials at all four worker counts,
and sorted, empty and one-draw cases at one worker. Sorted uses one
worker to keep the gathered sequence sorted. Empty skips dispatch.
The summary checks sample IDs, timing bounds and matching counts and
footprints across all trials and builds. Use outer serial deltas to
estimate probe cost and normal builds to rank stages. Retain both runs.

The GPU controls use the same test-only Vulkan layer and demo shaders
with an offscreen target. They compare reference and optimized readbacks
before measuring optimized command buffers. Each run includes a clear
with no copy, 1, 4, 16, 32 and 64 MiB uploads, the three small-write
patterns and 4,096 unique, batched and four-phase inputs. Keep GPU
command-buffer times separate from CPU begin-through-submit times.
See [benchmark history](../docs/benchmarks/controls.md#milestone-6a-controls)
for sampling, hardware access and interpretation.

### Flecs extraction experiments

[The 6H benchmark](flecs/README.md) uses public frame, executor
and SDL APIs. It owns the ECS world and entity-to-slot mapping. A grouped
input uses logical sequence plus local ID only for consecutive application
slots. VRX still exposes both original fields. CPU caches do not extend
the lifetime of a frame reservation. The library and the triangle example require no Flecs.

### GPU scaling

Run the offscreen scaling series with the same Linux requirements as the
GPU controls, plus Bake, glslc and GNU linker wrapping.

```sh
bash benchmarks/run.sh --gpu-scaling /tmp/vrx-scaling
```

Use one inline encoder and compiler, one opaque pass and three fenced slots.
Keep preparation of dynamic geometry and transforms separate from the
packet recording loop. Time the entire compile call, backend validation,
SDL replay, fence-returning submission and slot reuse wait separately.
The CPU frame interval includes all of these plus setup and accounting.
The test borrows the submitted fence for observation only. The backend
owns all retirement and release operations.

In latency mode measure begin through the current submission's fence wait,
including that final wait. In throughput mode run continuously, measuring
both submission intervals and time between consecutive Vulkan bottom
timestamps after warm-up. Use the latter for completed frames per second.
This includes idle gaps. Keep it separate from per-buffer GPU execution.
Only Vulkan timestamps measure device time. Count native indexed draws,
instances and copy regions independently of the compiler. Reject missing
pairs, inconsistent counts and overlapping CPU stages. Verify centers and
full reference images outside the timed windows. See the [scaling results](../docs/benchmarks/scaling.md#milestone-6g1-gpu-scaling-and-measurement-boundaries).

### Upload experiments

The fixed-count series requests separate, equal-sized storage writes with
reference compilation to hold the physical copy count constant. The clear
pass stays identical at zero copies. Count actual Vulkan buffer regions
and transferred bytes independently of T2. Run the small-write and mixed
scenes in optimized mode after checking reference replay. Mixed frames use
dynamic vertices, 16-bit indices, matrices and generated instance records.
GPU downloads and sentinel initialization are outside measured frames.

Both builds measure the producer. GNU linker probes in the timing build
measure backend validation, replay, submission and the slot fence wait. Compilation includes copy planning. CPU begin through submit
includes waiting for earlier work. Never add device time to CPU time.

Run from the repository root with the same Vulkan and display requirements
as the GPU controls. Select fresh directories for each run.

```sh
bash benchmarks/run.sh --uploads /tmp/vrx-direct
for variant in shared bulk grouped repack conditional; do
    VRX_UPLOAD_EXPERIMENT="$variant" bash benchmarks/run.sh --uploads "/tmp/vrx-$variant"
done
bash benchmarks/run.sh --upload-workers > /tmp/vrx-workers-1.csv
bash benchmarks/run.sh --upload-workers > /tmp/vrx-workers-2.csv
python3 -B benchmarks/tools/vrx_upload_samples.py /tmp/vrx-workers-{1,2}.csv
```

Each GPU directory contains `samples.csv` and `percentiles.csv`. Runs 1 and
3 disable the backend probes. Runs 2 and 4 enable them. The default tests
destination partitions. `bulk` reserves equal small writes by destination.
`shared` keeps a single cursor. `grouped` changes the producer grouping.
`repack` and `conditional` measure experimental post-join placement in
unused staging space, including its CPU cost and scratch. Before sealing,
move each owner’s request index with its reservation. Keep owner IDs,
layouts, destination offsets and order within a destination unchanged. These two
are single-compile benchmark policies only. The worker tests use SDL doubles,
persistent threads, compiler clocks disabled and thread-local spin counters.
See the [6B comparison](../docs/benchmarks/allocation.md#milestone-6b-upload-allocation-and-fragmentation)
for the budgets, sampling rules and decisions.

### Upload strategies and staging budgets

```sh
bash benchmarks/run.sh --gpu-staging /tmp/vrx-staging
```

This Bake experiment uses the scaling runner's device, image and fence
contracts. A dedicated Vulkan timestamp pair brackets the pre-render
buffer transfer interval. The whole-buffer pair measures a different
interval. Do not infer copy time from a fence or subtract a clear.
No-copy frames have no measured transfer duration or bandwidth.
The first geometry upload is setup work. Keep imported buffers alive
through backend finalization. Readback checks run outside timing.

Budget and post-join placement experiments are private to the test.
They use known producer counts, immutable destination budgets and a
single compilation per generation. Compare equal-capacity source layouts
only before reservations, after slot retirement. Select source offsets and
CPU write addresses together. A shared cursor uses base zero for every arena.
Count a rejected partition plan separately even if the frame completes
with shared staging.
The runner writes `samples.csv.gz`, `percentiles.csv` and `setup.csv`.
See [upload measurements and limits](../docs/benchmarks/staging.md#milestone-6g2-upload-strategies-and-staging-budgets).

For [8.4](../docs/benchmarks/upload-budgets.md) run the
[scheduled quota comparison](vrx/gpu/graph/README.md#scheduled-uploads)
and [native placement controls](external/README.md#recorded-and-live-uploads)
separately. For small writes use GNU ld on x86-64, a checkout containing
`1496235` and an available CPU set. Run from the repository root.

```bash
out=$(mktemp -d)
CPUS=0-7 bash benchmarks/vrx/cpu/writes.sh "$out/workers"
python3 -B benchmarks/tools/upload_budgets.py workers "$out/workers" > "$out/summary.csv"
```

The worker runner reuses one ordinary descriptor per worker. It varies
the entry addresses of both allocation functions and verifies them with
`nm`. The `known` build removes only descriptor predicates in a temporary
copy for this fixed valid input. Keep all checks enabled in VRX.

### Instance allocation

The [7H.2 comparison](vrx/cpu/allocation.sh) uses the probe archived at
`561ae26`. To measure allocation and checked owner lookup in the working
library for 10k sequential and permuted reads, run the [current probe](vrx/cpu/vrx_allocation.c).
It excludes writes, recording and replay.

```sh
out=$(mktemp -d)
cc -std=gnu11 -O2 -Wall -Wextra -Werror -Ivendor/vrx/{include,src/rendering} \
    benchmarks/vrx/cpu/vrx_allocation.c vendor/vrx/src/rendering/resources/{frame_allocator,registry,upload,transient}.c \
    $(pkg-config --cflags --libs sdl3) -o "$out/owners"
"$out/owners" > "$out/owners.csv"
```

### External renderers

See the [five-path protocol](external/README.md#integrated-controls) for the
core, threading and scaling matrix.

## Historical experiments

Use a detached worktree with full history. For 6C–6G except 6G.3B use `ff6a675`, the
reorganized SDL runner before native Vulkan. For 7F.1 use `74f110c`, which
includes the graph tools. Both retain the original data paths. The reports
identify the specific builds used for measurements. Keep outputs separate.

```sh
out=$(mktemp -d)
git worktree add --detach "$out/legacy" ff6a675f477aaab47f3110f05133eda7b23bef9b
(cd "$out/legacy" && bash benchmarks/run.sh --ordering > "$out/ordering.csv")
git worktree add --detach "$out/graph" 74f110c95dfa63592681fe383ed6f11fd420aa97
(cd "$out/graph" && bash benchmarks/run.sh --graph "$out/results")
# After finishing the experiments
git worktree remove "$out/legacy"
git worktree remove "$out/graph"
```

Unless a different tool is listed, use `bash benchmarks/run.sh` from the pinned root.
The [6C–6G instructions](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/README.md)
and [7F.1 instructions](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/README.md#graph-construction) cover dependencies and sample checks.
Set `FLECS_DIR` to the absolute Flecs checkout path for contention runs.

| Report | Options or tools |
|---|---|
| [6C validation](../docs/benchmarks/validation.md) | `--efficiency DIR` |
| [6D ordering](../docs/benchmarks/ordering.md) | `--ordering`, `--overdraw DIR`, `--depth-policies DIR` |
| [6E parallelism](../docs/benchmarks/parallelism.md) and [6F emission](../docs/benchmarks/emission.md) | `--parallel DIR`, `--emission DIR` |
| [6G.3A replay](../docs/benchmarks/replay.md) | `--gpu-replay DIR`, repeat with `VRX_REPLAY_AUDIT=1` for the audit |
| [6G.3B contention](../docs/benchmarks/contention.md#reproducing-the-contention-measurements) | `bash tests/vrx_baseline.sh` at `90840fa` with `--scheduling DIR` or `--gpu-scheduling DIR`. Use the [same checker for restored logs](../docs/benchmarks/contention.md#archived-sweeps). |
| [6G.4 policies](../docs/benchmarks/policies.md) | `--gpu-policies DIR` |
| [6G.5 memory](../docs/benchmarks/memory.md) | `--gpu-memory DIR` |
| [6G.6 regression](../docs/benchmarks/integrated.md) | `benchmarks/tools/vrx_unique.sh`, `benchmarks/tools/vrx_regression.py` |
| [7F.1 construction](../docs/benchmarks/graph.md#graph-construction-and-storage) | `--graph DIR` at `74f110c` |

The [7F.2 comparison](vrx/gpu/graph/README.md) remains available from the
current checkout as `--execution DIR`. Its builder extracts both graph
fixtures and all candidate patches from `74f110c`.

For [plan reuse](vrx/gpu/graph/README.md#plan-reuse), follow the
[8.1.3 collection and replay commands](../docs/benchmarks/reuse.md#reproduction).
Run the allocation audit separately from the timed graph and shared-input windows.
