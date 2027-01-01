# Instance addressing and independent validation

7H.3 measurements, 2026-12-22 at `4a01bee`. [Benchmark index](../benchmarks.md) · [Draw contract](../../vendor/vrx/README.md#draw-contract) · [Paired results](../data/vrx-7h3/comparison.csv) · [Reproduction](#reproduction) · [Graph selection boundaries](#graph-selection-boundaries) · [Group verification](#group-verification)

## Decision

Use **absolute payload byte offsets** in the existing 16-byte shader record. Carry a checked reservation ID from allocation through recording. Retain the intended selection from each live indexed input in the compiled plan. This closes the [two-view substitution gap](command-validation.md#two-view-substitution). The old check could establish that a record was legal for the pipeline even when the draw selected a different one.

**Check complete inputs at each graph render group end.** An intervening write can change the version at a valid address. The [group verification](#group-verification) covers this case separately from the original timing experiment.

On the shared mesh with 10k permuted reservations the final build delivered **1,831 / 1,809 completed FPS** on SDL GPU / Vulkan. The 7H.2 binary search delivered 515 / 522. One ordered array is the important counterexample. The final path cost about 10% of completed FPS against 7H.1 and retained 160 kB of independent selections. Prefer contiguous arrays and multi-instance inputs when their order and shader semantics permit grouping. Keep the validation even for one array.

## Encoding and ownership

The [allocator](../../vendor/vrx/src/rendering/resources/frame_allocator.c) returns a one-based owner for an instance array. An element of a block advances the owner as well as the request. A subrange keeps its owner. The storage handle establishes the generation. The [encoder](../../vendor/vrx/src/rendering/recording/encoder.c) rejects unrepresentable IDs and flags before packing the owner into 30 bits alongside two flags. Each owner consumes at least a four-byte transfer word in a single frame partition. The public indexed input grew from 72 to 80 B and a logical draw from 144 to 152 B on this build. The allocation result stayed at 32 B. The recorded indexed packet stayed at 80 B including the header.

The [compiler](../../vendor/vrx/src/rendering/compiler/validate.c) checks the entire slice against one original request before culling or batching. The pipeline and allocation must agree on ID, stride and alignment. A cached owner saves request resolution. Every lookup still checks bounds and the remainder of the address relative to the reservation origin. The useful length is a whole number of records by construction. The graph reads the selected prefix using the declared stride, which must agree with the pipeline even on dead work. Copies and compute updates can replace the selected version without changing ownership.

A separate [walk of ordered packets](../../vendor/vrx/src/rendering/compiler/instances.c) saves the owner, logical ID mode, count, first offset and sequence during table allocation. [Submission](../../vendor/vrx/src/rendering/backend/validate.c) resolves the actual stored address against that owner and the bound pipeline before unmap. It reconstructs the progression and logical IDs, including zero fields, and requires exact consumption across split and combined draws. Neither producer declarations nor the generated table supply the expected values at submission. The private T2 push still addresses records by number. The first word of each generated record addresses bytes including the slot base. Native draws, first index, first instance, bindings and inline array matrices are unchanged.

## Matched matrix workloads

[Lookup logs](../data/vrx-7h3/lookup.log.gz) · [Lookup processes](../data/vrx-7h3/lookup.csv.gz) · [Selection logs](../data/vrx-7h3/selection.log.gz) · [Selection processes](../data/vrx-7h3/selection.csv.gz) · [Validator positions and shader hashes](../data/vrx-7h3/positions.log)

Linux x86-64, Ryzen 7 7800X3D, RTX 5080, NVIDIA 620.73.04, SDL 3.5.0, Vulkan 1.4.357, Flecs `fa6554710`, GCC 15.3.0 with GNU C11, `-O3 -DNDEBUG -DFLECS_NDEBUG -pthread`. No affinity or clock lock. These are offscreen results for one system. The [producer](../../benchmarks/external/instances/producer.h) uses the [Flecs entity packer](../../benchmarks/flecs/src/pack.h) on a fixed grid with one producer, inline compilation and one explicit packet per entity. At 10k arrays it makes one reservation per entity. This isolates rendering from ECS queries and simulation. The separate Flecs check covers real worlds, per-entity allocation and multiple workers.

Each scene has 10,000 logical inputs, 660,000 B resident geometry, 640,000 B of matrices and 160,000 B of generated records. For the shared mesh, divide the matrices into 1, 100 or 10,000 adjacent arrays. Read physical positions in order or at `7919 * rank % 10000`. Fill in physical order using the inverse permutation to preserve the same logical image. Unique geometry uses one ordered array.

| Optimized work in every build | Shared mesh | Unique meshes |
|---|---:|---:|
| Draws and vertex/index binding pairs | 1 | 10,000 |
| Descriptor set binds, SDL / Vulkan | 4 / 3 | 40,000 / 10,002 |
| T1 / T2 bytes | 800,000 / 208 | 800,000 / 680,140 |
| Upload requests | array count + 1 | 10,001 |
| Native regions / transferred bytes | 1 / 800,000 | 1 / 800,000 |

All optimized transfers used memory flags 14 → 1 with no padding. The reference compiler kept 10,000 draws and one region per request, including the 10,000 tables. Only its request budget was increased for the additional arrays. The [audits](../../benchmarks/external/instances.py) checked bindings, addresses, transfers and four frames per case in both modes. Frames 1 and 4 compared full 800 × 600 image checksums with the 7H.1 SDL control. The [record audit](../../benchmarks/external/validation.c) checked every word against the slot and permutation before normalizing addresses to logical rank for cross-build checks. T2 bytes and decoded commands were compared within each mode and matching request shape. CRC32 comparisons can collide. The independent graph comparisons below use full output hashes.

The lookup sweep had 212 audit processes and 560 timed processes. The subsequent selection sweep had 128 and 336, including fresh 7H.1 and owner controls. Each timing process used one cold frame, four warm-ups, 101 continuous and 101 individually drained frames. Reverse case and counter order on the second pass. Both validators moved together to offsets 0 and 48 modulo 64. Reference audits ran at 0. Diagnostic walks stayed off. Light keeps timestamps and copy counters with the draw counter disabled.

Tables give medians of eight optimized processes per cell. Stage times are medians of continuous P50s in µs. Compiler validation covers packets after resource resolution. Total compilation includes freezing and generation. Submission validation covers the whole command validator before unmap, excluding replay. GPU timestamps include uploads and rendering. Wall time spans the end of preparation through submission, including slot waits. Process CPU divides the continuous window by 101. Completed FPS uses completion intervals including gaps. The process files include P95, P99 and drained latency. P99 is the second slowest of 101 samples.

## Lookup choice

| Build in the logs | Address and lookup | Retained CPU data per live indexed packet |
|---|---|---:|
| `7g` | 7H.1 `781a1ad`, unchanged 7G bitmap and matrix index | 0 B |
| `matrix` | 7H.2 `561ae26`, typed binary search and matrix index | 0 B |
| `bytes` | 7H.2 with byte units, same alignment, ownership and binary search | 0 B |
| `next` | Byte units, try the next owner on a cache miss before binary search | 0 B |
| `owner` | Checked owner index and byte units, retain owner and count for submission | 8 B |
| `frozen` | Same lookup and byte units, independently check exact selection and IDs | 16 B |

[All steps and cumulative changes](../data/vrx-7h3/comparison.csv) pair within a sweep by scene, backend, array count, read order, run, counter and entry position before taking median differences. Rates use paired percentage changes. The two lookup alternatives both use `bytes` as their baseline. The selection sweep compares `frozen` with its own `owner` repeat. Cumulative changes always use the local 7H.1 repeat. The two sweeps are independent. Ratios between their absolute medians are descriptive.

Changing only the address unit shifted paired median FPS between −2.4% and +3.0% across the 14 cells. The byte format permits a 48-byte stride starting at byte 256. The matrix shader converts the offset to its own array index. There is no universal record width in VRX.

| Shared mesh, SDL / Vulkan FPS | Matrix | Bytes | Next | Owner |
|---|---:|---:|---:|---:|
| 1 ordered | 3,103 / 3,064 | 3,056 / 3,078 | 3,040 / 3,070 | 2,862 / 2,854 |
| 1 permuted | 2,988 / 3,017 | 3,019 / 2,974 | 3,051 / 2,981 | 2,814 / 2,821 |
| 100 ordered | 2,996 / 2,991 | 3,101 / 2,964 | 3,109 / 3,053 | 2,857 / 2,861 |
| 100 permuted | 2,126 / 2,166 | 2,193 / 2,123 | 2,074 / 2,062 | 2,603 / 2,599 |
| 10k ordered | 955 / 955 | 953 / 951 | 1,986 / 2,009 | 2,040 / 2,043 |
| 10k permuted | 515 / 522 | 519 / 522 | 549 / 545 | 1,859 / 1,852 |

With 10k ordered arrays, trying the next owner cut compiler / submission validation from about 335 / 319 to 67 / 44 µs. Permuted reads still cost about 714 / 685 µs. A checked owner reduced those to 69–70 / 43–44 µs and process CPU from 1,822–1,835 to 538–540 µs. It beat binary search on both CPU and FPS in all 16 pairs for each 10k read order, including both counter settings. Against the next-owner probe it won 12 of 16 ordered and all 16 permuted FPS pairs. With one ordered array it lost all 16 against binary search. The extra traversal and CPU data are part of the checked-owner design. The comparison cannot price a lookup instruction alone.

## Independent selection cost

The final two columns show the paired FPS change against checked owners alone and cumulatively against 7H.1. The compile and submission deltas measure the extra selection work at fixed addressing and lookup. All cells are SDL / Vulkan.

| Workload | Compiler validation µs | Submission validation µs | Δ compile µs | Δ submission validation µs | GPU µs | FPS | Δ FPS vs owner | Δ FPS vs 7H.1 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Unique | 61.2 / 61.4 | 231.4 / 226.0 | +3.7 / +4.3 | +7.2 / +3.8 | 215.0 / 201.8 | 579 / 746 | −0.1 / −1.0% | −2.1 / −2.7% |
| Shared 1 ordered | 37.3 / 37.1 | 17.1 / 17.1 | +3.7 / +3.7 | +1.7 / +1.8 | 40.5 / 41.0 | 2,817 / 2,790 | −1.2 / −2.6% | −10.4 / −10.3% |
| Shared 1 permuted | 37.4 / 37.3 | 17.2 / 17.2 | +4.1 / +3.4 | +1.9 / +1.7 | 40.7 / 41.0 | 2,760 / 2,771 | −1.7 / −1.7% | −8.1 / −7.9% |
| Shared 100 ordered | 37.8 / 37.8 | 17.4 / 17.4 | +4.5 / +3.7 | +2.5 / +2.4 | 40.7 / 40.9 | 2,800 / 2,802 | −1.7 / −1.7% | −8.8 / −10.2% |
| Shared 100 permuted | 49.8 / 49.7 | 28.0 / 28.0 | +3.8 / +3.4 | +2.1 / +2.2 | 40.8 / 40.9 | 2,584 / 2,589 | −0.5 / −1.9% | −17.1 / −16.9% |
| Shared 10k ordered | 50.5 / 50.7 | 36.6 / 36.7 | +4.0 / +4.1 | +2.2 / +2.3 | 40.7 / 40.9 | 2,028 / 2,028 | −1.0 / −0.8% | −13.0 / −13.3% |
| Shared 10k permuted | 69.7 / 71.4 | 49.9 / 51.7 | +3.9 / +4.0 | +6.5 / +7.1 | 40.8 / 41.0 | 1,831 / 1,809 | −1.4 / −2.0% | −16.4 / −18.2% |

Freezing the additional fields cost 3.4–4.5 µs in total compilation. The packet validation timer moved by less than 1 µs. At 10k permuted arrays the final check raised process CPU in all 16 pairs. For unique meshes the submission delta moved from +0.1 / −2.0 µs at offset 0 to +12.1 / +13.2 µs at offset 48. Other code and internal branches can move even at fixed entry offsets. A rebuild changed the address of the owner validators by one 64-byte line after an unused direct-draw helper changed. The measured entry offsets and shader hashes are recorded above. Avoid assigning the small differences to individual checks.

### Memory

| Reservations | Live owners | Unused owner capacity | Retained input selections | Final shared compiler peak |
|---:|---:|---:|---:|---:|
| 1 | 16 B | 160,032 B | 160,000 B | 2,080,388 B |
| 100 | 1,600 B | 158,448 B | 160,000 B | 2,083,556 B |
| 10,000 | 160,000 B | 48 B | 160,000 B | 2,400,356 B |

With these optimized limits the typed owner log reserves 10,003 entries, compared with a 12,500 B bitmap at 7H.1. Original requests remain 16 B each. The plan grew from 312 to 328 B. Selection storage grows to the largest scheduled packet count seen on a frame with indexed tables and is reused. Mixed frames can leave capacity unused. Compiler peak charges live entries. The owner-only experiment retained 80,000 B. The final unique peak was 3,120,284 B. No selection bytes are uploaded. An encoder budgeted from the public input size also reserves 80,000 B more for 10k inputs, separately from live T1.

## Correctness

[GPU suite](../data/vrx-7h3/gpu.log) · [RTX placement](../data/vrx-7h3/nv-place.log) · [Radeon placement](../data/vrx-7h3/amd-place.log) · [Sanitizers](../data/vrx-7h3/sanitizers.log) · [Private encoding checks](../data/vrx-7h3/variants.log)

- The [portable two-view fixture](../../vendor/vrx/tests/integration.c) and [native fixture](../../vendor/vrx/tests/support/graph_images.h) reject substituting record 3 for record 0 in the same reservation, a record from an adjacent compatible reservation, swaps and invalid IDs. The mapping remains live on failure. The native test clears the declaration array after recompilation and submits the restored records successfully on both backends in both modes.
- [Range tests](../../vendor/vrx/tests/stream.c) accept bytes 256 and 304 and reject 272 for two 48-byte records aligned to 16. They exercise cold and warm caches in both walks and repeat after a pipeline switch. Gaps, overflowing counts, stale slices, owner mismatches and invalid layouts fail. [Planning](../../vendor/vrx/tests/planning.c) compares inline and parallel T2 and generated bytes in each mode, including local IDs through combinations, boundaries, splits and sealed retries.
- The [mixed fixture](../../vendor/vrx/tests/support/instance_images.h) dispatches compute writes to the middle two records of each four-record reservation and checks the full storage readback. The [vertex shader](../../vendor/vrx/tests/instances.vert) checks all words and IDs for 16, 48, 64 and 80-byte payloads. Graph reads cover exactly two records even when the declared slice contains three. Four frames cover all three slots and reuse. Both eight-placement runs cover cancellation, recompile, invalid revisions, mapping changes and fence failures.
- All [52 graph audits](../data/vrx-7h3/graph/audit.csv) matched the [7H.1 control](command-validation.md#frozen-graph-control) in public order, dependency pairs, T2, decoded selections, outputs, uploads and retirement. The three portable traces matched. The [checker](../../benchmarks/vrx/gpu/graph/current.sh) compares raw tables between backends and normalizes only the aligned byte offset to a matrix index for the historical comparison. The [hash list](../data/vrx-7h3/graph/outputs.sha256) includes both representations. Only the indexed vertex [shader hash](../data/vrx-7h3/graph/shaders.sha256) changed. Restoring the old address expression reproduced its original hash.

The recursive build, explicit Flecs build, 75 Flecs cases and all three examples on both backends passed. The external original, first-index and fused test variants passed shader ID and image checks. The permanent five-path bgfx comparison was outside this matrix experiment. No pinned bgfx checkout was available here, so the changed bgfx shader source was not compiled. GCC sanitizers covered seven suites. Clang syntax, format, Doxygen, shell syntax, strict mypy, the placement bucket check and 17 external sample checks passed. All 11 architecture diagrams rendered locally.

### Graph selection boundaries

The independent evaluation extended the [compute image fixture](../../vendor/vrx/tests/support/compute_images.h) in a temporary build. The indexed draw reads version 8. A dispatch then overwrites the same bytes with zeros for version 9. A second group loads the first group's color output and issues one array draw. After compilation, the test exchanged the two T2 pass bodies, leaving the pass headers, work IDs, attachment actions, one draw per group, dispatch order and generated tables intact.

At `4a01bee`, SDL GPU and Vulkan accepted the exchange in reference and optimized modes on both RTX and Radeon. The indexed row had 312 mismatched pixels in every exchanged frame and zero in each unmodified control. The same test reproduced at `561ae26` on RTX. This required deliberately changing the compiled commands. The [validator](../../vendor/vrx/src/rendering/backend/validate.c) checked each group's draw count but consumed [indexed selections](../../vendor/vrx/src/rendering/compiler/instances.c) across the entire frame. The address remained valid after the overwrite.

### Group verification

Verified 2026-12-22 on `80247d1` plus the group check. [Original exchanges](../data/vrx-7h3/groups/original.log) · [Suites and graph hashes](../data/vrx-7h3/groups/checks.log) · [CPU runs](../data/vrx-7h3/groups/cpu.csv) · [Smoke frames](../data/vrx-7h3/groups/smoke.log)

The [permanent fixture](../../vendor/vrx/tests/support/compute_images.h) changes only the final overwrite between runs. A dispatch or scheduled copy zeros the same 128 bytes after work 8 reads two matrices. An edge places work 12 after that write. It loads the stored color and draws the next row with an inline matrix. The corruption exchanges only the bindings, pushes and draws. The original pass headers, work IDs, attachment actions, one draw per group, intervening commands and generated tables stay intact.

| Library | Dispatch and copy exchanges on SDL GPU and Vulkan in both modes on both devices |
|---|---|
| `80247d1` | All 16 exchanges submitted. Each changed 312 pixels against its control while the entire final buffer still matched. |
| With group checks | All exchanges were rejected with the same mapping and slot, before a fence was issued. Restoring T2 without recompiling reproduced all 4,096 pixels and all 128 final bytes. |

The [compiler](../../vendor/vrx/src/rendering/compiler/instances.c) records the cumulative number of live indexed packets alongside the planned draw count for each render. The [planning fixture](../../vendor/vrx/tests/planning.c) splits a three-instance packet at two, loads an empty group, draws an array and finishes with two compatible indexed packets. The selection ends are 1, 1, 1 and 3 in both modes. Regrouping the same consecutive records as 2 + 2 + 1 in the frozen expectations leaves one completed input at the first group end, but one instance of the next input has already been consumed. Checking the local counter rejects that case.

On x86-64 the render member grew from 36 to 40 B. The enclosing operation stayed at 96 B because its dispatch member is larger. Selections remain 16 B each. Publishing draw counts moved from `copy_ns` into `allocate_ns` with the selection walk. The [52 audit rows](../data/vrx-7h3/graph/audit.csv), [output hashes](../data/vrx-7h3/graph/outputs.sha256) including three portable traces, and [shader hashes](../data/vrx-7h3/graph/shaders.sha256) matched byte for byte, including reported compiler peak. T2 and native draws stayed unchanged.

The [standard explicit frames](../benchmarks.md#sources-and-measurement-boundaries) preserved work, T1 and T2 byte counts, transfers and peak bytes across all 32 cases. Median per-case elapsed ratios for the two runs were 0.999 and 1.017 against the unchanged build, 0.991 and 1.006 against the [original repeat](../data/vrx-7h3/repeat.csv) and 0.719 and 0.755 across 22 common [M1](../data/vrx-baseline.csv) cases.

The four-worker transparent reference rose from 55.35 to 78.15 and 64.28 µs, with 51.13, 73.24 and 58.69 µs in worker synchronization respectively. Repeating in both orders gave 54.62 vs 55.52 and 55.22 vs 53.76 µs for new vs unchanged. The direction did not repeat.

Both RTX smoke runs matched 480,000 pixels. Median GPU times were 9.040 and 8.976 µs over 12 frames each, with 148 B in three regions. The paced CPU medians of 16.60 and 16.40 ms include presentation waits. These controls do not measure the graph check's submission cost. See the [8.1.3 repeat](reuse.md#shared-inputs-and-independent-validation) for the 10k comparison.

The host and RTX configuration matched the matrix measurements. The second device was the integrated Radeon with Mesa RADV 26.2.4. The GPU and placement suites used GNU C11, GCC 15.3, `-O2` and synchronization validation. Both devices passed all eight placements. All 15 CPU suites passed address, leak and undefined behavior sanitizers. The recursive build, 75 Flecs cases, three examples on each backend, installed header comparisons, Clang checks, format, shell syntax, Doxygen, strict mypy, 17 external checks, placement bucket test and 11 Mermaid renders passed. The owner-only and frozen benchmark variants rebuilt at all four offsets. Rechecking the historical matrix samples reproduced the saved comparison.

To repeat the group checks at `79c87b0`, use the shared commands below from `bash benchmarks/vrx/gpu/graph/current.sh` through the two `--gpu` benchmark runs. Compare the resulting graph directory with `docs/data/vrx-7h3/graph` using `diff -qr`. [7H.4](compact-asteroids.md#graph-control-for-81) adds separate streams and manifest entries.

For the original failure, build the `79c87b0` version of `tests/ids.c` and fixtures against `vendor/vrx/{include,src}` from `80247d1` in a temporary tree. The first exchange fails the rejection assertion. To count changed pixels in that tree, submit the exchanged bytes once, omit the restored submission and count differing RGBA pixels against the control while retaining the final byte check. Run once per ICD. The extra CPU rows use `bash benchmarks/run.sh` in order `new1`, `base1`, `base2`, `new2`, with `base` from `80247d1`.

## Shared baselines

[Before](../data/vrx-7h3/before.csv) · [After](../data/vrx-7h3/after.csv) · [Repeat](../data/vrx-7h3/repeat.csv) · [7H.2](../data/vrx-7h2/repeat.csv) · [M1](../data/vrx-baseline.csv)

All 32 CPU cases preserved work, T1, T2 and transfer counts and bytes. The [standard harness](../benchmarks.md) times begin through compile with SDL doubles. Median per-case elapsed ratios were 1.012 / 1.034 against the fresh control, 1.027 / 1.031 against the prior 7H.2 repeat, and 0.739 / 0.731 across 22 common M1 cases. M1 differs in setup and upload accounting. On repeat, 100k unique optimized inputs took 13.71 ns to record and 30.39 ns to compile per input. Four workers reduced recording for identical inputs from 1.462 to 0.483 ms, a 3.03× speedup. The [follow-up](reuse.md#attribution-and-limits) covers ordered and permuted reads across 1, 100 and 10k arrays.

The [first](../data/vrx-7h3/after.log) and [second](../data/vrx-7h3/repeat.log) GPU smoke runs matched 480,000 pixels. Each timestamped frame moved 148 B in three regions. The two 12-frame windows had median GPU times of 8.720 / 9.040 µs versus [9.344 / 9.504 at 7H.2](frame-allocation.md#correctness-and-shared-checks) and [10.048 at M1](early.md#1-establish-correctness-and-performance-baselines). Paced CPU medians were 16.10 / 16.17 ms and include presentation waits. The additional [GPU controls](../data/vrx-7h3/controls/percentiles.csv) retain both [sample sets](../data/vrx-7h3/controls/samples.csv.gz), including isolated uploads.

## Reproduction

Run at this revision from the repository root with the archived revisions in Git, Flecs at `../flecs`, SDL3, Vulkan, synchronization validation, glslc, glslangValidator, GNU patch and GNU binutils on x86-64. The [builder](../../benchmarks/external/validation.sh) uses disposable trees and verifies actual validator entry offsets. Use fresh directories. The address and next-owner experiments modify only archived trees. The [owner-only patch](../../benchmarks/external/instances/owner.patch) removes the extra fields and comparisons from a private copy.

```sh
set -euo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
out=$(mktemp -d)
bash benchmarks/external/validation.sh "$out/build" instances > "$out/build.log"
python3 -B benchmarks/external/instances.py lookup "$out/runs" "$out/build"
python3 -B benchmarks/external/instances.py selection "$out/runs" "$out/build"
python3 -B benchmarks/external/instances/report.py "$out/runs" > "$out/comparison.csv"
bash benchmarks/vrx/gpu/graph/current.sh "$out/graph"
bake rebuild
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash examples/smoke.sh
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json bash vendor/vrx/tests/run.sh --placement
bash benchmarks/run.sh --gpu > "$out/after.log"
bash benchmarks/run.sh --gpu > "$out/repeat.log"
bash benchmarks/run.sh --gpu-controls "$out/controls"
```

Recheck the archived samples without a GPU or a build directory.

```bash
set -euo pipefail
data=docs/data/vrx-7h3
for group in lookup selection; do
    python3 -B benchmarks/external/instances.py "$group" "$data" | cmp - <(gzip -dc "$data/$group.csv.gz")
done
python3 -B benchmarks/external/instances/report.py "$data" | cmp - "$data/comparison.csv"
```
