# 7B. Dependencies and liveness

Verified 2026-12-19 on `adb70f8` plus the 7B changes. [Benchmark index](../benchmarks.md) · [Graph contract](../../vendor/vrx/README.md#dependencies-and-liveness) · [Architecture](../architecture.md#current-logical-declarations)

## Graph checks

The [portable graph suite](../../vendor/vrx/tests/graph.c) checks exact work IDs and dependency reasons. In 128 seeded permutations of work, passes, versions, access lists, roots and edges, seven of ten groups remained live. The two views both needed bytes in [16,32). Replacing those bytes had to wait for both views. The reader of [0,12) could run afterwards. The write of [48,64), its only reader and a separate unused writer to the same buffer were culled. The schedule was always `10, 60, 80, 20, 40, 2, 90`.

The [visibility fixture](../../vendor/vrx/tests/support/variable_work.h) scheduled camera upload, culling and draw in that order from reversed declarations. Removing the draw's observable effect retained culling for the overflow readback. A full export of the guarded capacity failed. Other cases included holes and overlaps across mip, layer and aspect ranges, two allocations with identical coordinates, a reused initialized input, one reuse ordering another, a discarded attachment, cycles through data, explicit order or reuse, and two surviving effects in an 8,192-operation chain.

The [two-view test](../../vendor/vrx/tests/logical.c) verified that an attachment load follows its clear even when the pass and work arrays are reversed. The [placement fixture](../../vendor/vrx/tests/support/placement.h) verified shared matrix and generated record reads in both modes across all eight Vulkan placements on RTX 5080 and integrated Radeon. Only the declared group order constrained these two readers.

These are CPU schedule checks. Current submissions still use explicit ordering. The graph retains name indices, uses scratch for accesses and edges and compares overlapping writers. Dense sharing may require many pair comparisons. Scheduling cost, memory and integrated graph execution remain [7F measurements](../../TODO.md#7f-integrated-verification).

## Explicit frame controls

[Fresh control](../vrx-7b/before.csv) · [First run](../vrx-7b/after.csv) · [Repeat](../vrx-7b/repeat.csv) · [7A](../vrx-7a/repeat.csv) · [Milestone 1](../vrx-baseline.csv)

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 with `-O2`, SDL 3.5.0 doubles. The [standard runner](../../benchmarks/README.md#cpu-baseline) reports the median trial of five after one warm-up, 101 trials for two-draw cases. Times include begin through compilation and any thread creation and join. Replay verification and cancellation follow the timer. The explicit frame benchmark never calls the graph.

| Optimized CPU time in µs | M1 | 7A | Fresh control | 7B | Repeat |
|---|---:|---:|---:|---:|---:|
| Identical 100k, one worker | 3243 | 2089 | 2198 | 2077 | 2086 |
| Identical 100k, four workers | 3833 | 1294 | 1279 | 1330 | 1267 |
| Unique 100k | 7354 | 4084 | 4094 | 4094 | 4045 |
| 256 materials, 100k | 3996 | 2262 | 2337 | 2275 | 2264 |
| Transparent 64, four workers | 54.1 | 63.9 | 57.4 | 49.8 | 51.3 |
| 8192 five-byte uploads | 27.7 | 51.8 | 63.9 | 51.0 | 52.1 |

Across the 32 cases the median CPU ratio was 0.976 and 0.984 against the fresh control, 1.001 and 0.998 against 7A. Both runs gave 0.632 over the 22 shared M1 cases. M1 excluded backend and stream begin and replicated uploads. See [measurement boundaries](../benchmarks.md#sources-and-measurement-boundaries). The four-worker identical comparison reversed on repeat. Both small-upload times were close to 7A despite a slower fresh control. Keep the [existing follow-up](../../TODO.md#follow-ups-from-6l). These short runs establish no speedup or tail ranking.

Both runs matched 7A and the fresh control for all work counts, T1, T2, transfer and measured peak bytes. For example, 100k optimized unique draws retained 80 B of T1 per input and about 68 B of T2 per emitted draw. The repeat spent 1.32 ms recording and 2.72 ms compiling including 0.66 ms validating. One 8 MB copy covered 100,001 requests at 29,725,252 B of peak working storage.

[First demo](../vrx-7b/demo.log) · [Repeat](../vrx-7b/repeat.log) · [7A demo](../vrx-7a/repeat.log) · [M1 demo](early.md#1-establish-correctness-and-performance-baselines)

Both image comparisons matched all 480,000 pixels. In the 12 subsequent presentation frames per run the SDL Vulkan demo on RTX 5080, driver 620.73.04, transferred 148 B in three regions. Median GPU command-buffer times were 9.072 and 9.120 µs against 9.184 µs at 7A and 10.048 µs at M1. CPU frame medians including waits were 15.01 and 14.63 ms. These are smoke measurements with a Bake debug build.

## Reproduction

Run the [shared checks](../../TODO.md#implementation-and-verification-checklist) from the root. Capture the unchanged CPU control with `bash benchmarks/run.sh` before editing. Use a fresh directory for each subsequent run.

```sh
out=$(mktemp -d)
bash benchmarks/run.sh --gpu > "$out/run.log"
head -33 "$out/run.log" > "$out/standard.csv"
grep -E '^(frame=|gpu_frame=|images=)' "$out/run.log" > "$out/demo.log"
bash vendor/vrx/tests/run.sh --gpu
for driver in nvidia radeon; do
    VK_DRIVER_FILES="/usr/share/vulkan/icd.d/${driver}_icd.json" bash vendor/vrx/tests/run.sh --placement
done
```

Portable, logical, graph, SDL, shader ID, full-image and Vulkan lifetime suites passed. Address, undefined behavior and leak sanitizers passed for graph, logical, portable, renderer and upload tests. Library, recursive, example and Flecs benchmark rebuilds passed. Both examples ran for 12 frames on each backend. Installed-library consumers, module and example checks with Clang 19, benchmark caller syntax, formatting, shell syntax, strict mypy 2.5.0, 14 comparison tests, placement bucket test, SPIR-V validation, Doxygen and all 11 Mermaid renders passed.
