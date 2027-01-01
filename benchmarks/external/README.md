# External Vulkan comparison

Each process owns one device and one scene. Prepare the 6G grid or run the
6H Flecs update, extraction and projection before starting the renderer clock.
All renderers receive the same visible slots and 20-byte vertices, local
16-bit indices, 64-byte transforms and one 16-byte indirection per instance.
The shader observes only the matrix, vertex color and sampled material.

First use strict single-instance draws with three packed uploads. Then use
resident geometry and allow instancing and opaque grouping. Preserve UI
painter order. Compare full offscreen images against the strict VRX run.
Require native indexed draws, instances, copy regions and transfer bytes to
agree with the workload. Keep startup and readbacks outside warmed timing.
Use three frame slots, one renderer thread and no presentation. Measure
latency through device idle separately from continuous completion intervals.

## Reproduction

Run from the repository root on Linux x86-64 with GCC and G++, Python 3.10+,
Bake, SDL3, Vulkan and X11 development files. The loader must support
`VK_ADD_LAYER_PATH`. Use a timestamp-capable physical device and a display
for SDL. Use the same GPU for all runs. The following pins the source
revisions used for the [report](../../docs/benchmarks/external.md).
The bgfx API and shader format depend on the revision.

```sh
deps=$(mktemp -d)
fetch_revision() {
    git init -q "$deps/$1"
    git -C "$deps/$1" fetch --depth 1 "https://github.com/$2/$1.git" "$3"
    git -C "$deps/$1" checkout --detach FETCH_HEAD
}
fetch_revision bx bkaradzic 7aa5c5952b9224b3d4ab8724c7929a033abc53c7
fetch_revision bimg bkaradzic 8ac8ecf85671fb4923bf8e4ca53c1af38563298a
fetch_revision bgfx bkaradzic 480b30456b652d39d5bff0e2cdba07755f3bb910
fetch_revision flecs KenthJohan fa6554710d0ddf8b87282aadcad574202493f580
export BGFX_DIR="$deps/bgfx" FLECS_DIR="$deps/flecs"
make -C "$BGFX_DIR" .build/projects/gmake-linux-gcc
make -C "$BGFX_DIR/.build/projects/gmake-linux-gcc" -j10 config=release64 bgfx bx bimg
make -C "$BGFX_DIR" -j10 shaderc
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json bash benchmarks/external/run.sh "$deps/results"
python3 -B benchmarks/external/test_samples.py
python3 -B benchmarks/external/samples.py docs/data/vrx-6i | cmp - docs/data/vrx-6i/summary.csv
python3 -B benchmarks/external/samples.py docs/data/vrx-6i/initial --initial | cmp - docs/data/vrx-6i/initial/summary.csv
```

Set `VK_DRIVER_FILES` to the target ICD on other systems. An existing sibling
`../flecs` is the default when `FLECS_DIR` is unset. Verify the pinned
`distr/flecs.c` SHA-256 against
`98cec3e472e3e262a3391cd7297cbfbc1b45629e3f49186cc2b7ffcbd95f9335`.
The [build](build.sh) compiles the shaders and links the measurement
layer into the experiment only. The [runner](run.sh) requires a fresh
directory and discards temporary images after verifying every comparison.

## Reading the evidence

Each block in `samples.log.gz` starts with mode, repeat, scene and API
indices, then the adapter, three image CRCs and setup and retained memory.
The [checker](samples.py) names the indices, pairs all CPU and GPU records
by ordinal, checks the expected configuration order, output and native work,
and prints nearest-rank percentiles. Use the raw log for paired analyses.
The first GPU end interval has no predecessor. Use only frames 6–106 for
throughput. Frames 107–207 measure isolated latency.

| Mode | Work |
|---|---|
| 0 matched | One immutable order, one draw per object and three dynamic copies |
| 2 automatic | VRX only, same packets and uploads with legal opaque sorting and batching enabled |
| 1 resident | Reuse geometry. VRX groups consecutive slots and compiles. SDL and bgfx build draw spans directly |
| 3 binned | VRX only, group the two opaque scenes with varying state before recording |

[Scene generation and clocks](main.c) use the [shared input contract](scene.h).
[SDL paths](sdl.c) use the grid assets and shared
[direct draw operations](../support/gpu/direct_draw.h). [bgfx](bgfx.c)
uses its own shaders and headless framebuffer. Reuse these inputs, physical
work checks and reference images for future comparisons. Keep API-specific
packing, binning, resource updates and submission inside the renderer clock.

## Renderer ownership

Use the same Flecs revision and GPU environment as above. The
[ownership runner](ownership.sh) needs no bgfx checkout. Run twice into
fresh directories to check repeatability.

```sh
out=$(mktemp -d)
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
bash benchmarks/external/ownership.sh "$out/first"
bash benchmarks/external/ownership.sh "$out/repeat"
bash benchmarks/external/ownership.sh "$out/rotation" --rotate
bash benchmarks/external/ownership.sh "$out/paired" --paired
python3 -B benchmarks/external/paired.py docs/data/vrx-6j/paired | cmp - docs/data/vrx-6j/paired/summary.csv
python3 -B benchmarks/external/samples.py docs/data/vrx-6j/rotation --ownership --rotate | cmp - docs/data/vrx-6j/rotation/summary.csv
python3 -B benchmarks/external/samples.py docs/data/vrx-6j --ownership | cmp - docs/data/vrx-6j/summary.csv
python3 -B benchmarks/external/samples.py docs/data/vrx-6j/repeat --ownership | cmp - docs/data/vrx-6j/repeat/summary.csv
```

