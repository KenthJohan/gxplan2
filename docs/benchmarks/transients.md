# 8.3 Transient resource ownership and pooling

Verified 2026-12-25. Compare the working tree following `062eee9` (8.2.2) with independent
allocations in the same build. The [contract](../../vendor/vrx/README.md#transient-ownership-and-pooling)
makes ownership explicit on a reusable plan. The
[allocator](../../vendor/vrx/src/rendering/resources/transient.c) can reuse an
allocation only after the previous slot's last use on the same queue.
A submitted frame keeps its whole pool until completion. The
[lifecycle](../architecture.md#current-transient-storage) separates
publication of results from retirement of storage.

## Lifetime and output checks

The [fixture](../../vendor/vrx/tests/support/transient_images.h) compiles
one plan per storage policy with 13 transient slots. A copy and its render
consumer die together, leaving 11 live slots. Two frame uploads feed
five dispatches and two copies. Seven live render groups include an
intervening clear, compatible loads, an observable smaller attachment
and a draw from a transient vertex buffer with borrowed sampled views.

- Two consumers read buffer 2 before buffer 5 can reuse it. Buffer 3's
  last internal consumer copies to 6. The export of 3 reaches exit, so
  the later writer of 7 must use different storage. A separate
  [partial update](../../vendor/vrx/tests/transients.c) preserves inherited
  bytes and checks active bounds even with no live work.
- Attachment 11 survives an intervening render to 12 and remains an
  output. Attachment 13 is smaller. Only 12 can back 14. The case checks
  SDL object identity and Vulkan memory identity directly. The vertex
  read ends at logical step 13 with separate passes and extends to step
  14 when merged. The exported values survive through step 15.
- Each sequence submits three frames before reading any of them. Every
  active word in all five buffers is checked against the inputs. Every
  pixel in the first image must be red. The second must contain yellow
  coverage against blue and match the independent image byte for byte.
  An intermediate image never publishes. A retired output key expires.
- Declaring an imported or duplicate slot, presenting a transient image,
  or loading another attachment's output fails setup. Duplicate and
  oversized resizes, invalid fixed ranges and a caller binding to an owned
  slot fail compilation. An altered T2 target fails before unmap.
  Inserting an extra vertex bind to a culled buffer before the correct
  bind initially reached the test's submission sentinel. The registry
  had accepted the logical descriptor without backing. Frozen lookup now
  requires native storage, while setup can still check dead declarations.
  Restoring either stream allows submission on the same slot.
- [SDL doubles](../../vendor/vrx/tests/transients.c) exercise allocation
  failure and retry, cancellation, skip, failed acquisition, unsuccessful
  waits and unfenced submission. The [Vulkan test](../../vendor/vrx/tests/vulkan.c)
  mixes transient images and frame color, then omits presentation on two
  following frames. A failed present retains aliases without publishing
  outputs. A failed wait or idle drain cannot release the affected slot.

## Capacity

[Per-frame samples](../data/vrx-83/memory.csv) use bytes at successful
compilation. Each sequence has nine frames with three in-flight slots.
The active data length `n` is 128, 64, 256, 256, 64, 128, 64, 128 and
256 B. The scratch image side `s` is 16 except on zero-based frame 3,
where it is 32. Each large image is 64 × 64 × 4 B. These are deterministic
storage checks without timed warm-ups.

| Per nine-frame sequence | Independent | Pooled |
|---|---:|---:|
| Peak simultaneous logical bytes | 34,072 | 34,072 |
| Peak capacity bound to one frame | 54,808 | 38,168 |
| Peak newly allocated in one compile | 54,808 | 35,096 |
| Total new capacity over nine compiles | 462,936 | 110,728 |
| Peak capacity retained across all three slots | 157,128 | 107,400 |
| Hits / misses | 0 / 99 | 60 / 39 |
| Extra image aliases on SDL GPU / Vulkan | 0 / 0 | 0 / 9 |

The maximum live set is five data buffers, the 24 B vertex buffer and two
large images. Independent capacity is `6n + 24 + 3 × 16384 + 4s²`. A pooled
frame needs five data buffers at the high-water length of that frame slot,
the vertex buffer, two large images and the exact scratch dimensions.
At frame 3 only five larger buffers and the replacement image cost new
capacity (5,376 B). Frame 5 binds 128 B per data buffer while retaining
256 B each, with no allocation. Both frames reuse the original plan.

Pooling cuts peak bound capacity by 30.4% and peak retained capacity by
31.6%. Eighteen hits come from disjoint uses within frames and 42 from
retired capacity. Misses count new backing allocations. Native Vulkan
creates a separate alias image and view each frame, with an availability
dependency before its initial layout transition. SDL uses ordered passes
on one texture without cycling. Buffers reuse native objects on both paths.
No result here measures device heap residency, driver padding, allocation
latency or a frame-rate gain from pooling.

[Host sizes](../data/vrx-83/metadata.log) are GCC x86-64 `sizeof` values.
Each retained capacity uses 56 B of allocator metadata, each Vulkan color
object 48 B. The plan stores a 16 B declaration and a 40 B use record per
choice. Each frame slot has 48 B of state plus 48 B per binding at the
largest declaration count seen. These exclude host allocator overhead,
temporary placement tables and native driver objects.

## External controls

The [five-path comparison](../../benchmarks/external/integrated.py) ran
in both orders with 101 measured frames per window and independent probes
for work and images. Median draw counts, T1, T2, copy regions and transfer
bytes matched [8.2.2](../data/vrx-822/), [7F.2](../data/vrx-7f2/) and
[6K.4](../data/vrx-6k4/) in all 344 windows. The table gives median ratios
of completed FPS for matched **explicit VRX** workloads on RTX.
Every pair lists SDL GPU first and native Vulkan second.

| Group | Windows | Relative to 8.2.2 | Relative to 7F.2 | Relative to 6K.4 |
|---|---:|---:|---:|---:|
| [Core](../data/vrx-83/core/summary.csv) · [samples](../data/vrx-83/core/samples.log.gz) | 142 | 0.999 / 0.996 | 0.959 / 0.948 | 0.988 / 0.978 |
| [Threads](../data/vrx-83/threads/summary.csv) · [samples](../data/vrx-83/threads/samples.log.gz) | 88 | 0.986 / 0.983 | 0.947 / 0.938 | 0.974 / 0.968 |
| [Scale](../data/vrx-83/scale/summary.csv) · [samples](../data/vrx-83/scale/samples.log.gz) | 114 | 1.002 / 0.998 | 0.956 / 0.911 | 1.000 / 1.000 |

Core also matched [6L](../data/vrx-6l/nvidia/core/) on work, with FPS
ratios of 0.978 / 0.967. Direct Vulkan and bgfx core ratios against 8.2.2
were 1.005 and 0.994. With 50k resident asteroids, 1,000 draws and 4 MB
transferred, ordinary VRX reached 543–545 / 550–577 FPS, direct paths
573–604 / 594–599 and sequential bgfx 530–533. The producer-ordered
controls reached 589 / 605–614 direct and 556–561 on bgfx.

With one million unique draws and 80 MB, VRX reached 1.46–1.47 / 6.45 FPS
against 1.64–1.66 / 8.58–8.62 direct. The 65,535-draw bgfx limit excludes
100k and 1M unique and 1M mixed. Cold latency, setup, GPU duration,
latency tails and competing simulation results remain separate in the
summaries. The harness has no matched frame-local or reusable graph
workload for bgfx. The graph checks below use different inputs.

The explicit builds predate the final check for a culled transient vertex
binding. They use only the ordinary registry indices, which take the same
lookup path. Some windows overlapped host builds or offscreen Radeon tests.
The comparisons track existing paths and cannot isolate a pooling cost.

## Shared checks

The [full suite](../data/vrx-83/gpu.log) and the additional Radeon offscreen
runs checked both compiler modes, both pass policies and both backends.
The [memory table](../data/vrx-83/memory.csv) contains 144 rows per device.
The two devices matched row for row. All eight Vulkan placements passed in
both modes on [RTX](../data/vrx-83/nvidia.log) and
[Radeon](../data/vrx-83/radeon.log). Window coverage is on RTX.
All 19 CPU suites passed with
[ASan, leak detection and UBSan](../data/vrx-83/sanitized-all.log)
and with [separate passes](../data/vrx-83/separate.log). The
[build checks](../data/vrx-83/checks.log) include the Bake targets, Flecs
controls, all three examples on both backends, header installation, lint,
type checks, shaders, include direction and documentation.

The [graph audit](../../benchmarks/vrx/gpu/graph/current.sh) checks 13
scenes using [frame-local recording](../data/vrx-83/graph/audit.csv)
and [reused plans](../data/vrx-83/graph/plan.csv). Both matched
[8.2.2](../data/vrx-822/graph/) byte for byte, including the
[output hashes](../data/vrx-83/graph/outputs.sha256),
[shaders](../data/vrx-83/graph/shaders.sha256),
[48 chain cases](../data/vrx-83/graph/chains.csv) and
[chain hashes](../data/vrx-83/graph/chains.sha256). The audit also checks
the [7H streams](../data/vrx-7h4/graph/) and
[7F.2 normalization](reuse.md#counting-builds-and-checking-execution).
Those controls use their original bindings. They isolate changes to
existing recording paths from the new transient fixture.

The [first graph audit](../data/vrx-83/initial-graph/) showed an extra
8 B in `compiler_B` per graph worker. The event log counted plan resize
requests in the array used to size frame-local declarations. Restricting
the array to declaration kinds restored the previous peaks. The explicit
external runner also predates this change and bypasses graph recording.

### Standard controls

The [standard harness](../../benchmarks/README.md#cpu-baseline) measures
explicit begin through compile, including recording and worker joins.
It selects the median trial of five after one warm-up, or 101 trials
for two-draw cases. All 32 workloads preserved work, peak, commands and
uploads against both the unchanged run and the
[8.2.2 repeat](../data/vrx-822/repeat.csv). CPU columns are median ratios
over matching cases. [M1](../data/vrx-baseline.csv) shares 22 cases, has
different setup and upload accounting and lacks a graph baseline.

| CPU and demo | CPU / unchanged | CPU / 8.2.2 | CPU / M1 | Median GPU | Median paced CPU |
|---|---:|---:|---:|---:|---:|
| [Before](../data/vrx-83/before.csv) · [demo](../data/vrx-83/before.log) | 1.000 | 1.004 | 0.754 | 8.368 µs | 15.33 ms |
| [After](../data/vrx-83/after.csv) · [demo](../data/vrx-83/after.log) | 1.004 | 1.013 | 0.764 | 7.392 µs | 12.67 ms |
| [Repeat](../data/vrx-83/repeat.csv) · [demo](../data/vrx-83/repeat.log) | 1.007 | 1.010 | 0.791 | 7.680 µs | 11.61 ms |

The repeat recorded 100k unique optimized draws on one worker at 15.09 ns
per input and compiled them at 29.88 ns per input. Each emitted one draw
with 80 B T1 and 68.00124 B T2. Peak working bytes were 31,200,268.
All 8 MB transferred were useful, with 100,001 requests combined into
one copy. Four workers recorded identical inputs 3.15× faster than one.
Each demo matched 480,000 pixels. The twelve swapchain frames had three
regions and 148 B each. GPU timestamps cover command buffers. CPU timing
includes presentation waits. Prior GPU medians were
[9.040 µs at 8.2.2](passes.md#shared-checks) and
[10.048 µs at M1](early.md#1-establish-correctness-and-performance-baselines).
The short runs cannot establish latency tails.

### Mixed upload timing

[Paired CPU samples](../data/vrx-83/cpu/) alternate which binary runs
first, using the same two builds for 12 rounds. The median of the 32
per-case ratios in each round ranged from 0.983 to 1.012. The four-worker
reference painter and three two-draw cases exceeded 5% overhead in both
standalone runs. Their median paired ratios were 1.001–1.021.

The optimized 16 MiB mixed upload took longer in nine of twelve pairs.
Its median elapsed ratio was 1.119 after four pairs and 1.084 after twelve.
The median recording ratio was 1.083 and the compile ratio was 1.000.
The elapsed ratio varied from 0.740 to 1.287, with medians of 1.157 when
the new build ran second and 1.030 when it ran first. Reference mode
gave 0.997. The explicit test has no transient resources. Identical
work, commands and bytes rule out extra transfer volume. The
[recording slowdown](../../TODO.md#follow-up-from-83) remains open
because the controls do not isolate its cause.

## Reproduction

Linux x86-64, Ryzen 7 7800X3D, GeForce RTX 5080 (620.73.04), integrated
Radeon (RADV), SDL 3.5.0, Vulkan 1.4.357 and GCC 15.3.0. Use the
[external prerequisites](../../benchmarks/external/README.md#integrated-controls)
and a full Git checkout. Run the pre-change standard control on a rebuilt
`062eee9` checkout. Run the following in the current tree. Bake uses debug
builds. The C tests and graph audit use GNU C11, `-O2 -Wall -Wextra -Werror
-pthread`. Use a fresh directory and keep timed runs sequential.

```bash
set -euo pipefail
out=$(mktemp -d)
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
export SDL_VIDEO_DRIVER=x11
bake rebuild
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash format.sh --check
bash benchmarks/external/build.sh "$out/external" --vulkan --controls
for group in core threads scale; do
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" "$out/external"
    python3 -B benchmarks/external/integrated.py "$group" | cmp - "$out/$group/summary.csv"
done
bash vendor/vrx/tests/run.sh --gpu | tee "$out/gpu.log"
bash vendor/vrx/tests/run.sh --placement
env -u SDL_VIDEO_DRIVER VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json \
    bash vendor/vrx/tests/run.sh --placement
bash examples/smoke.sh
bash benchmarks/vrx/gpu/graph/current.sh "$out/graph"
for file in audit.csv plan.csv outputs.sha256 shaders.sha256 chains.csv chains.sha256; do
    cmp "$out/graph/$file" "docs/data/vrx-822/graph/$file"
done
bash benchmarks/run.sh --gpu > "$out/after.out"
bash benchmarks/run.sh --gpu > "$out/repeat.out"
```

For Radeon offscreen coverage build both `ids.c` variants from the
[test runner](../../vendor/vrx/tests/run.sh) omitting `-DVRX_TEST_WINDOWS`
and its two acquisition wraps. Run with the Radeon ICD, unset
`SDL_VIDEO_DRIVER` and set `VK_LAYER_VALIDATE_SYNC=1`. Record the combined
output as `radv.log`. Reject any validation error, VUID or synchronization
hazard. Rebuild the memory table from the test output as follows. Mode 0
is optimized, mode 1 reference. The merged and pooled columns use 1 for
enabled.

```bash
{
    head -1 docs/data/vrx-83/memory.csv
    sed -n 's/^transient,/rtx,/p' "$out/gpu.log"
    sed -n 's/^transient,/radeon,/p' "$out/radv.log"
} | cmp - docs/data/vrx-83/memory.csv
```

Use the [8.2.2 CPU profiles and pairing commands](passes.md#reproduction)
with `062eee9` for the previous build and `current` for the new build.
Run the alternating loop over rounds 1–12.
Compile the library translation units separately before linking each
test. A preliminary sanitizer build combined objects with `cc -r`, which
resolved internal calls before the linker wrappers could count them.
For the metadata probe, include `resources/transient.c` and
`backend/vulkan/internal.h` from the source directory in one translation
unit and print the listed sizes. Use `-ffunction-sections -Wl,--gc-sections`
to discard unused functions.
