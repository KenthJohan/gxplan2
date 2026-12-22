# Ordering and opaque binning

Use the [historical runner](../../benchmarks/README.md#historical-experiments) at `ff6a675` for the experiment commands below.

[Benchmark index and measurement boundaries](../benchmarks.md)

## Milestone 6D gathering sorting and opaque binning

**Keep sequential validation, fuse phase counting into gathering, and reuse the gathered keys.** Dense IDs can be placed directly. Sparse IDs retain stable radix. On eligible shared geometry, the compiler can plan adjacent state runs without chasing every packet again. No public API, encoder, upload policy or order permission changed. See the [implemented pipeline](../architecture.md#current-recording-and-ordering) and [reproduction commands](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/README.md#ordering-experiments).

On 2026-12-14 we saved the [standard control](../data/vrx-6d/unchanged-standard.csv), [traversal controls](../data/vrx-6d/control-probes/percentiles.csv), [paired controls](../data/vrx-6d/before/percentiles.csv) and standard T2 streams on clean `ce8cfe6` before editing the compiler. Ryzen 7 7800X3D, Linux x86-64, GCC 15.3.0 GNU C11 `-O2 -Wall -Wextra -Werror -pthread`, SDL 3.5.0. CPU tests use SDL doubles. Extended groups keep 101 samples after warm-up. Medians, P95 and P99 are independent ranks 51, 96 and 100.

### Matched 6D results

All 15,352 persistent observations passed independent replay and matched command counts, transfers and occupied peaks. [Before on 1](../data/vrx-6d/before/on-1.csv.gz), [off 1](../data/vrx-6d/before/off-1.csv.gz), [on 2](../data/vrx-6d/before/on-2.csv.gz), [off 2](../data/vrx-6d/before/off-2.csv.gz). [After on 1](../data/vrx-6d/after/on-1.csv.gz), [off 1](../data/vrx-6d/after/off-1.csv.gz), [on 2](../data/vrx-6d/after/on-2.csv.gz), [off 2](../data/vrx-6d/after/off-2.csv.gz) and [all final percentiles](../data/vrx-6d/after/percentiles.csv). Workers record only. First-pair clocks-off medians for 100k inputs, with recording and serial compilation in ns per input and begin-through-compile totals in ms. The last column repeats both totals.

| Scene | Workers | Record before → after | Serial before → after | Total before → after | Final P95 / P99 | Repeat total |
|---|---:|---:|---:|---:|---:|---:|
| identical | 1 | 17.505 → 16.533 | 21.156 → 9.247 | 3.887 → 2.584 | 2.789 / 2.931 | 3.896 → 2.547 |
| identical | 8 | 3.057 → 3.041 | 19.489 → 8.636 | 2.273 → 1.184 | 1.272 / 1.345 | 2.185 → 1.147 |
| materials | 1 | 17.008 → 16.634 | 29.610 → 13.700 | 4.698 → 3.051 | 3.318 / 3.362 | 4.297 → 3.113 |
| materials | 8 | 3.088 → 2.504 | 25.876 → 12.239 | 2.919 → 1.527 | 1.621 / 1.712 | 2.882 → 1.557 |
| phases | 1 | 14.836 → 18.166 | 29.134 → 16.920 | 4.433 → 3.473 | 3.708 / 3.795 | 4.994 → 3.365 |
| phases | 8 | 3.093 → 3.030 | 26.194 → 12.971 | 2.947 → 1.610 | 1.670 / 1.711 | 2.954 → 1.621 |
| sorted | 1 | 14.531 → 16.672 | 12.952 → 8.716 | 2.762 → 2.552 | 2.693 / 2.788 | 3.247 → 2.404 |
| unique | 1 | 16.878 → 17.208 | 55.760 → 47.547 | 7.267 → 6.475 | 6.847 / 6.993 | 7.287 → 6.428 |
| unique | 8 | 3.017 → 3.015 | 54.029 → 47.103 | 5.711 → 5.013 | 5.262 / 5.613 | 5.769 → 4.865 |

Indexed T1 stays at 80 B. Identical, materials, phases and unique emit 1, 256, 1,024 and 100,000 draws respectively, at 192, 28.64, 28.42 and 68.00 T2 B per emitted draw. Each transfers 8 MB in one optimized copy. Peaks stay at 19,325,356 / 19,341,676 / 19,391,296 / 29,725,252 B. Eight-worker identical recording speedup was 5.44× and 6.74× after the change. Recording code did not change. At eight workers the first instrumented four-phase medians in µs changed from 182 to 152 gathering, 164 to 88 partitioning, 900 to 245 ordering, 588 to 43 batching and 408 to 410 instance gathering. Gathering now includes the phase histogram and layout reduction. Partitioning includes prefix calculation, any scatter and phase setup.

**Validation locality.** The [unchanged fixed-packet test](validation.md#fixed-packet-traversal) gave shared sequential 3.40 / 3.38 → 3.38 / 3.40 ns per draw and unique 7.73 / 7.27 → 7.36 / 7.58. See [before 1](../data/vrx-6d/control-probes/traversal-1.csv), [before 2](../data/vrx-6d/control-probes/traversal-2.csv), [after 1](../data/vrx-6d/after-probes/traversal-1.csv), [after 2](../data/vrx-6d/after-probes/traversal-2.csv) and [probe tails](../data/vrx-6d/after-probes/percentiles.csv). In unpinned one-worker phases, validation rose from 3.35 / 3.37 to 4.17 / 4.19 ns, outside that pair’s spread. At eight workers it stayed near 3.37. [CPU 2, old/new/new/old](../data/vrx-6d/affinity.csv.gz) repeated the one-worker controls at 3.47 / 3.38 / 3.41 / 3.45 ns for phases and 3.44 / 3.38 / 3.38 / 3.41 for materials. The unpinned increase did not reproduce with fixed placement. There is no cache-counter attribution.

### Independent ordering experiments

The [matrix](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/vrx/cpu/vrx_ordering.c) fills four arenas with 100,000 single-instance logical-ID packets. One or four phases vary independently of constant or hashed state (four pipelines × 64 materials), per-phase rank or rank × 20,011 + 19, and contiguous, striped or shuffled worker assignments. Striped spans are locally ascending. Churn replaces 10% and moves another 10% between states each frame, using eight geometries. An independent comparison sort defines expected phase, state and sequence. Each group checks reference once and warms one optimized call. Every trial checks expanded T2 draws, geometry, logical IDs and matrix indices outside the complete compile call. The [first control](../data/vrx-6d/matrix-before.csv.gz) and [final](../data/vrx-6d/matrix-after.csv.gz) used CPU replay. The reversed [final repeat](../data/vrx-6d/matrix-repeat-after.csv.gz) and [control repeat](../data/vrx-6d/matrix-repeat-before.csv.gz) also validated T2 against a four-entry SDL pipeline table. [Checked percentiles](../data/vrx-6d/ordering.csv) cover 34,441 observations including the experiments below. [Summary checker](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/tools/vrx_ordering.py).

For the temporary kernels the common [radix control](../data/vrx-6d/experiments/radix.csv.gz) uses the known single interval per phase, zero depth and no effects. Its sequence timer includes order detection, ordering and uniqueness. Bin metadata timing covers classification through scatter. Both are nested in sort. All costs below are µs including initialization and downstream work. Extra bytes are occupied experimental storage over the matching VRX peak. Fixed stack counters are excluded unless explicitly charged. These restricted kernels were removed after comparison.

| Four phases, dense random state, shuffled | Gather | Partition | Validate | Sequence | Serial | P95 / P99 | Extra B |
|---|---:|---:|---:|---:|---:|---:|---:|
| [radix](../data/vrx-6d/experiments/radix.csv.gz) | 180 | 204 | 337 | 458 | 2,861 | 3,149 / 3,350 | 0 |
| [fused](../data/vrx-6d/experiments/fused.csv.gz) | 210 | 127 | 338 | 458 | 2,797 | 2,953 / 2,968 | 0 |
| [prefix](../data/vrx-6d/experiments/prefix.csv.gz) | 176 | 123 | 336 | 451 | 2,744 | 2,804 / 2,979 | 64 |
| [direct](../data/vrx-6d/experiments/direct.csv.gz) | 171 | 0 | 506 | 457 | 2,784 | 2,854 / 2,883 | 64 |

The [fused histogram](../data/vrx-6d/experiments/fused.csv.gz) counts in the original walk and scatters after validation. The [worker prefix](../data/vrx-6d/experiments/prefix.csv.gz) builds 16 counts, converts them to phase-major worker starts and writes from gathered references. [Direct placement](../data/vrx-6d/experiments/direct.csv.gz) counts packet headers first, then validates in arena order while writing directly to final phase ranges. Its scatter is charged to validation. For ordered random state direct placement took 2,397 µs against 2,514 µs separate. The final global histogram and prefix need no worker × phase allocation and skip scatter for grouped phases. With the retained layout classification, shuffled gather and partition medians were 151 and 126 µs, below the worker-prefix pair’s combined cost.

| One phase, random state | Dense ordered serial | Dense striped serial | Dense shuffled sequence | Dense shuffled serial | Sparse striped serial | Sparse shuffled serial |
|---|---:|---:|---:|---:|---:|---:|
| [radix](../data/vrx-6d/experiments/radix.csv.gz) | 2,158 | 2,735 | 572 | 2,726 | 2,665 | 2,735 |
| [early](../data/vrx-6d/experiments/early.csv.gz) | 2,111 | 2,687 | 563 | 2,610 | 2,583 | 2,651 |
| [detect](../data/vrx-6d/experiments/detect.csv.gz) | 2,081 | 2,706 | 563 | 2,717 | 2,621 | 2,703 |
| [dense](../data/vrx-6d/experiments/dense.csv.gz) | 2,115 | 2,233 | 159 | 2,312 | 2,682 | 2,762 |
| [merge](../data/vrx-6d/experiments/merge.csv) | — | 2,337 | 613 | 2,774 | 2,327 | 2,774 |
| [compact](../data/vrx-6d/experiments/compact.csv.gz) | 2,748 | 2,746 | 619 | 2,768 | 2,659 | 2,761 |
| [histogram](../data/vrx-6d/experiments/histogram.csv.gz) | 2,287 | 2,740 | 598 | 2,731 | 2,592 | 2,685 |

- Early state keys in the high word avoid scattered key construction. Detecting zero state and strictly ascending IDs during gathering cost 203 versus 179 µs on mixed ordered input. Constant dense ordered serial fell from 1,233 to 1,056 µs. Mixed shuffled changed only from 2,726 to 2,717. Keep early keys and detect varying state bits and strict increase together in the phase scan, covering arbitrary constant state.
- Dense placement includes clearing scratch and rejecting occupied slots. Removing shared low bits also handles interleaved strides without allocating by maximum ID. The final phase can exchange spans after placement or an odd radix pass. Only sorted subintervals need copy-back. Sparse radix rejects adjacent duplicates. Neither path uses state as part of identity.
- Pairwise merging four checked, equal ascending spans helped sparse striped input. It cost about 42 µs extra on shuffled random input and lost to direct placement on dense stripes. General worker/phase runs would also need boundaries. Keep the sparse radix path. Compact 8-byte sequence/index pairs needed reconstruction into another 1.6 MB of references. Four simultaneous byte histograms used 4 KiB of stack versus 1 KiB and paid for constant digits on ordered inputs. Reject both.

### Opaque bins and batch preparation

One phase, shuffled dense random state, µs. Last column uses the sparse changing population. All trials include the ordinary compiler through emission. Geometry is fixed per state in these fixtures so binning preserves logical ties. A geometry tie-breaker in general opaque work would violate the declared order.

| Strategy | Metadata | Batch | Instances | Serial | P95 / P99 | Extra B | Churn serial |
|---|---:|---:|---:|---:|---:|---:|---:|
| [radix](../data/vrx-6d/experiments/radix.csv.gz) | — | 701 | 436 | 2,726 | 2,776 / 2,807 | 0 | 3,132 |
| [count](../data/vrx-6d/experiments/count.csv) | 961 | 697 | 435 | 3,251 | 3,318 / 3,333 | 133,120 | 3,684 |
| [hash](../data/vrx-6d/experiments/hash.csv) | 1,345 | 699 | 434 | 3,635 | 3,699 / 3,719 | 133,120 | 4,107 |
| [persistent](../data/vrx-6d/experiments/persistent.csv) | 1,217 | 702 | 435 | 3,546 | 3,671 / 3,698 | 2,533,120 | 3,983 |
| [ids](../data/vrx-6d/experiments/ids.csv) | 1,065 | 696 | 434 | 3,357 | 3,519 / 3,570 | 133,120 | 3,840 |
| [combined](../data/vrx-6d/experiments/combined.csv) | 1,056 | 3 | 436 | 2,594 | 2,694 / 2,717 | 133,120 | 2,987 |

Counting used a bounded pipeline/material/mesh table with full geometry checks. Hashing used linear probing and sorted live bins. Persistent counts kept synthetic object membership, changed counts on moves and swept stale members each epoch. Object identity used the matrix slot and replacement population. VRX provides no persistent identity in sequence IDs. The dense-ID kernel cleared the map, assigned IDs on first use, wrote them in existing scratch, resolved them and sorted active bins every frame. All rebuilt stable membership in logical order. Reject the extra maps and invalidation. Even the bounded fixture needs 2,048 slots plus active pointers. Four persistent phases charged 10,126,336 extra bytes.

Combined classification checked single-instance compatibility while counting and used bin ends to prepare batches. It cut the separate batch stage to 3 µs but still cost 2,594 µs overall. Instead reuse the original geometry proof and adjacent upper words. The [first integrated sort](../data/vrx-6d/experiments/first.csv.gz) took 2,168 µs. [Classifying inside validation](../data/vrx-6d/experiments/shared.csv.gz) took 1,509 µs but raised validation from 341 to 378 µs. [Moving layout reduction to gathering](../data/vrx-6d/experiments/layout.csv.gz) brought validation back to 334 µs. The final compiler checks the complete frame for single-instance batchable indexed inputs with identical flags, one exact geometry, zero depth and no effects or cuts. Other frames keep general packet checks. Both paths enforce the instance limit per phase.

Execution locality still matters. For constant dense state in one phase, ordered versus shuffled packet access cost 298 versus 693 µs batching and 186 versus 433 gathering instances in 6C. Final batching took 40 versus 40 and instances 182 versus 434. Random-state dense shuffled serial fell from 2,761 to 1,367 µs and four phases from 2,901 to 1,528. The latter P99 was 2,352 µs. Churn used the general path at 3,252 → 2,858 µs. The unique persistent one-worker batch stage rose 402 → 436 µs, while complete serial time fell by over 800 µs.

### Depth buckets and GPU checks

The [depth test](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/vrx/gpu/vrx_overdraw.c) uses a test-only D32 target, less-than depth writes and 64 distinct opaque layers over each of 64 tiles. One opaque phase competes with eight near-to-far phases, each retaining state-first order. Clustered materials change every four layers, cycling materials every layer. The [Vulkan probe](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/support/gpu/vrx_gpu_time.c) counts precise depth-passing samples. Divide by 156,160 covered pixels from readback. This measures successful samples per visible pixel. Shader invocations were not counted. Reference, optimized and last-frame images matched all 480,000 pixels. RTX 5080, driver 620.73.04, SDL Vulkan. [808 measured frames](../data/vrx-6d/overdraw/samples.csv), [two runs and tails](../data/vrx-6d/overdraw/percentiles.csv), 101 per group after two checks and three warm-ups. Times in µs. CPU includes submission and waits. GPU timestamps include uploads and queries and can overlap CPU.

| Material order | Policy | Draws | Passed | Layers | Compile | CPU | GPU | GPU P95 / P99 | GPU repeat |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Clustered | State | 8 | 1,249,280 | 8 | 59.29 | 160.25 | 32.54 | 42.78 / 43.26 | 32.90 |
| Clustered | Buckets | 16 | 312,320 | 2 | 64.29 | 166.05 | 33.79 | 43.07 / 44.32 | 34.24 |
| Cycling | State | 8 | 1,249,280 | 8 | 59.99 | 162.14 | 33.02 | 42.27 / 43.30 | 33.73 |
| Cycling | Buckets | 64 | 1,249,280 | 8 | 67.23 | 173.03 | 34.50 | 43.23 / 44.45 | 34.69 |

Keep state-first ordering. Fewer passing samples did not repay the additional draws with these shaders. Results are specific to this workload and device. The [6B regression sweep](../data/vrx-6d/uploads/samples.csv.gz) matched all 6,060 6C frames on counts, bytes and peaks, including untouched gaps. [Run 1](../data/vrx-6d/uploads/percentiles.csv) retained 1 / 2 / 8,192 copies at 5.312 / 6.144 / 7,483 µs for contiguous / alternating / gapped writes. Mixed 1,024 retained three copies at 106.08 µs. [Twelve paced frames](../data/vrx-6d/demo.csv) measured 9,040 ns GPU and 16.29 ms CPU versus 8,928 ns / 15.88 ms in 6C and 10,048 ns / 15.19 ms in M1.

### Standard 6D comparison

Optimized begin-through-compile ns including worker startup. [M1](../data/vrx-baseline.csv) predates backend begin and split timings. All 22 shared rows retain logical results. All 32 [6C](../data/vrx-6c/standard.csv), [fresh](../data/vrx-6d/unchanged-standard.csv), [final](../data/vrx-6d/standard.csv) and [repeat](../data/vrx-6d/standard-repeat.csv) rows match on commands, bytes and peaks. The first measured T2 streams compared byte for byte in both modes with the saved control. [SHA-256 manifest](../data/vrx-6d/replay.sha256). Expanded tests cover dense and sparse cross-worker duplicates, high bits, repeated IDs in different phases, changed geometry, layouts and permissions, limits, rollback, moving boundaries, effects, depth and painter order.

| Scene, workers | M1 | 6C | Fresh | Final | Repeat |
|---|---:|---:|---:|---:|---:|
| empty 1 | 160 | 762 | 511 | 632 | 642 |
| tiny 1 | 350 | 852 | 671 | 832 | 842 |
| sorted 1 | 3,228,142 | 2,642,685 | 2,741,791 | 2,197,002 | 2,204,526 |
| identical 1 | 3,243,440 | 3,208,485 | 3,331,204 | 2,267,754 | 2,312,899 |
| identical 2 | 4,533,866 | 2,921,568 | 2,820,880 | 1,808,044 | 1,764,342 |
| identical 4 | 3,832,944 | 2,398,098 | 2,416,522 | 1,388,127 | 1,370,575 |
| unique 1 | 7,354,486 | 6,581,687 | 6,649,073 | 5,915,901 | 5,892,257 |
| materials 1 | 3,996,490 | 4,011,728 | 4,161,298 | 2,671,920 | 2,643,617 |
| transparent 4 | 54,082 | 53,340 | 54,091 | 53,099 | 69,821 |
| painter 4 | 52,849 | 53,270 | 52,388 | 51,737 | 51,166 |
| uploads 1 | 27,691 | 51,797 | 49,392 | 53,961 | 72,265 |
| mixed_16MiB 1 | — | 133,009 | 136,506 | 177,151 | 141,545 |
| fragmented 1 | — | 90,840 | 91,922 | 89,919 | 95,389 |
| interleaved 1 | — | 90,129 | 91,301 | 89,628 | 92,193 |
| pair_direct 1 | — | 1,021 | 812 | 731 | 741 |
| pair 1 | — | 1,002 | 792 | 711 | 721 |

The five-trial upload and tiny-frame results varied. [101 inline samples per group on CPU 2](../data/vrx-6d/inline.csv.gz) in old/new/new/old order measured contiguous 53.38 / 50.00 / 51.21 / 51.03 µs and mixed 16 MiB 145.45 / 134.00 / 133.46 / 132.36 µs. The short-series upload increase did not persist. Empty and one-draw costs still exceed M1. Retain the [integrated regression controls](../../TODO-DONE.md#6g-real-gpu-performance-and-integration).