Each full series runs matched and resident scenes four times. The additional
`--rotate` check runs unique meshes and materials in all six API orders. Reverse the order
on even runs. API 0 retains the 6I low-level frame, caller-owned command
list, tables and imported resident geometry. API 3 uses renderer handles and
calls compile and submit separately. API 4 uses the same handles and calls
end. The `--paired` check holds resident materials and renderer state fixed,
alternating APIs 3 and 4 every frame. After a strict reference process,
four processes start with 3, 4, 4 and 3. Five warm frames invert the
starting order for the 1,500 continuous and 1,500 drained observations.
[The paired checker](paired.py) splits them by parity.
The renderer paths share device borrowing, offscreen target, budgets,
setup copies and packet producers. All three report internal compile time
and attribute the remaining time after recording to submission, including
statistics access. The original 6I run times the outer compile call.

GNU linker wrapping counts calls to malloc, calloc, realloc and
posix_memalign by the linked executable inside setup and rendering.
Warm-up and steady totals exclude scene preparation, readbacks and dynamic
libraries. The checker also compares occupied T1, T2 and peak working bytes
per frame between paths. See the [6J report](../../docs/benchmarks/ownership.md).

## Direct Vulkan reference

The [6K.1 runner](native.py) uses the same scene, clocks and instrumented
Vulkan queue as the 6I controls. Build with the pinned dependencies above,
glslangValidator and the Khronos validation layer. Select one hardware ICD
and a display where SDL chooses BGRA8 UNORM.

```sh
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
out=$(mktemp -d)
bash benchmarks/external/build.sh "$out/build" --vulkan --controls
python3 -B benchmarks/external/native.py "$out/results" "$out/build"
python3 -B benchmarks/external/native.py "$out/placement" "$out/build" --placement
python3 -B benchmarks/external/native.py "$out/results" | cmp - "$out/results/summary.csv"
```

The independent [Vulkan renderer](vulkan.c) owns one graphics queue, three
fenced slots, one offscreen target and resident local-index triangles.
Direct paths keep matrices in input order and scatter only the index records.
On asteroids, material order visits the same bins and preserves each bin's
record offset. On unique meshes, address each packed buffer independently
by binding its slice or passing an element offset to the draw.

| Asteroid control | Change from mesh order with updated descriptors |
|---|---|
| material | Visit mesh bins by texture, then mesh |
| cache-material | Reuse immutable texture sets |
| cache-frame | Reuse storage and dynamic uniform sets per slot |
| cached | Reuse both groups |
| push | Replace the dynamic uniform with a four-byte vertex push constant |
| shader | Use the two position components and translation column explicitly |
| host-uniform | Move mapped uniforms from device-local to uncached host memory |
| uncached-upload | Use uncached host memory for frame staging instead of host-cached |
| local-upload | Stage directly in mapped device-local memory |
| local-copy | Pack into ordinary host memory, then memcpy into local-upload staging |
| slots | Give each slot a separate storage destination |
| broad | Widen the storage barriers to all commands |

The push case keeps four bound sets with an empty set 1. Its companion
shader uses the same record arithmetic. The shader-only case keeps the
uniform. Run audits, full-image comparisons and validation separately
from warmed timing. The direct Vulkan path is a benchmark dependency only.

Use Vulkan 1.1 or later with coherent host memory (cached and uncached)
and coherent host-visible device-local memory. The runner requires loader
layer diagnostics and synchronization validation. It checks all Vulkan
and SDL variants under validation, then audits native bindings and
readbacks in fresh processes. Only the time phase contributes percentiles.
The separate `--placement` matrix includes the two local staging cases.
Each case header gives phase, repeat, scene, API, mode and variant in that
order. API 5 is direct Vulkan. Image ordinals start at one.

Recheck the [published runs](../../docs/benchmarks/vulkan.md) and shader
header digests with the same shader compilers and build directory.

```sh
saved=docs/data/vrx-6k1
for d in "$saved" "$saved/repeat"; do
    python3 -B benchmarks/external/native.py "$d" | cmp - "$d/summary.csv"
done
python3 -B benchmarks/external/native.py "$saved/placement" --placement | cmp - "$saved/placement/summary.csv"
head -5 "$saved/shaders.sha256" | (cd "$out/build" && sha256sum -c -)
tail -2 "$saved/shaders.sha256" | sha256sum -c -
```

## Indexed indirect controls

