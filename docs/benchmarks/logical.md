# 7A. Logical work and resources

Verified 2026-12-19 on `a8756be` plus the 7A changes. [Benchmark index](../benchmarks.md) · [Contracts](../../vendor/vrx/README.md#logical-work-and-resources) · [Architecture](../architecture.md#current-logical-declarations)

## Declaration and placement checks

The [portable tests](../../vendor/vrx/tests/logical.c) permute render work and pass declarations. One group loads a result written by a later declaration. Two views sample overlapping subresources of one initialized import and read disjoint matrix slices. The tests also cover an imported attachment load, discarded output, group cuts, storage effects, transfer ranges and explicit edges. The [visibility fixture](../../vendor/vrx/tests/support/variable_work.h) declares a draw before its culling operation. Count and overflow are complete writes. Only the guarded prefix of eight 16-byte records can be read. Wrong or missing guards, overflow without a root and capacity overflow fail declaration. Execution of empty, partial, full and overflowing outputs belongs to Milestone 9.

The [placement test](../../vendor/vrx/tests/support/placement.h) checks both modes and all eight [6L placements](placement.md#where-the-bytes-go) offscreen on RTX 5080 and integrated Radeon. Within a 512 B slot the two 3 B markers each initialize a fourth byte. Matrices occupy [64,192) and records [208,272). The gaps stay untouched. Each view selects the same matrix version. The indexed reader selects two or three generated tables depending on batching. Logical coverage stays the same when native storage transfers disappear or split across mappings. Altered useful extents and slot identities fail description. [Recompilation and cancellation](../../vendor/vrx/tests/uploads.c) invalidate previous write snapshots. Submission still independently rejects corrupted records and command coverage before unmap.

These tests cover declarations and explicit replay. Dependency analysis, liveness and graph execution remain open. No change to scheduling, synchronization, placement policy or native draw strategy was evaluated. The integrated five-path comparisons are due at [7F](../../TODO-DONE.md#7f-integrated-verification).

## Explicit frame controls

[Unchanged checkout](../data/vrx-7a/before.csv) · [First run](../data/vrx-7a/after.csv) · [Final repeat](../data/vrx-7a/repeat.csv) · [6L](../data/vrx-6l/after.csv) · [Milestone 1](../data/vrx-baseline.csv)

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 with `-O2`, SDL 3.5.0 doubles. The [standard runner](../../benchmarks/README.md#cpu-baseline) reports the median trial of five after one warm-up, 101 trials for two-draw cases. Times include begin through compilation and any thread creation and join. Replay checks and cancellation follow the timer. The first run preceded the final group capability and effect checks. Neither explicit run calls the optional builder.

| Optimized CPU time in µs | M1 | 6L | Fresh before | 7A | Repeat |
|---|---:|---:|---:|---:|---:|
| Identical 100k, one worker | 3243 | 2200 | 2148 | 2057 | 2089 |
| Identical 100k, four workers | 3833 | 1285 | 1245 | 1265 | 1294 |
| Unique 100k | 7354 | 4215 | 4191 | 4101 | 4084 |
| 256 materials, 100k | 3996 | 2324 | 2332 | 2218 | 2262 |
| Transparent 64, four workers | 54.1 | 49.9 | 56.5 | 50.5 | 63.9 |
| 8192 five-byte uploads | 27.7 | 53.1 | 49.8 | 52.5 | 51.8 |

The median of per-case CPU ratios across 32 rows was 1.004 and 0.988 against the fresh control, 1.005 and 0.987 against 6L. The 22 matching M1 rows gave 0.624 and 0.633. M1 excluded backend and stream begin and replicated uploads. See [measurement boundaries](../benchmarks.md#sources-and-measurement-boundaries). Four-worker transparent times varied in both directions. Small uploads were slower than the fresh control and faster than 6L. Keep the [existing controlled follow-up](../../TODO.md#84-upload-placement-and-staging-budgets). These short runs establish no timing improvement or tail ranking.

All 32 cases matched 6L and the fresh control on work counts, T1 and T2 sizes, transfer bytes and measured peak bytes. For example, 100k unique draws kept 80 B of T1 per input and about 68 B of T2 per emitted draw. The repeat spent 1.32 ms recording and 2.76 ms compiling, including 0.70 ms validating. The 100,001 requests became one 8 MB copy and measured peak usage was 29,725,252 B. These counters exclude setup and optional declaration allocations. Managed materials now copy one portable range per described sampler slot. The builder owns expanded accesses per group and uses temporary name indices. Measure those costs separately with scheduling at 7F.

[First demo](../data/vrx-7a/demo.log) · [Repeat](../data/vrx-7a/repeat.log) · [6L demo](../data/vrx-6l/demo.log) · [M1 demo](early.md#1-establish-correctness-and-performance-baselines)

Both SDL Vulkan image comparisons matched all 480,000 pixels. The 12 subsequent presentation frames per run on RTX 5080, driver 620.73.04, used three transfers totaling 148 B. Median GPU command-buffer time was 9.296 and 9.184 µs versus 9.008 µs at 6L and 10.048 µs at M1. One first-run sample reached 30.528 µs. CPU medians including waits were 16.12 and 16.07 ms. These are smoke measurements with the Bake debug build. The integrated device used Mesa RADV 26.2.4 for placement correctness only.

## Reproduction

Run the [shared checks](../../TODO.md#implementation-and-verification-checklist) from the root. Capture the CPU control on the unchanged revision with `bash benchmarks/run.sh`. Write each new run to a separate directory. The CSV is the header and 32 trials selected by the harness. The log retains every demo frame, image result and timestamp.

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

The portable, logical, SDL, shader ID, full-image and Vulkan lifetime suites passed. Address, undefined behavior and leak sanitizers passed for logical, portable, renderer and upload tests. Library, recursive, example and Flecs benchmark rebuilds passed. Both examples completed 12 frames per backend. Formatting, warnings as errors, installed header and example checks with Clang 19, benchmark caller syntax, strict mypy, shell syntax, 14 comparison tests, the placement bucket test, SPIR-V validation, Doxygen and all 11 Mermaid renders passed.
