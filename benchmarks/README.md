# VRX benchmarks

Run commands from the repository root. CPU experiments need a GNU C11 compiler,
pthreads, SDL3 development files and pkg-config. Python 3 checks the samples.
Use [library tests](../vendor/vrx/README.md#tests) for correctness in isolation.
See the [reports and retained controls](../docs/benchmarks.md) for experimental limits.

| Directory | Contents |
|---|---|
| `vrx/cpu/` | Compiler, resource and recording workloads with SDL doubles |
| `vrx/gpu/` | GPU workloads, replay probes and the bounded image comparison |
| [flecs](flecs/README.md) | ECS extraction, updates, simulation and replay audits |
| `support/` | Vulkan measurement layer, shared grid, simulation and shaders |
| `tools/` | Analysis, regression and comparison scripts |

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
between runs. A correctness mismatch fails the run. Compare the
original CPU snapshot in `docs/vrx-baseline.csv` with the registry results
in `docs/vrx-milestone-2.csv`, the upload results in `docs/vrx-milestone-3.csv`
phase ordering in `docs/vrx-milestone-4.csv` and phase planning in
`docs/vrx-milestone-5.csv`.
The mixed workload checks 8 MiB of vertices, 2 MiB of indices and 6 MiB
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

## Graph construction

Run `bash benchmarks/run.sh --graph DIR` with a fresh directory, local Git
history through 7E, GNU patch, tar, gzip and the Linux CPU prerequisites
above. The saved byte checks assume the x86-64 ABI. Use
`python3 -B benchmarks/vrx/cpu/graph/check.py DIR` to recheck the saved
samples. The [graph report](../docs/benchmarks/graph.md#graph-construction-and-storage)
defines the fixtures, variants and limits.

Compare archived 7B and 7E in temporary trees. Build each candidate from
7E with the same portable graph API. One persistent caller rebuilds the
shuffled descriptions in each process. Discard one warm-up and keep 101
timed trials per case, replaying the same seeds in forward and reverse
program orders. Use independent processes for uninstrumented wall time,
exclusive stage clocks and the allocation audit of trial zero. Check the expanded accesses, live order,
sorted reasons and diagnostics outside timing. Only analysis scratch may be
reset between builds. Keep each schedule and its declarations until the last
CPU reader finishes. Submission references still belong to the fence.

## Integrated graph execution

Use `bash benchmarks/run.sh --execution DIR` on a quiet GPU host.
The [execution instructions](vrx/gpu/graph/README.md) describe the pinned
builds, native audits, CPU controls and sample checker. Run the separate
[graph-free comparison](external/README.md#graph-free-history) with the
same device and driver as the five-path suite.

## GPU verification

The [Flecs render graph probe](vrx/gpu/asteroids/run.sh) compares the
pinned matrix example and the compact example at three window sizes in
both modes on both backends. Run the [offscreen measurements](vrx/gpu/asteroids/measure.py)
in its output directory to check the final images against the same controls.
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
These focused commands run separately from the eight CPU suites.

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

### Integrated regression evaluation

Use the [6G.6 reproduction sequence](../docs/benchmarks/integrated.md#method-and-reproduction)
to collect the paired controls. The [unique comparison](tools/vrx_unique.sh)
builds the archived pre-replay revision and the working tree separately,
then compares persistent CPU observations in ABBA order. The
[regression checker](tools/vrx_regression.py) compares stage distributions
only after matching physical work against the archived scaling and upload runs.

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
unused staging space, including its CPU cost and scratch. These last two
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
only before reservations, after slot retirement. Count a rejected
partition plan separately even if the frame completes with shared staging.
The runner writes `samples.csv.gz`, `percentiles.csv` and `setup.csv`.
See [upload measurements and limits](../docs/benchmarks/staging.md#milestone-6g2-upload-strategies-and-staging-budgets).

### Validation and recording experiments

On a joined frame, compare three permutations of the same packet pointers.
Only the order of visiting packets changes. Use separate runs for shared and
distinct slices of the same two registrations. Measure recording on persistent
workers with compiler clocks disabled. Separate packet traffic, identity
checks and shared pin publication from matrix filling and compilation.
Timing never changes which draws the production encoder accepts.

```sh
bash benchmarks/run.sh --efficiency /tmp/vrx-efficiency
python3 -B benchmarks/tools/vrx_efficiency.py /tmp/vrx-efficiency/{traversal,record}-{1,2}.csv
```

The runner saves two runs and `percentiles.csv`. Each group discards one
warm-up and keeps 101 samples. Traversal rotates sequential, shuffled and
material-sorted views of one immutable stream. Recording rotates raw writes
to test storage, frame identity checks, static checks with pinning and the
full indexed encoder on 1, 2, 4 and 8 persistent workers. Each kernel reports
the longest worker loop and dispatch through completion. These separate
measurements do not add up to encoder time. Use `--controls` for end-to-end
comparisons including matrix writes, compilation and the independent replay
check outside timing. See the [6C results](../docs/benchmarks/validation.md#milestone-6c-validation-and-recording-efficiency).

### Ordering experiments

The ordering harness varies logical ID spacing, worker order, phase count
and opaque state independently. Every strategy must validate sequentially,
check uniqueness across the whole phase and preserve logical ties within
every interval. Geometry may refine batch compatibility only after the
declared ordering constraints have been satisfied. Frame-local sequence
numbers carry no persistent object identity. Measure any extra identity or
bin maintenance in the experiment that needs it.

Compare complete compile calls on identical inputs. Include scratch
initialization, metadata, batching, table writes and command emission.
Check expanded instance records against an independently sorted sequence
outside timing. Compare standard T2 streams byte for byte between builds.

```sh
bash benchmarks/run.sh --ordering > /tmp/ordering.csv
python3 -B benchmarks/tools/vrx_ordering.py /tmp/ordering.csv
bash benchmarks/run.sh --overdraw /tmp/vrx-depth
```

The CPU matrix uses four arenas, 100,000 indexed inputs and one or four
opaque phases. Each group checks reference replay, warms one optimized
frame and saves 101 optimized calls. Pass multiple files to the summary
to check matching commands and footprints. For the standard byte comparison,
capture `list.buffer[0..head)` at trial zero before cancellation, using the
same process and scene order for both builds.

The depth probe requires SDL 3.4 or newer with Vulkan options, precise
occlusion queries and GNU linker wrapping. It attaches a depth target only
to the test pass and demo pipelines. Each run compares state-first ordering
with eight declared depth bands, verifies identical offscreen images and
divides actual passing samples by covered pixels. See the [6D measurements](../docs/benchmarks/ordering.md#milestone-6d-gathering-sorting-and-opaque-binning).

### Allocation and emission experiments

The emission series compares full compile calls on a sealed recording.
It measures elapsed wall time and process CPU across all persistent threads.
Keep process clock reads outside the wall interval. Compare normal builds
with compiler and dispatch timers disabled. Include all binding decisions,
sizing, reservation, table metadata, writer synchronization and pass changes
inside compilation. Compare both T2 and staging bytes after timing.
The [benchmark history](../docs/benchmarks/emission.md#milestone-6f-allocation-planning-and-t2-emission) records the variants.

```sh
bash benchmarks/run.sh --emission /tmp/vrx-emission
python3 -B benchmarks/tools/vrx_parallel.py /tmp/vrx-emission/emission-{on,off}.csv.gz
```

The runner rotates inline compilation (`serial`), automatic earlier stages
with inline emission (`front`), the same earlier stages with forced parallel
emission for two or more draws (`forced`), and the public policy (`auto`).
It tests 2, 4 and 8 persistent workers. Each group discards one warm-up and
saves 101 trials. `cpu_ns` retains the historical outer compile wall interval.
`process_ns` uses the process CPU clock around that interval. `assembly_ns`
sums allocation, instance generation and emission in each trial. Copy planning
is separate. `sizing_ns` and `writing_ns` measure the two dispatch barriers
including worker execution inside `emit_ns`. They are zero without those jobs.
The off build disables compiler and pool timers. The summary marks disabled
intervals unavailable. `capacity_B` includes unused list space retained from
reference warm-up. `peak_B` counts only occupied bytes as above.

### Parallel experiments

```sh
bash benchmarks/run.sh --controls /tmp/vrx-serial
bash benchmarks/run.sh --parallel-controls /tmp/vrx-workers
python3 -B benchmarks/tools/vrx_percentiles.py --paired /tmp/vrx-{serial,workers}/{on-1,off-1,on-2,off-2}.csv
bash benchmarks/run.sh --parallel /tmp/vrx-jobs
python3 -B benchmarks/tools/vrx_parallel.py /tmp/vrx-jobs/{mix,spread,scale,sweep}.csv
```

The paired CPU controls reuse the persistent recording pool for compilation
when requested. The historical `serial_ns` column still covers the outer call.
The separate jobs runner rotates strategies on one sealed recording and
reports compile-only `cpu_ns` including selection. It poisons generated bytes
before each call and checks the full staging and T2 images against serial
output after timing. Its serial and reference warm-ups check independent
logical order, records and bindings. The ordinary planning suite additionally
delays workers and forces failures. See the [6E results](../docs/benchmarks/parallelism.md#milestone-6e-parallel-phase-compilation)
for the workload definitions, overhead accounting and tails.

### Backend replay measurements

Run `bash benchmarks/run.sh --gpu-replay /tmp/replay` with the staging
benchmark prerequisites. The direct SDL comparison replaces only recording
after full validation. Both paths use the same frame slot, uploads, submit
and fence ownership. Strict single-instance draws keep the state sweep
unbatched. Pipeline changes invalidate all bindings. The separate
`VRX_BENCH_VALIDATION` build clocks successful commands including decoding,
grouping uniform pushes with bindings and pass boundaries separately from
uploads. Ordinary builds omit the inner probes.

Run `VRX_REPLAY_AUDIT=1 bash benchmarks/run.sh --gpu-replay /tmp/bindings`
separately to compare Vulkan pipeline, descriptor set, vertex and index
bindings. Exclude these instrumented frames from timing comparisons.

### Scheduling under contention

Run the Linux experiments from the repository root with a Flecs checkout
at `../flecs` or set `FLECS_DIR` to its root. Only the standalone simulation
links Flecs. The GPU series needs the same prerequisites as GPU scaling.

```sh
bash benchmarks/run.sh --scheduling /tmp/scheduling
bash benchmarks/run.sh --gpu-scheduling /tmp/gpu-scheduling
```

Compare sealed compile calls separately from continuous offscreen frames.
Run each series alone and with an independent eight-thread Flecs process
updating velocity, position and a matrix for 100k entities every tick.
Keep simulation data out of rendering. Use the same reference checks with
and without contention. The compiler experiment includes executor delays
and emission policy estimation in wall time. Report process CPU separately
from elapsed time and exclude the simulation process from compiler CPU.
Set VRX_INTEGRATED=1 for the alternating 16,384-packet four-worker
crossover or the inline and 2/4/8-worker GPU comparison. Bracket busy GPU
runs with standalone windows calibrated from idle and busy elapsed time.
The public dispatch policy remains unchanged. See the
[scheduling results](../docs/benchmarks/contention.md#milestone-6g3b-parallel-scheduling-and-flecs-contention).

### Mixed scenes and rendering policies

Run the Linux GPU experiments on the same physical device as the replay
and depth controls. Use fresh output directories.

```sh
bash benchmarks/run.sh --gpu-policies /tmp/policies
bash benchmarks/run.sh --depth-policies /tmp/depth
```

Cross both size orders with all four cyclic binding rotations. In strict unique
grids, change only direct SDL recording. Keep the three packed uploads,
uniform per draw, T1, compilation, validation and fence ownership. With a
fixed vertex or index binding at the slot's first mesh, select the mesh by
base vertex or first index respectively. This experiment assumes packed
equal strides and a shader that does not observe the vertex ID. VRX still
binds the declared slices and uses zero draw offsets. Check native binding
counts and effective addresses in separate untimed processes.

For mixed frames compare ordinary VRX with full compatibility checks after
the same ordering and proof work. A third arm (frame) skips local proofs
during ordering and retains the frame proof. Keep batching enabled throughout. Verify
expanded matrix order, interval boundaries, eligibility, native counts and
offscreen output against individual reference draws. Keep compiler stage
times inside the full frame interval. See the [policy measurements](../docs/benchmarks/policies.md#milestone-6g4-mixed-scenes-and-rendering-policies).

The depth series repeats the eight-band comparison at three resolutions
with the demo fragment shader and a dependent arithmetic workload. Compare
images within each resolution and shader. Use precise occlusion queries to count
depth-passing samples. These attachments and shader variants belong only
to the benchmark.

### Resource lifetime and memory stress

Set VRX_INTEGRATED=1 to repeat the identical 100k peak block eight
times in each process instead of varying size.

Run `bash benchmarks/run.sh --gpu-memory /tmp/vrx-memory` on Linux
with the replay prerequisites and Vulkan EXT_memory_budget. The probe
samples after submission and after device idle with the backend alive.
Each slot retains its full staging allocation. Count occupied partition
spans separately from the exclusive high offset and from capacity. Last
writes describe demand, even when completed slots have no live payload.

The SDL backend disables cycling on both transfer mapping and destination
uploads. A slot fence protects the whole transfer object and the matching
ranges of three shared GPU buffers. Cycling a destination could replace
the backing store for every slot and discard earlier partial writes.
Registry pins protect persistent allocations independently. See the
[frame and buffer lifecycles](../docs/architecture.md#current-frame-lifecycle).

The [memory report](../docs/benchmarks/memory.md) describes the
`samples.csv.gz`, `teardown.csv`, `cycling.csv` and `churn.csv` outputs.
The ordinary resource suite also checks delayed recompilation and slot
retirement with SDL doubles. Only the measurement build inspects private
worker sizes.

### External renderers

Run the [6I comparison](external/README.md) separately. Only this benchmark
requires bgfx. Both the original direct SDL replay control and the standalone
SDL renderer use the same native draw operations.