Use the Vulkan controls build and the same pinned dependencies as the
[integrated controls](#integrated-controls). Run the audit first. Each
output directory must be fresh. The runner compares one draw per input,
instanced batches and CPU-generated indirect draws using the same packed
resident meshes, bound slices and shaders. Vulkan validation and image
inspection run in separate processes from timing.

Every frame must report the recording and submission costs. VRX must
report nonzero T1, T2 and peak bytes, emission within compile, and
validation plus replay within submission. Independent Vulkan reports
explicit zeros for these VRX-only fields. Only indirect runs time the
argument fill inside packing. The light layer omits native draw counters
and keeps device timestamps and transfer counters.

```sh
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
out=$(mktemp -d)
build=$out/final
mkdir "$out/base"
git archive 56a0bcb vendor/vrx benchmarks support/rendering | tar -xf - -C "$out/base"
(cd "$out/base" && bash benchmarks/external/build.sh "$out/previous" --vulkan --controls)
bash benchmarks/external/build.sh "$build" --vulkan --controls
python3 -B benchmarks/external/indirect.py audit "$build" "$out/audit"
python3 -B benchmarks/external/indirect.py audit "$out/audit/audit.log.gz"
for phase in time light; do
    python3 -B benchmarks/external/indirect.py "$phase" "$build" "$out/$phase"
    python3 -B benchmarks/external/indirect.py "$phase" "$out/$phase/samples.log.gz" | cmp - "$out/$phase/summary.csv"
done
python3 -B benchmarks/external/paired_tables.py --indirect "$out" "$out/pairs" previous final
for tag in previous final; do
    python3 -B benchmarks/external/paired_tables.py --indirect "$out/pairs/$tag" | cmp - "$out/pairs/$tag/summary.csv"
done
```

Use the same absolute `BGFX_DIR` and `FLECS_DIR` for both builds.
The [paired runner](paired_tables.py) alternates builds on direct-only
10k unique resident inputs (explicit and fresh graph) and 50k unique
dynamic inputs with one worker and competing simulation. Each of four
rounds measures both counter settings. Compare like trials by run and
phase. The [report](../../docs/benchmarks/driven.md#cpu-generated-indirect-draws)
distinguishes device completion intervals from host windows through drain.

## Integrated controls

| Path | Question |
|---|---|
| Direct SDL GPU | What does SDL cost for the selected bindings and commands? |
| VRX through SDL GPU | What do recording, compilation, validation and replay add or save? |
| Direct Vulkan | What changes with explicit native command recording? |
| VRX through Vulkan | What does VRX add or save relative to direct Vulkan? |
| bgfx through Vulkan | How does an independent renderer perform on equivalent output? |

- **Core matrix.** Repeat the five 6I scenes with matched physical work, then allow resident geometry and grouping. Report ordinary and producer-binned materials separately. Keep fixed asteroid bins alongside consecutive runs. Preserve strict UI order. Count logical inputs, native draws, instances, bindings, upload regions and bytes. Check full images against strict VRX and document legal work differences.
- **Upload placement.** Summarize regions and bytes by audited source and destination memory flag pair for each path. Compare the full breakdown with the selected baseline for that workload, path and device. Report changed or unknown placement separately from matched results. Keep the [6K.1 staging variants](../../docs/benchmarks/vulkan.md#staging-placement) as explicit controls.
- **Timing.** Reuse the [6I protocol](../../docs/benchmarks/external.md#method-and-limits) with fresh processes, one cold and four warm-up frames, 101 continuous and 101 individually drained frames. Alternate order and repeat small effects. Report P50/P95/P99, aggregate process CPU, preparation, renderer wall through submission, GPU timestamps, completed FPS, latency, setup, RSS and Vulkan allocations. Separate readbacks and validation runs. Flag short-series tails.
- **Counter overhead.** For small recording or replay differences that could change a T2 or backend decision, repeat the paired comparison in both orders with only the [per-draw counter](../support/gpu/vrx_gpu_time.c) disabled. Keep timestamps and copy counters active. Verify equivalent work in separate audits and report whether the CPU ranking holds.
- **Threading experiment.** Keep single-thread controls. Compare VRX worker recording and compilation against bgfx encoders and render-thread modes at matched total CPU budgets. Count coordinator and render threads, measure queue waits, drain outstanding work and report aggregate CPU. Repeat with fixed competing simulation and report tick tails. Use the results to select worker policies by workload.
- **Scaling experiment.** Sweep 1k, 10k, 100k and 1M inputs for repeated, mixed and unique geometry. Record capacity, resolution, visibility and overdraw. Keep useful work matched at each size. Report unsupported points and allocation failures. Identify where preparation, recording, replay or GPU time takes over.
- **Evidence.** Pin revisions and record hardware, driver, shader binaries, build flags and limitations. Save fresh samples separately and link reports from the [benchmark index](../../docs/benchmarks.md). Investigate repeatable regressions against paired controls before changing defaults.

One primary command buffer holds every pass of a rendered frame. Setup and
readback have no render passes. Pair one timestamp interval with each CPU
ordinal and check the number of pass starts separately. Audit every buffer
copy region in that recording by the complete source and destination memory
property flags. Sum region counts and bytes independently of the copy totals.
Compare every bucket with the selected device, workload and path baseline.
Unobserved bindings or device baselines are unknown. Changed and unknown
placements do not qualify as matches.

VRX uses identical explicit producer code and compile settings on both
backends. Slice binding is the control. First index changes only replay,
binding at byte zero and selecting an element within the validated slice.
Both controls keep base vertex and first instance zero. Check the effective
byte addresses independently of the image for the resident unique workload.

Use the dependency pins above, GNU patch, glslc, Vulkan 1.3 with dynamic
rendering and the Khronos validation layer. Allow enough memory for three
slots and a million independent draws. The selected RTX control requires
an 80 MB instance stream per slot. Run groups serially on an idle machine.
The [integrated runner](integrated.py) writes each group to a fresh path.
For `core`, `threads`, `scale`, `graphs` and `graph-repeat`, build the current
renderer and simulation with `--vulkan --controls`. See the [8C run](../../docs/benchmarks/temporal.md#reproduction).
Run the historical 6K.4 patch experiments below from revision `d4e8d1c`.
The first-index and fused patches depend on that private command layout.

```sh
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
out=$(mktemp -d)
bash benchmarks/external/build.sh "$out/build" --vulkan
bash benchmarks/external/ids.sh "$out/build"
for group in modes variants core bins scale threads; do
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" "$out/build"
done
for run in 1 2; do
    sleep 2 | "$out/build/simulation" "$out/alone-$run.csv"
    gzip -nc "$out/alone-$run.csv" > "$out/alone-$run.csv.gz"
    gzip -dc "$out/alone-$run.csv.gz" | cmp - "$out/alone-$run.csv"
done
```

The build keeps the library source intact and applies the
[old allocation choice](original.patch), [first index](first.patch) and
[combined instance base and draw](fused.patch) to separate copies.
The ID check uses the library test on all four builds. The layer counts
draws in `time`. In `light` it omits just that hook. Both retain timestamps
and copies. The separate `audit` and four-frame `probe` processes also
check T2 digests, native bindings and memory placement. The `validate`
processes use synchronization validation. Only time and light supply
performance observations.

| Group | Coverage |
|---|---|
| modes | Strict validation across scenes, reference and optimized two-pass image and work checks |
| variants | Full 207-frame audits, staging, addressing and private stream experiments, four runs per counter setting |
| core | Five scenes, dynamic and resident paths, producer grouping, draw order and staging controls |
| graphs | The same VRX core producers with explicit passes, fresh graphs and reused plans against sequential bgfx |
| bins | Fixed asteroid bins, four runs per counter setting |
| scale | Three resident geometry distributions from 1k through 1M inputs |
| threads | Strict 50k scenes, one, two or five application threads with and without competing simulation |
| history | [Graph-free frames against 6L and 6K](#graph-free-history), matched and resident across five scenes |

The case header lists phase, run, scene, input count, API, mode, binary,
variant, extra workers, render thread and simulation. Scene 5 is mixed
geometry. API 6 is native VRX. Even runs reverse trial order. Zero workers
uses the coordinator. With workers, the coordinator dispatches and joins.
For asynchronous bgfx include the dedicated render thread in the budget.
`window_cpu` measures aggregate process CPU ns including preparation and
the final drain across 101 continuous frames. Simulation samples use a
separate process and only whole ticks inside the monotonic window count.

Summary fields include per-run nearest-rank P50/P95/P99 in ns or bytes,
setup, RSS, live Vulkan allocations and completed FPS. Zero stage times
indicate an unused or uninstrumented stage. Each placement entry is
`source/destination/regions/bytes`. A plus joins buckets in a frame and a
vertical bar separates different observed frames. The RTX baseline is
device-specific. Select a measured baseline before comparing results on
another device. Preserve capacity notices in the log and omit those cases
from timing tables. Other execution or allocation failures stop the run.

For the [milestone 8 comparison](../../docs/benchmarks/integration-8.md),
run `graphs` like `core` with the `--vulkan --controls` build. The variant
column distinguishes explicit `slices`, `fresh` and `plan`. Use one render
group, one borrowed color target and one sampled version per possible
texture. Declare the same packed vertex, index and matrix arrays in both
graph paths. Include the one-time definition compilation in setup and
report it separately as `plan_ns`. Charge frame bindings and declarations
to the renderer. Compare native work across paths and T2 digests between
the graph paths. In fresh audits alone reserve the generation used by the
plan revision so frame handles match. Explicit passes have a different
begin command.
Use `graph-repeat` with that same build to repeat just the producer-binned
materials and asteroids cases and their resident sequential bgfx controls.

Replay [the saved comparison](../../docs/benchmarks/backends.md) without
a GPU or dependencies beyond Python. Omit the build argument to print a
summary without writing to the archive.

```sh
set -eo pipefail
python3 -B -m unittest discover -s benchmarks/external
for group in modes variants core bins scale threads; do
    saved=docs/data/vrx-6k4/$group
    gzip -cdf "$saved"/summary.csv* | cmp - <(python3 -B benchmarks/external/integrated.py "$group" "$saved")
done
```

## Persistent elements

Use the [integrated controls](#integrated-controls) build with the same
Flecs checkout and device. Run the [binding controls](../vrx/gpu/graph/README.md#binding-controls)
before interpreting the material results. Use a fresh directory for each run.

```bash
set -euo pipefail
src=benchmarks/external
out=$(mktemp -d)
bash "$src/build.sh" "$out/build" --vulkan --controls
bash "$src/elements.sh" "$out/trials" "$out/build"
for group in materials churn; do
    python3 -B "$src/elements.py" "$group" "$out/$group" "$out/trials" > "$out/$group.csv"
    python3 -B "$src/elements.py" "$group" "$out/$group" | cmp - "$out/$group.csv"
done
```

`materials` varies the number of declarations at fixed selection, then
holds all 256 imports fixed for ordinary and binned production. Compare
`current` page 0 (rebuild) with 1 (published descriptions) separately
for each producer. `churn` replays [Flecs destination runs](../flecs/tools/patterns.py).
Page 0 gathers every row. Pages 1, 8 and 64 fetch exact runs or their
union rounded to page boundaries. All three publish exact changed runs.
The runner checks every destination, instance address and image on
untimed frames. The last argument enables collection. Omit it to validate
the saved [8B runs](../../docs/benchmarks/elements.md) and regenerate CSV.

## Recorded and live uploads

Use the [integrated dependencies](#integrated-controls) and select the
display and ICD together. The [fixed-bin controls](../../docs/benchmarks/upload-budgets.md#native-placement)
use the RTX as device 0 in `nvidia-smi` and one Radeon clock source in
DRM sysfs. They require readable CPU frequencies. Keep the driver's name
as the last component of each fresh results directory.

```bash
out=$(mktemp -d)
bash benchmarks/external/build.sh "$out/build" --vulkan --controls
for driver in nvidia radeon; do
    export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/${driver}_icd.json
    if [[ $driver == nvidia ]]; then export SDL_VIDEO_DRIVER=x11; else unset SDL_VIDEO_DRIVER; fi
    python3 -B benchmarks/external/uploads.py "$out/$driver" "$out/build"
    python3 -B benchmarks/external/uploads.py "$out/$driver" > "$out/$driver/summary.csv"
done
```

The recorded path captures the first projection and each subsequent
binding change before setup. Applying those changes, building the bins,
packing matrices and checking submission all remain timed. The live path
updates and projects the Flecs world each frame. Keep `clocks.csv` with
`samples.log.gz`. The second invocation reads both and checks the device,
images, stream, native work, transfer routes and clock coverage.

## GPU intervals and upload placement

Use the [integrated dependencies](#integrated-controls), including the exact
shader and Flecs inputs. Select one supported ICD per process. The saved
[6L comparison](../../docs/benchmarks/placement.md) used the RTX 5080
and integrated RADV on the same host. Both exposed coherent mapped local
memory, cached and uncached host sources and device-local buffers. The
auditor checks the selected device baseline on both. Reject unsupported
memory choices at creation and record the failing variant separately.
Never substitute a different memory type for the requested experiment.

Build the unchanged control from `edb9e76` in a separate checkout.
Use an absolute path for `FLECS_DIR` if that checkout has no sibling Flecs.
Use the 6L runner and checker for both builds to classify Radeon core results.

```sh
out=$(mktemp -d)
# Use absolute dependency paths in each checkout.
export FLECS_DIR=$(realpath "${FLECS_DIR:-../flecs}")
export BGFX_DIR=$(realpath "$BGFX_DIR")
# In the control checkout
bash benchmarks/external/build.sh "$out/control" --vulkan
# In the 6L checkout
bash benchmarks/external/build.sh "$out/build" --vulkan
# Reconstruct the original experiment before the CPU regression fix.
mkdir "$out/sweep"
tar --exclude=.bake -cf - benchmarks vendor support | tar -xf - -C "$out/sweep"
patch -s -p1 -d "$out/sweep" < docs/data/vrx-6l/allocator/per-request.patch
(cd "$out/sweep" && bash benchmarks/external/build.sh "$out/experiment" --vulkan)
for driver in radeon nvidia; do
    export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/${driver}_icd.json
    mkdir "$out/$driver"
    VK_ADD_LAYER_PATH="$out/control" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing \
        "$out/control/compare" 6 3 3 "$out/ref" 0 slices time 50000 0 0 > "$out/$driver/initial.log"
    python3 -B benchmarks/external/integrated.py core "$out/$driver/core" "$out/control"
    bash vendor/vrx/tests/run.sh --placement
done
for group in fixed resident dynamic; do
    for driver in nvidia radeon; do
        VK_DRIVER_FILES=/usr/share/vulkan/icd.d/${driver}_icd.json \
            python3 -B benchmarks/external/integrated.py "$group" "$out/$driver/$group" "$out/experiment"
    done
done
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json \
    python3 -B benchmarks/external/integrated.py recheck "$out/radeon/recheck" "$out/experiment"
for driver in nvidia radeon; do
    VK_DRIVER_FILES=/usr/share/vulkan/icd.d/${driver}_icd.json \
        python3 -B benchmarks/external/integrated.py confirm "$out/$driver/confirm" "$out/build"
    python3 -B benchmarks/external/placement.py "$out/$driver" > "$out/$driver/comparison.csv"
done
```

The fixed group uses 1,000 material-ordered asteroid bins. The resident
group covers the other four scenes. Dynamic uses strict matched draws for
all five. Recheck repeats the matched asteroid group in isolation. Confirm
repeats the four native contenders with writer mappings resolved at frame
begin. For fresh comparisons use the same current build throughout and
omit the archived patch. Each experiment has four-frame image and work probes, separate
validation on the strict reference and Vulkan controls, and forward and
reverse timing runs. Keep the 207-frame protocol in each timing process.
The split layer adds a bottom-of-pipe timestamp immediately before the
first render pass. `pre_ns` includes queue stalls, copies, barriers and
any preceding target transition. `render_ns` runs through the final
command including any last transition. Their sum must agree with the
whole interval to within a tick conversion rounding error. Use `time`
for decisions and compare with `split` to quantify perturbation.
The `light` runs disable only draw counting on selected native cases.

| Native VRX variant | Producer storage | Generated records |
|---|---|---|
| slices | Regular staging | Regular staging |
| matrix-local | Local staging | Regular staging |
| record-local | Regular staging | Local staging |
| all-local | Local staging | Local staging |
| bulk-local | Regular staging then local staging, including geometry | Same |
| matrix-direct | Mapped destination | Regular staging |
| all-direct | Mapped destination | Mapped destination |
| bulk-direct | Regular staging then mapped destination | Same |

The range binary repeats the ownership search for every record. The
generation binary also checks matrix ownership before storing each record.
Every binary independently validates stored records at submission.
Direct Vulkan `local-slices` keeps slice bindings and mapped local staging.
Suffixes `shader`, `push` and `broad` change the vertex arithmetic, base
binding or storage barrier stages individually. The packed direct Vulkan
placement controls from 6K remain separate.

In the checked CSV, `host_regions` and `host_B` count **additional**
bulk host copies after packing. `direct_regions` and `direct_B` count
mapped destination updates, including bulk writes. A bulk direct update
contributes to both. Only `bytes + direct_B` gives total publication.
The copy breakdown is empty when there are no device copies. For native
VRX, staging and storage flags include the actual buffer bindings even
when no copy touches them. Zeros on other paths mean uninstrumented.
`vk_peak_B` is the maximum sum of live Vulkan allocation requests,
including setup. RSS is a post-drain observation. Host writes within
external libraries and physical bus traffic are outside the counters.

```sh
set -eo pipefail
for driver in radeon nvidia; do
    for group in core fixed resident dynamic confirm; do
        path=docs/data/vrx-6l/$driver/$group
        gzip -cdf "$path"/summary.csv* | cmp - <(python3 -B benchmarks/external/integrated.py "$group" "$path")
    done
    python3 -B benchmarks/external/placement.py "docs/data/vrx-6l/$driver" | cmp - "docs/data/vrx-6l/$driver/comparison.csv"
done
python3 -B benchmarks/external/integrated.py recheck docs/data/vrx-6l/radeon/recheck | cmp - docs/data/vrx-6l/radeon/recheck/summary.csv
```

## Graph-free history

After building the integrated controls with the same pins, run

```sh
bash benchmarks/external/history.sh "$out/build"
python3 -B benchmarks/external/integrated.py history "$out/history" "$out/build"
```

This adds the archived 6K and 6L executables to the current build. Use
the same audit, timing and light layers for all three binaries. Require
the same images, bindings, work and transfer breakdown per backend.
Check T2 digests within each opcode numbering and sizes across revisions. The 6K program predates peak allocation reporting. Its retained
Vulkan allocation count is still available. Keep placement variants
separate in the core comparison.

## Command validation history

Build the five archived VRX programs with
`bash benchmarks/external/history.sh BUILD validation`. Use a fresh BUILD
and the pinned Flecs distribution. Only the two VRX paths participate.
Run `python3 -B benchmarks/external/integrated.py validation OUT BUILD`
on the selected RTX device. Omit BUILD to recheck saved samples.
Match the resident 10k unique stream across opcode renumberings by
command kind and operands. Require identical generated records, strict
reference pixels, effective mesh addresses, bindings and transfer buckets.

Use the ordinary validator for every submission. The separate stage
runs repeat validation on the same sealed frame after the first timer
stops, before unmap and outside replay. No diagnostic result reaches
replay. Compare the extra walks with the uninstrumented trials in both
orders and with both draw counter settings.

Use the `layout` argument in place of `validation` for both commands to
repeat the diagnostic walks at four function entry offsets. This needs
GNU binutils on x86-64. The main validation and replay remain separate.
See [7H.1](../../docs/benchmarks/command-validation.md) for timing
boundaries, pairing and interpretation.

## Frame allocation comparison

Use `bash benchmarks/external/history.sh BUILD allocation` with a fresh
build directory. This builds pinned 7G and 7H.2, placing
the two actual validators at four offsets. Run
`python3 -B benchmarks/external/integrated.py allocation OUT BUILD`
and `python3 -B benchmarks/external/validation.py --allocation OUT/summary.csv`
for the paired differences. Both resident scenes keep 10k input packets.
The shared mesh batches in the compiler. See the [matrix control](../../docs/benchmarks/frame-allocation.md)
for affinity, flags, CPU probes and graph checks.

## Instance addressing comparison

The [7H.3 controls](../../docs/benchmarks/instance-addressing.md#reproduction)
keep 10k inputs, matrix bytes and mesh bindings fixed. The [builder](validation.sh)
uses disposable trees for the historical index and byte encodings, a next-owner
probe and checked owner IDs with and without independent selection checks.
Both owner variants use the [7H.3 layout](../../docs/benchmarks/instance-addressing.md#reproduction)
at `79c87b0` so the patches apply to the headers they were written for.
The [runner](instances.py) audits both modes before timing optimized frames.
The [report](instances/report.py) pairs by validator position, counter and run.

The [8.1.3 repeat](../../docs/benchmarks/reuse.md#reproduction) uses
`validation.sh BUILD reuse`, `instances.py reuse OUT BUILD` and
`instances/report.py OUT --reuse`. It pins all four historical builds and
times selection reservation and traversal separately from packet and
submission validation. Omit BUILD from the Python runner to replay the
saved evidence. The owner-only build is a measurement control.

## Early draw grouping

The [9B.2 experiment](../../docs/benchmarks/grouping.md) uses a separate
executable, a private compiler copy and an ID-observing shader. Use the
pinned dependencies [above](#reproduction), `glslangValidator` and
`spirv-val`. Keep the background GPU idle. The paths in this example
are fresh directories under one temporary root. Set the target ICD
and SDL video driver before collection.

```sh
set -e
o=$(mktemp -d)
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
mkdir "$o"/{base,before,disabled,after}
git archive cc82332 vendor benchmarks support | tar -xf - -C "$o/base"
cp -R "$o/base/." "$o/disabled/"
(
    cd "$o/base"
    bash vendor/vrx/tests/run.sh --equivalence
    bash benchmarks/run.sh --gpu
    bash benchmarks/external/build.sh "$o/old" --vulkan --controls
    for g in graphs core threads scale; do
        python3 -B benchmarks/external/integrated.py "$g" "$o/before/$g" "$o/old"
    done
)
bash vendor/vrx/tests/run.sh --equivalence
bash vendor/vrx/tests/grouping/variant.sh "$o/lib"
cp -R "$o/lib/src" "$o/disabled/vendor/vrx/"
(
    cd "$o/disabled"
    bash benchmarks/external/build.sh "$o/new" --vulkan --controls
    for g in graphs core threads scale; do
        python3 -B benchmarks/external/integrated.py "$g" "$o/after/$g" "$o/new"
    done
)
bash benchmarks/external/grouping.sh "$o/active" "$o/old"
for g in sweep repeat; do
    python3 -B benchmarks/external/grouping.py "$g" "$o/$g" "$o/active"
done
bash benchmarks/external/grouping.sh "$o/singletons" "$o/old" --singletons
python3 -B benchmarks/external/grouping.py order "$o/order" "$o/singletons"
for g in graphs threads; do
    python3 -B benchmarks/external/paired_graphs.py "$o/pair-$g" "$o/old" "$o/new" \
        --group "$g" --recheck "docs/data/vrx-9b2/pairs/$g.txt"
done
bash benchmarks/external/grouping-stages.sh "$o/stages"
python3 -B benchmarks/external/paired_graphs.py "$o/pair-stages" "$o/stages/before" "$o/stages/after" \
    --recheck docs/data/vrx-9b2/pairs/stages.txt
```

The runner finishes all image, buffer and rejection probes before its
first timing window. The `audit` group runs just the sweep probes.
The `repeat` group runs its own probes then removes draw counters for
four alternating orders. The `order` group requires the singleton build.
It compares mesh ordering with material ordering in both directions twice
while holding the packet count and T1 bytes constant. To replay the archived measurements without
a GPU, run the following from the repository root.

```sh
d=docs/data/vrx-9b2
for g in sweep repeat order; do
    python3 -B benchmarks/external/grouping.py "$g" "$d/$g"
done
for g in graphs core threads scale; do
    python3 -B benchmarks/external/specialization.py "$g" "$d/before/$g" "$d/after/$g" --replay
    python3 -B benchmarks/external/specialization.py "$g" "docs/data/vrx-12.4/after/$g" "$d/before/$g" --replay
done
for g in graphs threads; do
    python3 -B benchmarks/external/specialization.py "$g" "$d/pairs/$g/before" "$d/pairs/$g/after" \
        --replay --recheck "$d/pairs/$g.txt"
done
python3 -B benchmarks/external/grouping_stages.py "$d/pairs"
python3 -B -m unittest discover -s benchmarks/external
```

### Grouping review

The [9B review](../../docs/benchmarks/grouping-review.md#disabled-regression)
repeats the five disputed inputs on ordinary builds with no extra
substage clocks. For new measurements use the unchanged and disabled
builds above, the same device settings and fresh output directories.
Run the two series separately on an idle machine.

```sh
cases=docs/data/vrx-9b2/pairs/stages.txt
python3 -B benchmarks/external/paired_graphs.py "$o/pairs" "$o/old" "$o/new" --recheck "$cases"
python3 -B benchmarks/external/paired_graphs.py "$o/self" "$o/old" "$o/old" --recheck "$cases"
```

Replay the saved pairs and independently recompute the review from
the repository root without a GPU. The final comparison includes the
standard benchmark, disabled controls, three active series and the
permutation count. It needs Python 3.10 or later.

```sh
set -eo pipefail
d=docs/data/vrx-9b
for p in pairs self; do
    python3 -B benchmarks/external/specialization.py graphs "$d/$p/before" "$d/$p/after" \
        --replay --recheck docs/data/vrx-9b2/pairs/stages.txt
done
python3 -B benchmarks/external/grouping_review.py | cmp - <(gzip -dc "$d/checks/recomputed.log.gz")
```

## Isolate code placement

[14.3 results](../../docs/benchmarks/frame-recording.md#isolate-code-placement) ·
[Saved samples](../../docs/data/vrx-14.3/)

Use the [pinned dependencies](#reproduction) through building shaderc.
Keep the absolute dependency paths under `$deps`. The [original build](../../docs/data/vrx-9b2/checks/build-control.log.gz)
embedded that directory in Flecs and bgfx, and bx embeds its compilation
time in an assertion message. The following reproduces the release
manifest in a fresh directory. It maps compiler paths for the dependencies
only. Keep the historical path as a string, without writing there.

```sh
set -eo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
o=$(mktemp -d)
old=$o/release
map="-ffile-prefix-map=$deps=/tmp/grouping.XTPebwjJ"
SOURCE_DATE_EPOCH=1798721885 make -B -C "$BGFX_DIR/.build/projects/gmake-linux-gcc" \
    -j10 config=release64 CFLAGS="$map" bgfx bx bimg
mkdir "$o/control"
git archive cc82332 vendor benchmarks support | tar -xf - -C "$o/control"
(cd "$o/control" && sed "s|^cc -std=gnu11|cc $map -std=gnu11|" benchmarks/external/build.sh > mapped.sh &&
    bash mapped.sh "$old" --vulkan --controls)
(cd "$old" && sha256sum -c "$OLDPWD/docs/data/vrx-9b2/checks/old.sha256")
bash benchmarks/external/compact.sh "$o/pair" "$old" --placement > "$o/build.log" 2>&1
taskset -c 0-7 python3 -B benchmarks/external/compact_placement.py "$o/bins" "$o/pair" > "$o/run.log" 2>&1
python3 -B benchmarks/external/compact_placement.py "$o/bins"
```

The [pair builder](compact.sh)
pins the packet harness to `cc82332` and the private tree to `9af4e82`.
Check both rotated release executables against the original hashes before
using their symbol addresses as layout targets. Keep the two independent
build orders. Neither stage diagnostics nor compact inputs belong here.

Use only 50k producer-binned asteroids with a fresh graph on native
Vulkan. Keep the strict image reference untimed. Check both layouts
and arms before timing, including images, T2 digests, bindings, transfers,
draws, instances, T1, T2 and peak working bytes. Use the same release
objects in both placements. Verify shared function offsets in the final
executables. Stop if placement or physical work differs between arms.

Use four alternating candidate/base pairs interleaved with four
base/base pairs per layout as in 14.2. Reverse layout order on even
repeats. Compare within-repeat ratios of continuous compile medians.
Require the candidate median ratio to fall within the four self
ratios in **each** layout. Also require a slowdown at the private
placement with each arm fixed. For each arm, require both build orders
to have a median ratio above one and the four-pair median to exceed
the largest self slowdown in either layout. A noisy overlap alone cannot
clear the ordinary controls. Stop at this limit even if attribution is
uncertain. Replay the saved samples without a device as follows.

```sh
d=docs/data/vrx-14.3
python3 -B benchmarks/external/compact_placement.py "$d" | cmp - "$d/checks/replay.log"
```

## Whole-frame recording choice

[14.2 comparison](../../docs/benchmarks/frame-recording.md) ·
[Command checks](../../docs/work-equivalence.md#whole-frame-recording-choice)

Use the [pinned dependencies](#reproduction), GNU binutils, `patch`,
`glslangValidator` and `spirv-val`. Run from the repository root in Bash.
Use absolute paths to the dependency trees. Use a fresh output directory.
The original runs reused an existing manifest-verified `old` directory.
For a clean dependency build use the [path and timestamp controls](#isolate-code-placement)
through verification of `$old`, then continue below at the `cba5df1`
export after creating `$o/start`.

```sh
set -eo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
o=$(mktemp -d)
old=$o/old
mkdir "$o/base" "$o/start"
git archive cc82332 vendor benchmarks support | tar -xf - -C "$o/base"
(cd "$o/base" && bash benchmarks/external/build.sh "$old" --vulkan --controls)
(cd "$old" && sha256sum -c "$OLDPWD/docs/data/vrx-9b2/checks/old.sha256")
git archive cba5df1 vendor benchmarks support | tar -xf - -C "$o/start"
(cd "$o/start" && bash benchmarks/external/grouping.sh "$o/pre" "$old" --isolated)
taskset -c 0-7 python3 -B benchmarks/external/compact.py before "$o/controls" "$old" "$o/pre"
bash vendor/vrx/tests/run.sh --equivalence
bash vendor/vrx/tests/run.sh --vulkan-commands
bash benchmarks/external/compact.sh "$o/pair" "$old"
bash benchmarks/external/grouping.sh "$o/id" "$old" --isolated
diff -rq --exclude='*.o' "$o/pair/ab/choice/vendor/vrx/src" "$o/id/tree/vendor/vrx/src"
for probe in gate stages; do
    for layout in normal rotated; do
        d=$probe-$layout
        taskset -c 0-7 python3 -B benchmarks/external/compact.py "$probe" "$o/$d" "$o/pair"/{ab,ba}/{base,choice}/"$d"
    done
done
taskset -c 0-7 python3 -B benchmarks/external/compact.py choice "$o/choice" "$o/id"
for layout in normal rotated; do
    taskset -c 0-7 python3 -B benchmarks/external/compact.py confirm "$o/confirm-$layout" "$o/pair"/{ab,ba}/{base,choice}/"gate-$layout"
done
for layout in normal rotated; do
    taskset -c 0-7 python3 -B benchmarks/external/compact.py resolve "$o/resolve-$layout" "$o/pair"/{ab,ba}/{base,choice}/"stages-$layout"
done
python3 -B benchmarks/external/compact_summary.py "$o"
```

The pair builder verifies the normal release executable and compares the
independently rebuilt executables byte for byte. The two builds per layout
supply repeats 1–2 and 3–4 respectively. Keep the four binary arguments in
the order shown. The ID build exercises both formats on SDL and Vulkan
with serial compilation. The `--isolated` option builds the experimental
source tree outside production. Its implementation depends on the revision.
Recheck only SDL repeated plans and fresh Vulkan asteroid bins using the
original release executables, then both SDL plans with stage reporting.

The first experiment chose permissions per render group. To reproduce
that build, use a separate checkout of the 14.2 revision. From its root
run the following command and repeat the pair build through the ID
measurements in a new directory. Omit the confirmation runs.
The delta restores the earlier renderer and build scripts. The final
headless tests also exercise concurrent writers and missing markers.

```sh
gzip -dc docs/data/vrx-14.2/shared/per-group.patch.gz | patch --batch --fuzz=0 -p1
```

For strict replay without a device use the same commands without build
arguments. Check the summaries and the complete paired statistics.

```sh
set -eo pipefail
d=docs/data/vrx-14.2
python3 -B benchmarks/external/compact.py before "$d/controls"
for layout in normal rotated; do
    python3 -B benchmarks/external/compact.py confirm "$d/confirm-$layout"
    python3 -B benchmarks/external/compact.py resolve "$d/resolve-$layout"
done
for src in "$d/shared" "$d"; do
    for probe in gate stages; do
        for layout in normal rotated; do
            python3 -B benchmarks/external/compact.py "$probe" "$src/$probe-$layout"
        done
    done
    python3 -B benchmarks/external/compact.py choice "$src/choice"
    python3 -B benchmarks/external/compact_summary.py "$src" | cmp - <(gzip -dc "$src/checks/analysis.log.gz")
done
```

## Isolated compact recording

Use revision `cba5df1` for the following historical builds and commands.

[14.1 results and boundaries](../../docs/benchmarks/compact-recording.md) ·
[Command checks](../../docs/work-equivalence.md#isolated-compact-recording)

Use the [pinned dependencies](#reproduction), GNU binutils, `patch`,
`glslangValidator` and `spirv-val`. Run from the repository root in Bash.
The ordinary comparison requires the archived `cc82332` release hashes
and unchanged renderer sources. The original run reused the verified
`old` directory. To reconstruct the ID control from `4a9059d`, use the
same shader and harness with the ordinary renderer sources. The script
below substitutes only the step that normally builds the 9B.2 variant.

```sh
set -eo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
o=$(mktemp -d)
old=$o/old
mkdir "$o/base"
git archive cc82332 vendor benchmarks support | tar -xf - -C "$o/base"
(cd "$o/base" && bash benchmarks/external/build.sh "$old" --vulkan --controls)
(cd "$old" && sha256sum -c "$OLDPWD/docs/data/vrx-9b2/checks/old.sha256")
mkdir "$o/start"
git archive 4a9059d vendor benchmarks support | tar -xf - -C "$o/start"
(
    cd "$o/start"
    sed '/^bash vendor\/vrx\/tests\/grouping\/variant.sh/c\mkdir "$out/tree/vendor/vrx"; cp -R vendor/vrx/src "$out/tree/vendor/vrx/"; cp vendor/vrx/tests/grouping/early.h "$out/tree/vendor/vrx/src/"' benchmarks/external/grouping.sh >"$o/pre.sh"
    bash "$o/pre.sh" "$o/pre" "$old"
)
taskset -c 0-7 python3 -B benchmarks/external/compact.py before "$o/controls" "$old" "$o/pre"
```

Check ordinary execution first. The first pair must recover the original
executable byte for byte. Each layout uses one set of ordinary objects.
Only the linked arm adds the private front end. The second layout rotates
the renderer objects and reverses link order. Keep the uninstrumented
comparisons ahead of the additional stage reporting. The two self arms
run the exact same base binary. The two active producers run inside one
separate executable with logical IDs observable in the shader.

```sh
bash vendor/vrx/tests/run.sh --equivalence
bash vendor/vrx/tests/run.sh --vulkan-commands
bash benchmarks/external/compact.sh "$o/pair" "$old"
for probe in gate stages; do
    for layout in normal rotated; do
        d=$probe-$layout
        taskset -c 0-7 python3 -B benchmarks/external/compact.py "$probe" "$o/$d" "$o/pair/$d"/{base,linked}
    done
done
bash benchmarks/external/grouping.sh "$o/id" "$old" --isolated
cmp "$o"/{pair,id}/run/compact.o
taskset -c 0-7 python3 -B benchmarks/external/compact.py active "$o/active" "$o/id"
python3 -B benchmarks/external/compact_summary.py "$o"
```

To check the archived samples without a device, replay all labels, probes,
orders, frame checks and summaries, then compare the paired report.

```sh
set -eo pipefail
d=docs/data/vrx-compact
python3 -B benchmarks/external/compact.py before "$d/controls"
for probe in gate stages; do
    for layout in normal rotated; do
        python3 -B benchmarks/external/compact.py "$probe" "$d/$probe-$layout"
    done
done
python3 -B benchmarks/external/compact.py active "$d/active"
python3 -B benchmarks/external/compact_summary.py "$d" | cmp - <(gzip -dc "$d/checks/analysis.log.gz")
```
