# 8.1.2 Populate dynamic draw lists

Verified 2026-12-24 in the working tree following `c0d7f22`. See the
[recording contract](../../vendor/vrx/README.md#reusable-execution-plans),
[execution flow](../architecture.md#current-recording-and-ordering) and
[raw results](../data/vrx-812/).

## Frame validation

The compiler uses the setup revision's name indices, order, copy cuts and
color actions. Exclusive workers append to preallocated arenas. The join
checks every input before taking live spans, including inputs to dead work.
The shared compiler then orders, batches, generates tables and emits commands.
A plan retains its declared producers even when a group receives no draws.

| Check | Result |
|---|---|
| [Dynamic lists](../../vendor/vrx/tests/dynamic.c) | Four workers filled one group with 0, 1, 21, 16,384, 7, 0 and 33 draws. Counts, transforms, depths, instance counts, slices and backing changed. Both modes matched serial fresh T2 byte for byte. The previous generation's list failed submission while mapped. |
| Write boundary | A copy overwrote bytes `[12, 24)`. A three-vertex read bounded to `[0, 12)` could follow it. A fourth vertex failed even on a dead branch. Declaring the whole read at setup ordered the reader first and allowed growth. The tests also rejected mismatched copy lengths, misalignment, missing initialization, duplicate names, undeclared aliases and inconsistent offsets within a slot. |
| [Indexed inputs](../../vendor/vrx/tests/planning.c) | Split, combined and partial inputs, array-only groups and empty loads exercised the same group boundaries in both paths. Forced parallel compilation preserved the serial commands and table bytes. |
| [Retirement](../../vendor/vrx/tests/renderer.c) | Cancellation, rejection, empty frames, skips and acquisition failure left the plan usable. Three delayed slots retained their own buffers, pipelines and materials through growth, release, revision replacement and failed waits. Stale encoders and handles failed. |
| [Native effects](../../vendor/vrx/tests/support/compute_window.h) | SDL GPU and Vulkan in both modes incremented a counter on a submitted clear and on a dispatch-only frame. A skipped acquisition left it unchanged. Effect-only work acquired no image. Missing, duplicate, stale and zero-sized dispatches failed even with empty roots and no observable effect. |

The plan checks one group's access bounds at a time. Sharing checks compare
pairs of declared versions, so their cost can grow quadratically with the
number of versions. Draws do not add versions or dependency nodes. These
tests exercise correctness. [8.1.3](reuse.md#setup-and-recovery) measures cold construction, retained plan bytes and amortization.

## Selection and memory cost

[7H.3](instance-addressing.md#group-verification) established the need to
preserve indexed inputs across overwrites. An independently valid vertex
slice can also select different geometry. The [native exchange tests](../../vendor/vrx/tests/support/compute_images.h)
separately swapped draw bodies, work IDs and just two valid vertex offsets
around a copy or dispatch. The offset exchange kept IDs, draw counts and
instance records intact. Both recording paths rejected each mutation while
the same slot was mapped and accepted the restored stream. [Image tests](../../vendor/vrx/tests/support/graph_images.h)
also repeated same-owner and adjacent-owner substitutions, clear-only and
fully culled frames.

All [263 output hashes](../data/vrx-812/graph/outputs.sha256) matched
[8.1.1](../data/vrx-811/graph/outputs.sha256). The [52 frame-local rows](../data/vrx-812/graph/audit.csv)
matched the [prior audit](../data/vrx-7i/graph/audit.csv) on both backends
and modes outside compiler bytes and retained graph capacity. Commands,
tables and decoded references matched the [7H.4 archive](../data/vrx-7h4/graph/).

| x86-64 frame-local workload | Prior compiler bytes | Current compiler bytes | Increase |
|---|---:|---:|---:|
| One emitted draw after peak | 4,064 | 4,136 | 72 |
| 100k emitted draws | 31,203,752 | 36,803,768 | 5,600,016 |
| Retained graph capacity after 100k | 13,602,328 | 19,202,344 | 5,600,016 |

Two pointers add 16 B to the join. Both graph paths freeze 56 B per
**emitted** draw for geometry, instances, pipeline and material. This
retains a check independent of command bytes and subsequent application
writes. Explicit frames add no draw snapshots. The same renderer retains
the peak allocation even through later explicit frames. These figures
exclude setup plan storage, driver allocations and unused capacity in the
occupied-byte totals.

### Array transform validation

Follow-up on 2026-12-25 at `eb2fe2a`. The [emitter](../../vendor/vrx/src/compiler/emit.c)
skips a repeated array matrix. The [validator](../../vendor/vrx/src/backend/validate.c)
tracks whether a matrix was pushed. The [frozen draw](../../vendor/vrx/src/resources/upload.h)
has no expected matrix to compare with the one in effect.

Two temporary probes changed T2 **after** compilation. Both used fresh
recording and plan reuse in reference and optimized modes.

- In one strict group, record three array draws with X translations
  −0.5, +0.5, +0.5. The CPU validator accepted the original two pushes,
  exchanged pushes and a missing second push that left the first matrix
  in effect. It rejected a missing first push in all four cases.
- Using the [offscreen harness](../../vendor/vrx/tests/ids.c) and
  [array shader](../../vendor/vrx/tests/ids.vert), draw two instances per group
  with the same vertex binding. A copy or dispatch changes the three
  vertices from row 0 to row 1 between the clear and load groups. Set
  `model[5]` to 1 then 2 on otherwise identity matrices. Swap only the two
  64 B payloads. Native Vulkan on Mesa llvmpipe (LLVM 22.1.8) accepted
  all eight exchanges. Each changed 624 of 4,096 pixels from its unmodified
  reference while both readbacks matched the final 24 B of vertex data.

This isolates a gap in corruption detection. The probes did not observe
incorrect compiler output or measure performance. Permanent regression
coverage and SDL GPU verification belong to [8.2.1](../../TODO.md#821-validate-array-transforms-before-pass-merging).

## Window and title checks

The [probe](../../benchmarks/vrx/gpu/asteroids/controls.c) requires one
plan compilation at setup for each compact run. It rejects a frame-local
schedule build or public graph inspection. It checks slot generations,
the active arrow range, dispatch dimensions and the dependencies of each
selected root. The [matrix control](compact-asteroids.md#images-and-live-work)
and compact application passed 168 attempts per backend, mode and layout,
1,344 in total. Each run injected one acquisition skip. The [seven paused
comparisons](../data/vrx-812/asteroids/paused.csv) matched [7I](../data/vrx-7i/asteroids/paused.csv)
through populations 16–512, wide and tall resizes and restored projection.

**V** selected scene alone or scene with overlay. The [scene](../data/vrx-812/asteroids/compact-sdl-0.log)
kept one group and emitted one draw. The [overlay](../data/vrx-812/asteroids/compact-vulkan-1.log)
kept three groups, two draws and one dispatch. Both recorded two draws and
transferred `40N + 8` bytes on submission. A deliberately exhausted draw
budget on each backend and mode [reported the failure](../data/vrx-812/asteroids/compact-sdl-0-failure.log)
after cancelling the mapping.

Repeating the first 21 attempts per backend and mode with **G** off gave
[84 exact matches](../data/vrx-812/asteroids/commands.sha256) for commands,
upload requests and source bytes. The [fresh recording probe](../../benchmarks/vrx/gpu/asteroids/fresh.sh)
first reproduced the archived 7I hashes using `c0d7f22`. Compiling a plan
consumes one process-wide generation after mesh creation. Reserving that
identity at the same point in the old probe gave [byte-identical frames](../data/vrx-812/asteroids/fresh.log)
without rewriting any command. Both backends share one saved stream for
[mode 0](../data/vrx-812/asteroids/compact-0.bin.gz) and one for
[mode 1](../data/vrx-812/asteroids/compact-1.bin.gz).

## Standard controls

The [standard harness](../benchmarks.md#sources-and-measurement-boundaries)
times explicit frame begin through compilation, excluding verification and
replay. Each CPU column is the median elapsed ratio across rows matched by
scene, workers and mode. All work, byte and peak counts matched across
32 rows against the unchanged build and [8.1.1](../data/vrx-811/repeat.csv).
[M1](../data/vrx-baseline.csv) has 22 common rows with different setup and
upload accounting.

| Samples | CPU / unchanged | CPU / 8.1.1 | CPU / M1 | Demo GPU median | Demo CPU median |
|---|---:|---:|---:|---:|---:|
| [Before](../data/vrx-812/before.csv) · [demo](../data/vrx-812/before.log) | 1.000 | 1.025 | 0.721 | 9.376 µs | 16.62 ms |
| [After](../data/vrx-812/after.csv) · [demo](../data/vrx-812/after.log) | 0.988 | 1.008 | 0.733 | 8.784 µs | 16.31 ms |
| [Repeat](../data/vrx-812/repeat.csv) · [demo](../data/vrx-812/repeat.log) | 1.007 | 1.032 | 0.933 | 8.720 µs | 16.57 ms |

Each demo matched 480,000 pixels. Twelve timestamped frames each transferred
148 B in three regions. GPU time covers command-buffer execution. CPU time
includes presentation waits. Previous GPU medians were [8.800 µs](plans.md#standard-controls)
and [10.048 µs at M1](early.md#1-establish-correctness-and-performance-baselines).
The short sequential runs cannot establish tails or a plan speedup.

Only the 64-input four-worker transparent reference case exceeded the
unchanged CPU time by over 5% twice. Synchronization rose from 47.06 to
50.14 and 53.88 µs. Optimized unique recording also varied from 14.27 to
24.05 ns per input. In [six alternating pairs](../data/vrx-812/recheck.csv),
the median of the 32 per-row median CPU ratios was 1.004. Every row was
within 5%. The transparent ratio was 0.987 and both compile medians were
3.261 µs. The initial slowdown did not persist. Keep worker scheduling
variation separate from the pending plan cost comparison.

For 100k optimized unique inputs the paired current medians were 14.57 ns
to record and 30.19 ns to compile per input. Each emitted one draw with 80 B
T1 and 68.00124 B T2. Peak usage was 31,200,268 B. All 8 MB transferred
were useful, with 100,001 requests combined into one copy. Four workers
recorded identical inputs 3.04× faster than one in the first post-change run.

## Reproduction

Linux x86-64, Ryzen 7 7800X3D, RTX 5080 driver 620.73.04, SDL 3.5.0,
Vulkan 1.4.357, GCC 15.3.0. Use GNU C11 with
`-O2 -Wall -Wextra -Werror -pthread`, glslc, validation layers, X11,
GNU linker wrapping and Bake debug builds for Flecs and the GPU demo.
The window checks use Xvfb without timing. Run from the repository root
with Git history available. Capture `bash benchmarks/run.sh --gpu` in an
unchanged checkout of `c0d7f22` first.

```bash
set -euo pipefail
out=$(mktemp -d)
probe=benchmarks/vrx/gpu
bake rebuild
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash examples/smoke.sh
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json bash vendor/vrx/tests/run.sh --placement
bash "$probe/graph/current.sh" "$out/graph"
cmp docs/data/vrx-811/graph/outputs.sha256 "$out/graph/outputs.sha256"
cmp docs/data/vrx-812/graph/audit.csv "$out/graph/audit.csv"
xvfb-run -a -s '-screen 0 1920x1200x24' bash "$probe/asteroids/run.sh" "$out/window"
xvfb-run -a -s '-screen 0 1920x1200x24' bash "$probe/asteroids/fresh.sh" "$out/window"
cmp docs/data/vrx-7i/asteroids/paused.csv "$out/window/paused.csv"
(cd "$out/window" && sha256sum -c -) < docs/data/vrx-812/asteroids/commands.sha256
unset VK_DRIVER_FILES
bash benchmarks/run.sh --gpu > "$out/after.out"
bash benchmarks/run.sh --gpu > "$out/repeat.out"
```

For the CPU recheck, build the standard `vrx_baseline.c` target once per
tree using the [runner's source list and flags](../../benchmarks/run.sh).
Run the binaries sequentially for six pairs, unchanged first in odd rounds
and current first in even rounds. Each row retains the median trial of five
after a warm-up, or 101 trials for pairs. The recheck keeps the round,
execution order and revision alongside all 32 rows per process.

The [full suite](../data/vrx-812/gpu.log) and [sanitizers](../data/vrx-812/sanitizers.log)
covered 17 CPU suites. Sanitizers used `-O1 -g -fsanitize=address,undefined
-fno-sanitize-recover=all -fno-omit-frame-pointer` with leak detection.
Native tests included images, skips, Vulkan lifetime and recovery.
Eight Vulkan placements passed in both modes on [RTX](../data/vrx-812/nvidia.log)
and [integrated Radeon](../data/vrx-812/radeon.log). Radeon coverage was
limited to placements. The separate [Radeon image investigation](../../TODO.md#follow-up-from-7h4)
remains open.

The Bake rebuilds, 75 Flecs checks and three examples on both backends
passed. GCC and Clang 19 accepted the library, public headers and graph
example with warnings as errors. Installed headers matched. Formatting,
Doxygen, shell syntax, strict mypy, 17 external checks, placement buckets,
SPIR-V validation, module dependencies and public consumer includes passed.
All ten architecture diagrams rendered with Mermaid 12.3.0.
