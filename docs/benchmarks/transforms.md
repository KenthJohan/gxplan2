# 8.2.1 Validate array transforms before pass merging

Verified 2026-12-25 against `5c2454f`, the unchanged 8.1.3 library.
**Submission now rejects a wrong effective model matrix before unmap.**
The check costs 64 B per emitted graph array draw. With 100k draws sharing
one matrix, completed throughput fell in all 32 paired comparisons.
Pass merging stayed disabled.

## Rejection and retry

The [8.1 probe](dynamic-lists.md#array-transform-validation) changed 624
pixels by exchanging two valid pushes. The validator tracked only whether
a push existed. The [compiler](../../vendor/vrx/src/rendering/compiler/instances.c)
now copies the model from each ordered array packet before emission. The
[validator](../../vendor/vrx/src/rendering/backend/validate.c) compares the most
recent push in the pass and pipeline with the next recorded matrix at
**every array draw**. A repeated value can omit a push. It still consumes
one expected matrix. The [draw contract](../../vendor/vrx/README.md#draw-contract)
applies to fresh graphs and plan frames.

| Test | Result |
|---|---|
| [Same vertex binding across an overwrite](../../vendor/vrx/tests/support/compute_images.h) | Groups 8 and 12 drew the same three vertices, with two instances each. A scheduled copy or dispatch replaced row 0 with row 1. Exchanging only the two 64 B matrix payloads failed with IDs, geometry, draw counts and overwrite intact. |
| Inherited state | The first group drew with Y scales 2, 1, 1. Removing the second push left scale 2 and failed. The original two pushes for three draws passed. |
| [Exact bytes](../../vendor/vrx/tests/dynamic.c) | Flipping each of 16 sign bits separately, including positive to negative zero, failed without a fence. Fresh and parallel plan lists matched through empty frames, growth to 16,384 draws and shrinkage. |

The [RTX suite](../data/vrx-821/gpu.log) covered both recording paths,
both compile modes and SDL GPU and native Vulkan. For each overwrite it
ran an unmodified control and a corrupt stream for each matrix case.
All 32 corrupt streams failed with the matrix diagnostic, the same mapped
slot and no pending work. A test callback would abort on entry to native
submission. Restoring the list without recompiling succeeded. Every
control and retry matched the full 64 × 64 RGBA reference and all 24 B
of final vertex data.

The separate [graph audit](../../benchmarks/vrx/gpu/graph/current.sh)
ran 13 scenes per backend, mode and path. [Fresh](../data/vrx-821/graph/audit.csv)
and [plan](../data/vrx-821/graph/plan.csv) each matched their
[8.1.3 controls](../data/vrx-813/graph/) outside occupied compiler bytes
and retained graph capacity. All [263 output hashes](../data/vrx-821/graph/outputs.sha256)
and [shader hashes](../data/vrx-821/graph/shaders.sha256) matched.
Commands, generated tables and decoded references reproduced the
[7H archive](../data/vrx-7h4/graph/). The audit also checked the
[7F.2 comparison](reuse.md#counting-builds-and-checking-execution)
and retirement.

## Storage

The [56 B geometry and state selection](dynamic-lists.md#selection-and-memory-cost)
remains common to all emitted graph draws on x86-64. Array draws now use
120 B total for independent validation. Indexed draws keep their existing
per-input selections. Explicit frames add no snapshots.

| Workload | 8.1.3 bytes | 8.2.1 bytes | Increase |
|---|---:|---:|---:|
| One array draw, occupied compiler bytes, fresh / plan | 4,136 / 2,888 | 4,200 / 2,952 | 64 |
| 100k array draws, occupied compiler bytes, fresh / plan | 36,803,768 / 36,802,520 | 43,203,768 / 43,202,520 | 6,400,000 |
| 100k array draws, retained compiler capacity, fresh / plan | 27,121,412 / 27,120,388 | 33,521,412 / 33,520,388 | 6,400,000 |
| First fresh graph after 100k, retained graph capacity only | 19,202,344 | 25,602,344 | 6,400,000 |

The [timing processes](../data/vrx-821/paired/windows.csv) start each
scene on a new renderer. Their [retained capacity](../../benchmarks/vrx/gpu/graph/intervals.h)
includes T2 and compiler buffers. The [audit](../../benchmarks/vrx/gpu/graph/audit.h)
uses one renderer through the sequence and reports graph capacity separately.
It retained the 6.4 MB peak even through the explicit scene. The fixed
[upload plan](../../vendor/vrx/src/rendering/resources/upload.h) grew from 344 to
360 B once per allocator, outside both capacity counters. Neither counter
includes immutable setup plans, driver memory or allocator overhead.

## Submission cost

[Frame samples](../data/vrx-821/paired/frames.csv.gz) · [Window totals](../data/vrx-821/paired/windows.csv) · [Percentiles](../data/vrx-821/paired/summary.csv)

The [workload](../../benchmarks/vrx/gpu/graph/run.c) uploads 32 B, runs
one dispatch and draws its triangle once (`small`) or 100,000 times
(`reads`). Each draw uses the same matrix. Only the first needs a push.
Both builds emitted 136 B T1 per input and 288 or 1,200,276 B T2 per
frame respectively. Each plan process built one plan and one schedule.
The [checker](../../benchmarks/vrx/gpu/graph/transforms.py) verified
work counts, peaks, capacity deltas and final images against the controls.
The executable checked the last frame's generated vertex bytes after drain.

Four rounds reversed the entire case order on even rounds. Each of the
128 processes warmed up for 32 frames, drained and then ran 101 continuous
frames with a final drain. The archive keeps all 17,024 frames. The
[submit timer](../../benchmarks/vrx/gpu/graph/timing.c) surrounds
`vrx_renderer_submit`, including validation, unmap, replay and queue
submission. The validation timer surrounds only `vrx_validate_commands`.
The backend frame clock starts before slot waits and ends inside submit.
The outer submit timer ends after return, so its duration plus compilation
can exceed the backend interval (by 480 ns in window 44, frame 127).
Process CPU and completed FPS include the final drain. Vulkan timestamps
measure device command buffers separately. Public inspection, setup and
readback stay outside timing.

**100k draws.** Times are ns per emitted draw, calculated from each
frame interval divided by 100,000. Arrows compare 8.1.3 with 8.2.1.
Take the median across four windows of each nearest-rank percentile.
The last two columns instead pair by round first, then take the median
of the submit P50 differences and the completed FPS changes computed from
elapsed time. The P95 and P99 columns cover the new build.

| Backend | Mode | Path | Validation P50 | Submit P50 | Submit P95 | Submit P99 | Paired Δ ns | Paired FPS |
|---|---|---|---:|---:|---:|---:|---:|---:|
| SDL | Optimized | Fresh | 7.23 → 9.45 | 29.00 → 31.21 | 32.56 | 33.49 | +2.13 | −3.32% |
| SDL | Optimized | Plan | 7.21 → 9.35 | 29.40 → 31.33 | 33.06 | 33.27 | +1.80 | −2.66% |
| SDL | Reference | Fresh | 7.24 → 9.50 | 29.20 → 30.93 | 32.28 | 32.74 | +1.93 | −2.65% |
| SDL | Reference | Plan | 7.18 → 9.30 | 28.98 → 30.83 | 31.44 | 31.77 | +1.85 | −3.84% |
| Vulkan | Optimized | Fresh | 7.28 → 9.40 | 24.60 → 26.71 | 27.67 | 28.85 | +2.23 | −3.09% |
| Vulkan | Optimized | Plan | 7.22 → 9.14 | 24.58 → 26.41 | 27.24 | 27.61 | +1.79 | −3.68% |
| Vulkan | Reference | Fresh | 7.24 → 9.39 | 24.57 → 26.59 | 27.41 | 28.03 | +2.02 | −2.74% |
| Vulkan | Reference | Plan | 7.25 → 9.19 | 24.65 → 26.55 | 27.63 | 28.29 | +1.88 | −2.23% |

Across these eight cases the paired median allocation stage, which
copies the matrices, grew by 1.69–1.81 ns per draw. Process CPU per frame
rose 2.27–4.17%. The median FPS change across all 32 pairs was −3.12%.
The paired GPU P50 changed by at most 2.3 µs per frame. The probes do
not isolate code placement or memory traffic. Keep exact checks and
[investigate repeated values](../../TODO.md#follow-up-from-821) separately.

**One draw.** Median paired validation increases ranged from 9.5 to
29.5 ns. Submit P50 shifted by −181 to +452 ns across cases, with
increases in only 16 of 32 pairs. Individual FPS changes ranged from
−48% to +77%. The slowest measured frame took 945 µs, including only
26 µs in submit. These short windows cannot establish a throughput
change for a single draw or predict performance with distinct matrices.

## Shared checks

The [full suite](../data/vrx-821/gpu.log) passed with warnings as errors,
including native images, skips, Vulkan lifetime and recovery. All 18 CPU
suites passed [address, leak and undefined-behavior checks](../data/vrx-821/sanitizers.log)
outside the tracer that prevented the first leak check. All eight Vulkan
placements passed in both modes on [RTX](../data/vrx-821/nvidia.log)
and [integrated Radeon](../data/vrx-821/radeon.log). On Radeon, forcing
[X11](../data/vrx-821/radeon-x11.log) failed during hidden SDL swapchain
creation on the NVIDIA desktop. The default SDL driver passed the
offscreen suite. [Radeon presentation](../../TODO.md#follow-ups-from-6k)
remains unverified.

The recursive Bake build, installed header comparisons, Flecs benchmark
rebuild, 75 Flecs checks and three examples on both backends passed.
GCC and Clang 19 checked all library units, public headers and the Flecs
graph example with warnings as errors. Formatting, Doxygen, shell syntax,
strict mypy, 17 external sample checks, placement buckets, graph checker
tests, SPIR-V validation, module and public include checks passed.
All ten [architecture diagrams](../architecture.md) rendered with
Mermaid 12.3.0.

The [standard CPU harness](../benchmarks.md#sources-and-measurement-boundaries)
measures explicit frame begin through compilation, excluding submission.
All 32 rows preserved work, T1, T2, peak and upload counts against
the unchanged build and [8.1.3](../data/vrx-813/repeat.csv). The ratios
below are medians of per-row elapsed ratios by scene, workers and mode.
[M1](../data/vrx-baseline.csv) shares 22 rows and differs in setup and
upload accounting. It has no graph comparison.

| CPU run and demo | CPU / unchanged | CPU / 8.1.3 | CPU / M1 | Demo GPU median | Paced CPU median |
|---|---:|---:|---:|---:|---:|
| [Before](../data/vrx-821/before.csv) · [demo](../data/vrx-821/before.log) | 1.000 | 0.976 | 0.728 | 8.480 µs | 16.21 ms |
| [After](../data/vrx-821/after.csv) · [demo](../data/vrx-821/after.log) | 0.995 | 0.967 | 0.732 | 7.600 µs | 13.20 ms |
| [Repeat](../data/vrx-821/repeat.csv) · [demo](../data/vrx-821/repeat.log) | 1.012 | 0.996 | 0.760 | 8.256 µs | 14.30 ms |

No CPU row exceeded the unchanged time by over 5% in both runs. In the
repeat, optimized 100k unique inputs on one worker took 15.21 ns to record
and 28.94 ns to compile per input. Each emitted one draw with 80 B T1 and
68.00124 B T2. Peak usage was 31,200,268 B. All 8 MB transferred were
useful and 100,001 requests became one copy. Four workers recorded
identical inputs 3.28× faster than one.

Every demo matched 480,000 pixels and recorded 12 GPU timestamps with
three regions and 148 B per frame. GPU time covers command buffers.
CPU includes presentation waits. Prior GPU medians were
[8.912 µs at 8.1.3](reuse.md#shared-checks) and
[10.048 µs at M1](early.md#1-establish-correctness-and-performance-baselines).
These short runs cannot establish latency tails.

## Reproduction

Linux x86-64, Ryzen 7 7800X3D, RTX 5080 driver 620.73.04, SDL 3.5.0,
Vulkan 1.4.357, GCC 15.3.0. Use GNU C11 with
`-O2 -Wall -Wextra -Werror -pthread`, Bake debug builds, glslc, Khronos
validation and the [graph prerequisites](../../benchmarks/vrx/gpu/graph/README.md).
The timing build disables debug validation and enables the Vulkan timestamp
layer. The correctness suite uses synchronization validation.

Run `bash benchmarks/run.sh --gpu` in a rebuilt checkout of `5c2454f`
for the pre-change standard control. From the working repository root,
run the following sequentially. The [paired runner](../../benchmarks/vrx/gpu/graph/README.md#array-transform-validation)
includes the separate collection and offline replay commands. It checks
the compressed frame file against the original bytes.

```bash
set -euo pipefail
out=$(mktemp -d)
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
export SDL_VIDEO_DRIVER=x11
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash examples/smoke.sh
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
env -u SDL_VIDEO_DRIVER VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json \
    bash vendor/vrx/tests/run.sh --placement
bash benchmarks/vrx/gpu/graph/current.sh "$out/graph"
for file in audit.csv plan.csv outputs.sha256 shaders.sha256; do
    cmp "$out/graph/$file" "docs/data/vrx-821/graph/$file"
done
bash benchmarks/run.sh --gpu > "$out/after.out"
bash benchmarks/run.sh --gpu > "$out/repeat.out"
```

For the sanitizer run use the [CPU suite](../../vendor/vrx/tests/run.sh)
without GPU flags. Replace `-O2` in the compiler flags with
`-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer`.
Set `ASAN_OPTIONS=detect_leaks=1` and run outside ptrace.
