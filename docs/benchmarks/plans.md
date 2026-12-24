# 8.1.1 Compile a reusable plan

Verified 2026-12-24 in the working tree following `e4089be`. The control used
that unchanged revision and the [7I frame-local path](recording.md#execution-control-for-81).

## Plan and lifetime checks

The [setup compiler](../../vendor/vrx/src/compiler/execution.c) takes ownership
of a copy of the definition. One structural analysis checks every branch,
including dead work. Each declared root set gets its own live order, storage
constraints, dependency reasons, copy boundaries, stage masks, lifetime
intervals and one physical pass per live render group. The compiler retains
both compact steps and inspection data for each choice. This costs storage
per choice. A live group keeps its declared input producers even with zero
draws, which can retain extra work but keeps the schedule valid for any
permitted list. Only guaranteed writes can initialize reads.

| Check | Evidence |
|---|---|
| Fresh analysis and selection | [Plan tests](../../vendor/vrx/tests/plans.c) compared each choice with independent builds of the public graph and compact schedule. Scene, overlay and empty choices selected one, three and zero live operations. Observable copies survived an empty root set. Order through a culled group still cut the copy interval. |
| Invalid declarations | Imported color loads failed with the same work and version IDs in selected and dead branches. The tests also rejected incompatible bounds, layouts, sharing and reads of potential writes. |
| First and last use | [648 partial update cases](../../vendor/vrx/tests/graph.c) tracked the writer of each word across three replacements, an intermediate read and an exit root. [Independent expectations](../../vendor/vrx/tests/support/lifetimes.h) checked inherited bytes, shared readers in [interleaved views](../../vendor/vrx/tests/integration.c), entry values and texture mip, layer and aspect ranges. |
| Ownership | Frames retained their selections after the caller's declarations went out of scope, further builds reused scratch, and both application references were dropped. Replacing the plan changed the revision. Releasing another frame left the earlier selection intact. |

These are [single-queue bounds](../../vendor/vrx/README.md#single-queue-lifetimes)
at the declared extents. Capacity, physical sharing and fence retirement
remain separate. Frame instances select metadata. Dynamic population and
submission follow in [8.1.2](../../TODO-DONE.md#812-populate-dynamic-draw-lists).
No performance variant was selected or rejected here. Build counts, retained
bytes and amortized frame costs need the [8.1.3 comparison](../../TODO.md#813-verify-reuse-and-measure-frame-cost).

## Frame-local regression checks

Both final graph audits matched all [52 rows](../data/vrx-7i/graph/audit.csv)
on RTX across SDL GPU, Vulkan and both compile modes. Command bytes, generated
tables, decoded references, images and buffer contents matched the archived
controls. Of [263 hashes](../data/vrx-811/graph/outputs.sha256), only the
[integration trace](../data/vrx-811/graph/integration.trace.gz) changed.
Two of its 38 records changed, one failure in each mode. Version 6 of work
4294967295 now reports `imported color load` at graph validation. The
[old trace](../data/vrx-7i/graph/integration.trace.gz) reported the failure
later at attachment selection. All successful streams matched.

The [GPU suite](../data/vrx-811/gpu.log) passed all 16 portable and SDL-double
suites, both backends' image and skip checks, and Vulkan lifetime and recovery.
Both compile modes passed eight placements each on [RTX](../data/vrx-811/nvidia.log)
and [integrated Radeon](../data/vrx-811/radeon.log). Radeon coverage here is
limited to placement. All 16 CPU suites also passed [address, leak and
undefined-behavior checks](../data/vrx-811/sanitizers.log).

Bake library and recursive rebuilds, installed headers, 75 Flecs checks and
all three examples on both backends passed. GCC and Clang 19 accepted the
library and individual public headers with warnings as errors. Formatting,
Doxygen, shell syntax, strict mypy, 17 external checks, placement buckets,
SPIR-V validation, module dependencies and public consumer includes passed.
All ten architecture diagrams rendered.

## Standard controls

Work, T1 and T2 sizes, peak bytes and upload counters matched the
[unchanged run](../data/vrx-811/before.csv) and [7I](../data/vrx-7i/repeat.csv)
on all 32 rows. Each CPU column gives the median of per-row elapsed ratios
matched by scene, worker count and mode. [M1](../data/vrx-baseline.csv) has
22 common rows, different setup and upload accounting, and no graph plan.

| CPU and demo samples | CPU / unchanged | CPU / 7I | CPU / M1 | Demo GPU median | Demo CPU median |
|---|---:|---:|---:|---:|---:|
| [Before](../data/vrx-811/before.csv) · [demo](../data/vrx-811/before.log) | 1.000 | 0.995 | 0.726 | 8.992 µs | 15.92 ms |
| [After](../data/vrx-811/after.csv) · [demo](../data/vrx-811/after.log) | 1.029 | 1.034 | 0.764 | 8.800 µs | 16.14 ms |
| [Repeat](../data/vrx-811/repeat.csv) · [demo](../data/vrx-811/repeat.log) | 0.989 | 0.985 | 0.720 | 8.800 µs | 16.34 ms |

No CPU row exceeded the unchanged time by over 5% in both runs. On repeat,
100k optimized unique draws on one worker took 14.33 ns to record and
29.62 ns to compile per input. Each input emitted one draw with 80 B T1
and 68.00124 B T2. Peak usage was 31,200,268 B. All 8 MB transferred were
useful, with 100,001 requests combined into one copy. Four workers recorded
identical inputs 2.94× faster than one worker.

Each demo matched 480,000 pixels. Each timestamped frame transferred 148 B
in three regions. The 12-frame medians cover command-buffer GPU time and
CPU time including presentation waits. Prior GPU medians were
[8.784 and 8.880 µs at 7I](recording.md#shared-checks) and
[10.048 µs at M1](early.md#1-establish-correctness-and-performance-baselines).
These short, sequential controls cannot establish tails or a plan speedup.

## Reproduction

Linux x86-64, Ryzen 7 7800X3D, RTX 5080 driver 620.73.04, SDL 3.5.0,
Vulkan 1.4.357 and GCC 15.3.0. Use GNU C11 with
`-O2 -Wall -Wextra -Werror -pthread` for the CPU and graph controls, Bake debug for the GPU demo,
glslc and Vulkan validation layers. The [standard CPU harness](../benchmarks.md#sources-and-measurement-boundaries)
times frame begin through compilation, excluding replay and verification.
It saves the median trial of five after one warm-up, or 101 trials for pairs.
Run `bash benchmarks/run.sh --gpu` in a separate unchanged checkout first.
Run the following sequentially from the implementation root.

```bash
set -euo pipefail
out=$(mktemp -d)
bake rebuild
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash examples/smoke.sh
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json bash vendor/vrx/tests/run.sh --placement
bash benchmarks/vrx/gpu/graph/current.sh "$out/graph"
cmp docs/data/vrx-7i/graph/audit.csv "$out/graph/audit.csv"
cmp docs/data/vrx-811/graph/outputs.sha256 "$out/graph/outputs.sha256"
bash benchmarks/run.sh --gpu > "$out/after.out"
bash benchmarks/run.sh --gpu > "$out/repeat.out"
```
