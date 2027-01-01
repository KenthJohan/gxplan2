# Validation and recording

Use the [historical runner](../../benchmarks/README.md#historical-experiments) at `ff6a675` for the experiment commands below.

[Benchmark index and measurement boundaries](../benchmarks.md)

## Milestone 6C validation and recording efficiency

**Validate in worker arena order.** The previous compiler walked packet pointers after sorting by material. Changing only pointer order approximately doubled the cost of the same checks. The [new path](../architecture.md#current-recording-and-ordering) validates the gathered references before any permutation, reuses exact geometry matches and checks dense matrix ownership in bulk. Recording writes the typed packet directly and checks live identities without following allocation pointers. The public API, packet layout, ordering algorithms, allocator and copy policy are unchanged.

On 2026-12-14 we saved the [standard series](../data/vrx-6c/unchanged-standard.csv), [paired controls](../data/vrx-6c/before/percentiles.csv) and [GPU sweep](../data/vrx-6c/before-uploads/samples.csv.gz) on clean `6afbe15` before editing the implementation. Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 GNU C11 `-O2 -Wall -Wextra -Werror -pthread`, SDL 3.5.0. CPU tests use SDL doubles. All persistent groups discard one warm-up and retain 101 trials. Medians, P95 and P99 use independent ranks 51, 96 and 100. CPU placement follows the OS scheduler except where explicitly pinned. See [reproduction commands](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/README.md#validation-and-recording-experiments).

### Fixed packet traversal

The [probe](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/vrx/cpu/vrx_traversal.c) records 100,000 indexed packets once, in descending sequence with the standard 256 material assignments and one matrix per draw. It checks both compiler modes, T2 validation, material order, ties and expanded indices first. It rotates three views of those same packet addresses between trials. Sequential follows increasing arena addresses, random uses a seeded Fisher–Yates permutation and material follows execution order. Each view costs 1.6 MB of test storage outside VRX. Only the validator call is timed. The second fixture changes slice offsets to eliminate geometry reuse, keeping material assignments, buffer sizes and allocation pattern fixed. Full handle values stay fixed within each comparison.

Median ns per draw, first run / repeat. The control calls the original phase validator with each span. The new build passes it directly to the packet validator. Production validation follows the sequential traversal. No material lookup occurs in either validator.

| Geometry | Traversal | 6B control | 6C |
|---|---|---:|---:|
| Shared | Sequential | 8.55 / 8.54 | 3.36 / 3.37 |
| Shared | Random | 17.27 / 17.18 | 6.85 / 6.85 |
| Shared | Material | 17.64 / 17.51 | 6.92 / 6.91 |
| Unique | Sequential | 8.75 / 8.52 | 7.29 / 7.55 |
| Unique | Random | 17.27 / 17.13 | 11.09 / 11.11 |
| Unique | Material | 17.73 / 17.49 | 11.11 / 11.12 |

[Old run 1](../data/vrx-6c/traversal-before.csv), [old repeat](../data/vrx-6c/traversal-before-2.csv), [new run 1](../data/vrx-6c/after-probes/traversal-1.csv), [new repeat](../data/vrx-6c/after-probes/traversal-2.csv). The old executable was retained and run again after the new probes. See [control and candidate tails](../data/vrx-6c/probes.csv) and [final tails](../data/vrx-6c/after-probes/percentiles.csv). Both geometries show the same original penalty for scattered reads over 8 MB of packets. The comparison isolates locality but cannot quantify cache misses or DRAM bandwidth. The [6A counter restriction](controls.md#hardware-counters) remains in effect.

### Validation experiments

Each linked variant ran the same four one-worker groups of the persistent `--controls` harness with compiler clocks enabled. Each row adds one change to the preceding retained variant. Each cell gives **validation ns per input / total median ms**. Total includes frame setup, matrix writes, synchronization and compilation. [Stage bounds](baselines.md#compiler-timing-and-trust-boundaries) and independent CPU replay were checked on every trial. The raw files include all stage samples and memory counts.

| Variant | Identical | Unique | Four phases | Random materials |
|---|---:|---:|---:|---:|
| [6B sorted control](../data/vrx-6c/sorted-control.csv.gz) | 9.17 / 4.828 | 9.20 / 7.935 | 17.96 / 6.789 | 18.07 / 6.610 |
| [Before partition and sort](../data/vrx-6c/presort.csv.gz) | 10.42 / 4.802 | 10.40 / 7.911 | 10.43 / 5.859 | 10.44 / 5.767 |
| [Reuse matching geometry](../data/vrx-6c/shared.csv.gz) | 6.23 / 4.601 | 10.45 / 7.877 | 6.20 / 5.553 | 6.18 / 5.350 |
| [Bulk matrix coverage](../data/vrx-6c/bulk.csv.gz) | 4.22 / 4.377 | 8.94 / 7.778 | 4.20 / 5.330 | 4.22 / 5.128 |
| [Separate compact ranges, rejected](../data/vrx-6c/compact-sidecar.csv.gz) | 4.70 / 4.461 | 9.25 / 7.839 | 4.65 / 5.266 | 4.68 / 5.210 |
| [Descriptor and extent checks](../data/vrx-6c/descriptor.csv.gz) | 4.21 / 4.354 | 8.19 / 7.799 | 4.20 / 5.317 | 4.20 / 5.147 |
| [Direct packet writes](../data/vrx-6c/direct.csv.gz) | 4.21 / 4.028 | 7.68 / 7.192 | 3.76 / 4.875 | 4.21 / 4.881 |
| [Dense live identities](../data/vrx-6c/live.csv.gz) | 4.15 / 3.865 | 7.41 / 7.247 | 4.16 / 4.958 | 4.16 / 4.717 |

- **Keep pre-sort validation.** It reduced random-material serial time from 4.425 to 3.604 ms. On identical and unique input the old traversal was already regular and the isolated change cost about 1.2 ns per validation. Sequence uniqueness, boundary placement, side effects and stable ties still belong to phase ordering. Batch compatibility still uses the ordered intervals. Submission independently checks inherited bindings and generated tables.
- **Keep exact geometry reuse.** The [registry](../../vendor/vrx/src/rendering/resources/registry.c) validates memory class and legal usage on registration. Its 16-byte resolved descriptor retains identity, size and usage. Binding checks use widened byte ends and products, and power-of-two index alignment after format validation. Frame slices also need useful producer coverage. One pointer per draw type on the stack reuses a complete geometry check only inside that sealed snapshot. Equality covers every field including both handles. Unique validation improved from 8.94 to 8.19 ns with the extent changes alone. The total difference there was within variability.
- **Keep the bulk check.** One aligned, contiguous useful storage range can serve every packet only after checking every slot's ownership byte. An eight-byte interval on the stack then bounds each declared matrix span, including unused trailing slots. Alignment, count, flags, device limit and permission to split remain per packet. Mixed or separated ranges still need exact lookups. The bulk scan can visit unreferenced slots in a large dense allocation. Its cost is in validation. No validation result survives recompilation.
- **Reject a second compact stream.** Writing offset and length into existing radix scratch took 800,000 B of stores per 100k indexed draws plus a second read pass. This needed no extra reservation. Validation rose in all four groups. Four-phase total moved down 0.064 ms while P99 rose from 5.677 to 5.751 ms. The other three medians worsened. Keep the range fields in T1.

### Recording in isolation

The [recording probe](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/vrx/cpu/vrx_recording.c) rotates four independent loops across persistent threads with compiler clocks off. Each loop has a fresh generation and a total of 100k inputs. Raw writes fill 80-byte records in test storage. The next two loops call the real registry pin operation with frame handles or with two persistent registrations. Both check the frame storage identity. Only the latter publishes a shared mask, with first use included in each trial. The full loop calls the indexed encoder on static geometry. Matrix initialization, checking packet fields and pins, compilation, checking all generated indices and cancellation are outside the timed loops. There are two clock reads per worker loop. Dispatch time includes the barriers.

Longest worker median in ns divided by 100,000, old → new, first runs. These are elapsed costs per input across the pool. The loops have different instruction and memory traffic, so subtracting their times cannot isolate the cost of one atomic operation.

| Workers | Raw writes | Frame handles | Static handles and pins | Full encoder | Final encoder P95 / P99 ns per input |
|---:|---:|---:|---:|---:|---:|
| 1 | 1.44 → 1.48 | 4.28 → 2.01 | 4.30 → 2.56 | 14.88 → 13.90 | 15.58 / 16.24 |
| 2 | 0.74 → 0.72 | 2.16 → 1.01 | 2.14 → 1.14 | 8.35 → 7.61 | 8.00 / 8.85 |
| 4 | 0.40 → 0.39 | 1.06 → 0.50 | 1.18 → 0.62 | 4.20 → 3.79 | 4.61 / 4.74 |
| 8 | 0.37 → 0.39 | 0.94 → 0.50 | 1.06 → 0.62 | 3.07 → 2.26 | 2.32 / 2.48 |

[Control](../data/vrx-6c/record-before.csv), [control repeat](../data/vrx-6c/record-before-2.csv), [direct writes](../data/vrx-6c/record-direct.csv), [live table](../data/vrx-6c/record-live.csv), [final](../data/vrx-6c/after-probes/record-1.csv) and [final repeat](../data/vrx-6c/after-probes/record-2.csv). The [summary checker](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/tools/vrx_efficiency.py) verifies group completeness and timing bounds.

**Keep direct writes and the live table.** GCC copied the old 64-byte temporary through the stack across the pin call. The encoder now fills the reserved payload after validation. Direct writes alone reduced one-worker encoder time to 13.92 ns and the live table candidate measured 12.98 ns. The repeat control and final isolated encoder measured 13.28 and 13.47 ns, so the isolated single-worker gain varies. With matrix writes in the matched candidate series, identical recording fell from 21.49 to 18.64 to 17.48 ns. The inline standard result fell from 18.08 to 13.18 ns versus 14.00 in M4 and 17.97 in M5. This accounts for a substantial part of the observed regression without assigning all historical variation to one change.

The registry spends 256 B per registry on live handles, outside frame peaks, and removes the per-allocation release flag. Checking this table avoids pointer chasing without caching liveness across calls. Keep first-use pin publication. The small gap between frame and static loops does not justify delaying pinning. An application can release a buffer between successful recordings, before compilation sees any packets.

### Matched 6C results

[Before clocks on 1](../data/vrx-6c/before/on-1.csv.gz), [off 1](../data/vrx-6c/before/off-1.csv.gz), [on 2](../data/vrx-6c/before/on-2.csv.gz), [off 2](../data/vrx-6c/before/off-2.csv.gz) and [before percentiles](../data/vrx-6c/before/percentiles.csv). [After on 1](../data/vrx-6c/after/on-1.csv.gz), [off 1](../data/vrx-6c/after/off-1.csv.gz), [on 2](../data/vrx-6c/after/on-2.csv.gz), [off 2](../data/vrx-6c/after/off-2.csv.gz) and [after percentiles](../data/vrx-6c/after/percentiles.csv). All 15,352 persistent observations passed replay and matched counts and footprints by workload. The [paired checker](../../benchmarks/tools/vrx_percentiles.py) checked all eight files together. The new partition timer covers one continuous interval including phase setup. Gathering ends before resolution. The outer intervals are unchanged.

First runs, old → new. Validation uses compiler clocks on. Recording including matrix writes, serial and total use clocks off. Stage columns give ns per input. Total is begin through compile in ms. The last column gives the second pair's total medians.

| 100k scene | Workers | Validate | Record | Serial | Total | Final P95 / P99 | Repeat total |
|---|---:|---:|---:|---:|---:|---:|---:|
| Sorted | 1 | 10.16 → 3.34 | 18.66 → 17.61 | 18.94 → 14.83 | 3.775 → 3.236 | 3.437 / 3.471 | 4.355 → 3.244 |
| Identical | 1 | 8.94 → 3.96 | 20.96 → 17.53 | 27.58 → 21.13 | 4.872 → 3.896 | 4.186 / 4.225 | 4.504 → 3.901 |
| Identical | 8 | 9.08 → 3.36 | 4.07 → 2.41 | 24.59 → 18.91 | 2.900 → 2.186 | 2.269 / 2.306 | 2.859 → 2.218 |
| Unique | 1 | 9.20 → 7.12 | 21.03 → 17.19 | 57.60 → 55.25 | 7.884 → 7.258 | 7.509 / 7.624 | 7.818 → 7.205 |
| Unique | 8 | 9.46 → 7.06 | 3.98 → 3.00 | 55.77 → 52.96 | 5.978 → 5.575 | 5.847 / 5.970 | 5.892 → 5.720 |
| Four phases | 1 | 17.96 → 3.34 | 21.28 → 17.39 | 46.47 → 32.13 | 6.800 → 4.943 | 5.179 / 5.201 | 6.778 → 4.984 |
| Four phases | 8 | 14.34 → 3.35 | 4.04 → 3.04 | 37.12 → 25.99 | 4.127 → 2.919 | 3.085 / 3.184 | 4.113 → 2.851 |
| Materials | 1 | 18.24 → 3.33 | 21.60 → 17.61 | 44.37 → 29.55 | 6.611 → 4.707 | 4.962 / 5.074 | 6.080 → 4.740 |
| Materials | 8 | 14.81 → 3.32 | 3.44 → 3.04 | 37.34 → 25.84 | 4.117 → 2.911 | 2.994 / 3.178 | 4.169 → 2.840 |

One-worker validation as a fraction of serial time in the first instrumented run fell from 40.9% to 12.4% on materials, 38.7% to 11.5% on phases and 33.9% to 18.9% on identical. Eight-worker recording speedup on identical was 7.29× and 5.82×. For phases it was 5.71× and 7.54×. The unique repeat at eight workers recorded slightly slower, 2.88 → 3.01 ns, despite the lower total. With clocks off, empty total was 220 → 210 ns and tiny was 6,953 → 6,963 ns with P99 rising from 7,754 to 10,079 ns. Tiny P99 fell on repeat. Dispatch still dominates one-draw timings.

Identical, unique, materials and phases retained [M5 command ratios](baselines.md#draw-choice-and-representation) and respective peaks of 19,325,356 / 29,725,252 / 19,341,676 / 19,391,296 B. Each uses 80 B per indexed input and emits 1 / 100,000 / 256 / 1,024 draws with 192 / 68.00 / 28.64 / 28.42 T2 bytes per emitted draw. Each optimized frame still transfers all 8,000,000 useful bytes in one copy.

**Standard comparison.** Optimized CPU ns for the historical inline series. See [M1](../data/vrx-baseline.csv), [M5](../data/vrx-milestone-5.csv), [6B](../data/vrx-6b/standard.csv), [fresh control](../data/vrx-6c/unchanged-standard.csv), [control repeat](../data/vrx-6c/unchanged-repeat.csv), [6C](../data/vrx-6c/standard.csv) and [repeat](../data/vrx-6c/standard-repeat.csv). Parallel rows include thread startup. M1 excludes backend begin, and its stage boundaries differ. See [measurement boundaries](../benchmarks.md#sources-and-measurement-boundaries). All 22 shared M1 rows retained draws, instances and useful payload. All 32 rows matched 6B including bindings, copies, transfer bytes and peaks.

| Workload | Workers | M1 | M5 | 6B | Fresh 6B | 6C | Repeat 6C |
|---|---:|---:|---:|---:|---:|---:|---:|
| empty | 1 | 160 | 632 | 631 | 501 | 762 | 632 |
| tiny | 1 | 350 | 872 | 871 | 701 | 852 | 832 |
| sorted | 1 | 3,228,142 | 3,644,221 | 3,700,787 | 3,685,608 | 2,642,685 | 2,717,185 |
| identical | 1 | 3,243,440 | 4,338,200 | 4,270,473 | 4,315,907 | 3,208,485 | 3,380,075 |
| identical | 2 | 4,533,866 | 3,776,840 | 3,577,776 | 3,671,271 | 2,921,568 | 2,855,594 |
| identical | 4 | 3,832,944 | 3,636,065 | 3,086,146 | 3,116,843 | 2,398,098 | 2,395,273 |
| unique | 1 | 7,354,486 | 7,606,117 | 7,444,885 | 7,273,191 | 6,581,687 | 6,616,192 |
| materials | 1 | 3,996,490 | 5,942,062 | 5,914,721 | 5,945,246 | 4,011,728 | 4,126,162 |
| transparent | 4 | 54,082 | 53,430 | 53,009 | 54,222 | 53,340 | 52,518 |
| painter | 4 | 52,849 | 52,578 | 56,025 | 54,572 | 53,270 | 57,798 |
| uploads | 1 | 27,691 | 67,697 | 48,801 | 49,142 | 51,797 | 54,041 |
| mixed_16MiB | 1 | — | 139,621 | 136,796 | 139,070 | 133,009 | 133,500 |
| fragmented | 1 | — | 109,535 | 91,551 | 90,069 | 90,840 | 95,418 |
| interleaved | 1 | — | 104,455 | 95,378 | 91,041 | 90,129 | 91,481 |
| pair_direct | 1 | — | 852 | 842 | 832 | 1,021 | 811 |
| pair | 1 | — | 842 | 822 | 812 | 1,002 | 792 |

Random materials remain slightly above M1 and the one-worker identical result straddles M1. Empty and one-draw frames still exceed M1. Both two-input cases were slower on the first run and faster on repeat. The persistent results provide stronger evidence for the large streams.

### Correctness and 6B upload checks

The expanded [range suite](../../vendor/vrx/tests/stream.c) puts a valid geometry immediately before an invalid draw and reverses the pair in execution order. It also checks two worker arenas, adjacent allocations, exact ends, wrapping spans, insufficient instances and an untyped hole inside useful storage. [Lifetime tests](../../vendor/vrx/tests/resources.c) release an indexed pin between recordings, verify that a failed pin does not retain another buffer and recompile the original draw before cancellation. Both old and new builds passed the expanded suites. Existing cases retain slot reuse through outstanding fences, stale generation and encoder rejection, usage and attachment errors, duplicate sequences, transparent and painter order, side effects, splits, rollback and corrupted T2 rejection while mapped.

For an additional differential check, we wrote the first measured trial's `list.buffer[0..head)` before cancellation in both builds of the standard harness. All 32 corresponding files compared byte for byte, including reference mode. The [hashes](../data/vrx-6c/replay.sha256) describe this fixed process order and revision. The independent oracle also checked the expanded draws and replayed destinations on every trial.

On the GeForce RTX 5080, driver 620.73.04, SDL Vulkan, we repeated the [6B direct sweep](allocation.md#fixed-64-kib-sweep) on the same budgets. [Before samples](../data/vrx-6c/before-uploads/samples.csv.gz), [before summary](../data/vrx-6c/before-uploads/percentiles.csv), [after samples](../data/vrx-6c/after-uploads/samples.csv.gz) and [after summary](../data/vrx-6c/after-uploads/percentiles.csv) include 6,060 frames per build. Every matched frame retained actual Vulkan region counts, byte totals and occupied memory. All download and gap sentinel checks passed. Run 1 medians in µs follow. CPU includes waits. GPU covers the command buffer. The stages overlap.

| Scene | Copies | CPU before → after | GPU before → after | Final GPU P95 / P99 |
|---|---:|---:|---:|---:|
| Contiguous | 1 | 66.16 → 66.26 | 5.312 → 5.344 | 5.376 / 5.376 |
| Alternating | 2 | 79.11 → 78.60 | 6.144 → 6.144 | 6.176 / 6.208 |
| Gapped | 8,192 | 7,589 → 7,474 | 7,619 → 7,467 | 7,511 / 7,525 |
| Mixed 4 | 3 | 835.26 → 836.43 | 106.37 → 106.53 | 115.81 / 120.03 |
| Mixed 64 | 3 | 839.38 → 850.97 | 106.02 → 106.91 | 115.87 / 121.44 |
| Mixed 1,024 | 3 | 892.56 → 877.30 | 106.21 → 106.40 | 120.10 / 120.67 |

Run 3 repeated at 5.344 µs contiguous and 6.144 µs alternating. The mixed 1,024 GPU median was 106.21 µs. Backend validation for that scene varied from 106.98 / 113.16 µs before to 115.87 / 111.78 µs after in the two probed runs. The [paced demo](../data/vrx-6c/demo.csv) had 8,928 ns median GPU and 15.88 ms CPU over twelve frames, versus 8,960 ns / 16.32 ms in 6B and 10,048 ns / 15.19 ms in M1. The separate image comparison matched 480,000 pixels.

**Upload variability.** The short standard series showed slower contiguous CPU trials. In [ten matched pairs](../data/vrx-6c/upload-repeat.csv) of standard binaries with alternating launch order, medians of the optimized medians were 48.63 → 48.91 µs. Mixed 16 MiB varied from 135.33 → 149.07 µs, with the change in the producer interval. We retained all trials for a second check using just the four optimized inline upload groups with 101 trials after one warm-up. [Old, new, new, old](../data/vrx-6c/upload-inline.csv.gz) gave 135.16 / 132.60 / 133.75 / 131.55 µs for mixed 16 MiB and 50.85 / 52.14 / 54.52 / 50.23 µs for contiguous. [Three reversed blocks pinned to CPU 2](../data/vrx-6c/upload-affinity.csv.gz) gave pooled contiguous medians of 51.55 → 52.46 µs. Per-run medians spanned 49.77–54.18 and 50.77–56.66 µs. Producer medians were 39.33 → 40.27 µs and compilation 12.02 → 12.05 µs. The small increase lies inside the run spread and preserves the 6B gain over 6A. The allocator and producer code are unchanged. Retain the [6G controls](../../TODO-DONE.md#6g-real-gpu-performance-and-integration) for mixed, gapped and tight staging budgets.
