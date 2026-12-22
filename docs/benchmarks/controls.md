# CPU and GPU measurement controls

[Benchmark index and measurement boundaries](../benchmarks.md)

## Milestone 6A controls

On 2026-12-13 we saved the [standard](../data/vrx-6a/unchanged-standard.csv) and [persistent](../data/vrx-6a/unchanged-extended.csv.gz) runs of `4d873c9` before editing. The controls below use the working tree based on that revision. The compiler, recording, resource and replay algorithms are unchanged. Linux x86-64 7.3.0-15-generic, Ryzen 7 7800X3D (8 cores, 16 threads), GCC 15.3.0, GNU C11 `-O2 -Wall -Wextra -Werror -pthread`, SDL 3.5.0. CPU tests use SDL doubles. Workers use the OS scheduler without affinity. See the [reproduction commands](../../benchmarks/README.md#milestone-6-controls).

**Decision.** Use the compiler-clock-free build for new elapsed-time comparisons and the normal build to attribute costs. Match worker count, input order, build and timing boundaries. Retain the normal standard series for historical context. No optimization was evaluated in 6A.

### Matched standard workloads

Optimized begin-through-compile nanoseconds. Compare the [first run](../data/vrx-6a/standard.csv) and [repeat](../data/vrx-6a/standard-repeat.csv) with [M1](../data/vrx-baseline.csv) and [M5](../data/vrx-milestone-5.csv). One warm-up, then the median trial of five or 101 for the two pair cases. All 32 reference and optimized rows matched M5 and the fresh unchanged build on inputs, command counts, bindings, copies, bytes and peaks. All 22 shared M1 rows retained input and emitted draws, instances and useful payload. The remaining cases have no M1 measurement.

| Scene | Workers | M1 | M5 | Unchanged | 6A | Repeat |
|---|---:|---:|---:|---:|---:|---:|
| empty | 1 | 160 | 632 | 631 | 631 | 631 |
| tiny | 1 | 350 | 872 | 862 | 1,804 | 872 |
| sorted | 1 | 3,228,142 | 3,644,221 | 3,690,297 | 3,641,757 | 3,648,359 |
| identical | 1 | 3,243,440 | 4,338,200 | 4,506,675 | 4,272,247 | 4,282,506 |
| identical | 2 | 4,533,866 | 3,776,840 | 3,734,339 | 3,847,872 | 3,823,266 |
| identical | 4 | 3,832,944 | 3,636,065 | 3,075,346 | 3,094,342 | 3,190,001 |
| unique | 1 | 7,354,486 | 7,606,117 | 7,631,845 | 7,653,616 | 7,773,851 |
| materials | 1 | 3,996,490 | 5,942,062 | 6,119,434 | 5,940,980 | 5,948,805 |
| transparent | 4 | 54,082 | 53,430 | 57,577 | 53,690 | 52,589 |
| painter | 4 | 52,849 | 52,578 | 53,089 | 54,081 | 52,098 |
| uploads | 1 | 27,691 | 67,697 | 64,621 | 86,983 | 68,188 |
| mixed_16MiB | 1 | — | 139,621 | 138,299 | 134,632 | 134,331 |
| fragmented | 1 | — | 109,535 | 109,845 | 106,329 | 106,139 |
| interleaved | 1 | — | 104,455 | 101,360 | 104,295 | 110,668 |
| pair_direct | 1 | — | 852 | 841 | 842 | 851 |
| pair | 1 | — | 842 | 821 | 822 | 832 |

M1 included gathering in sorting and timed compilation separately. Backend and stream begin entered the interval in M2. M4 moved gathering and ordering into compilation. M5 added stage clocks. Single-worker standard runs execute inline, and parallel standard totals include thread creation and join. Compare whole standard totals across those boundaries with caution. M1 has no equivalent persistent-worker series or reliable tail measurements.

One-worker identical and materials remain about 32% and 49% above M1 in the repeat. Small writes still cost 2.46× M1 despite transferring a third as many bytes. The one-draw 1,804 ns trial fell to 872 ns on repeat. Five trials give little evidence for a new regression. See [6B–6F](../../TODO-DONE.md#6-measure-cpu-optimizations-independently) for the open recording, ordering, emission and upload investigations.

### Persistent elapsed time

The [unchanged M5 pre-refactor control](../data/vrx-milestone-5-control.csv.gz) is the historical elapsed-time baseline. The [M5 result](../data/vrx-milestone-5-after-1.csv.gz) and the fresh unchanged run have the newer stage clocks. The [old instrumented build](baselines.md#compiler-timing-and-trust-boundaries) added 600,000 reads for lookups alone per 100k indexed draws. With the other nested probes it raised eight-worker serial medians by 13.77 ms for identical and 13.45 ms for four phases. Those measurements demonstrate probe cost and are excluded from the elapsed-time baseline.

The original eight groups use [the M5 inputs](baselines.md#persistent-compiler-workloads). Four additional worker counts each for unique geometry and random materials use the same reverse, strided distribution. Sorted keeps ascending IDs on one worker. Empty has no dispatch. Tiny sends one draw to the persistent worker. Each group starts a pool outside the frame, discards one warm-up and retains 101 optimized trials. Each trial checks independent replay after the end timestamp. All 7,676 trials matched counts and footprints across builds and repeats. Each of the original eight groups also matched the M5 result.

Times in ms. Serial columns give medians. Total includes setup, producer work, synchronization and serial compilation. The last four columns use normal clocks. See [all percentiles](../data/vrx-6a/percentiles.csv) for every group, recording speedup and the two repeats. Each interval uses independent nearest ranks 51, 96 and 100.

| Scene | Workers | M5 control serial | M5 serial | Unchanged serial | 6A serial 1 | Serial 2 | Total 1 | P95 1 | P99 1 | P99 2 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| identical | 1 | 2.724 | 2.678 | 2.453 | 2.695 | 2.594 | 4.825 | 5.178 | 5.512 | 5.148 |
| identical | 2 | 2.460 | 2.473 | 2.448 | 2.477 | 2.453 | 3.677 | 4.008 | 4.138 | 4.079 |
| identical | 4 | 2.515 | 2.472 | 2.447 | 2.480 | 2.436 | 3.098 | 3.429 | 3.628 | 3.318 |
| identical | 8 | 2.484 | 2.446 | 2.456 | 2.467 | 2.467 | 2.857 | 3.029 | 3.192 | 2.987 |
| phases | 1 | 4.304 | 4.437 | 4.603 | 4.345 | 4.381 | 6.226 | 6.307 | 6.706 | 6.917 |
| phases | 2 | 4.238 | 4.445 | 4.378 | 4.360 | 4.391 | 5.528 | 5.879 | 6.157 | 6.208 |
| phases | 4 | 4.391 | 4.202 | 4.203 | 4.199 | 4.214 | 4.805 | 4.938 | 5.166 | 5.432 |
| phases | 8 | 3.736 | 3.731 | 3.732 | 3.747 | 3.732 | 4.106 | 4.303 | 4.466 | 4.648 |

Eight-worker recording speedups were 5.45× and 4.77× for identical, 6.14× and 4.59× for phases. Serial compilation still takes roughly 86% and 91% of their first-run total medians. The two four-phase serial medians differ by 0.4%, while total P99 varies by 4.1%. Keep both tails.

### Timer cost and stage ranking

We ran [on 1](../data/vrx-6a/on-1.csv.gz), [off 1](../data/vrx-6a/off-1.csv.gz), [on 2](../data/vrx-6a/on-2.csv.gz), [off 2](../data/vrx-6a/off-2.csv.gz) in that order. The only build flag difference was `-DVRX_BENCH_NO_COMPILER_TIMERS`. It removes 15 compiler clock reads per populated frame and 14 per empty frame. Backend begin, harness clocks, worker timing and command accounting remain in both. The [summary checker](../../benchmarks/tools/vrx_percentiles.py) checks paired timer settings, signatures, sample IDs and [timing identities](baselines.md#compiler-timing-and-trust-boundaries). Disabled measurements and the derived remainder are unavailable. Outer serial and total intervals stay measurable.

Serial medians and on minus off differences in **ns**. Deltas compare successive runs on identical workloads. They include scheduling and build variation. Negative values illustrate noise. The empty and tiny results show why a fixed correction per draw would mislead.

| Scene | Workers | On 1 | Off 1 | Difference 1 | On 2 | Off 2 | Difference 2 |
|---|---:|---:|---:|---:|---:|---:|---:|
| empty | 1 | 391 | 81 | +310 | 391 | 81 | +310 |
| identical | 1 | 2,695,025 | 2,652,154 | +42,871 | 2,593,605 | 2,633,359 | -39,754 |
| identical | 2 | 2,476,685 | 2,463,060 | +13,625 | 2,453,011 | 2,453,152 | -141 |
| identical | 4 | 2,480,132 | 2,485,031 | -4,899 | 2,435,770 | 2,465,485 | -29,715 |
| identical | 8 | 2,466,787 | 2,487,967 | -21,180 | 2,467,298 | 2,461,257 | +6,041 |
| materials | 1 | 4,443,658 | 4,252,018 | +191,640 | 4,422,047 | 4,425,404 | -3,357 |
| materials | 2 | 4,215,670 | 4,240,026 | -24,356 | 4,176,988 | 4,186,817 | -9,829 |
| materials | 4 | 4,192,717 | 4,191,315 | +1,402 | 4,214,608 | 4,233,554 | -18,946 |
| materials | 8 | 3,763,855 | 3,756,120 | +7,735 | 3,766,200 | 3,761,530 | +4,670 |
| phases | 1 | 4,345,193 | 4,419,412 | -74,219 | 4,380,950 | 4,598,617 | -217,667 |
| phases | 2 | 4,359,901 | 4,429,921 | -70,020 | 4,390,758 | 4,429,251 | -38,493 |
| phases | 4 | 4,199,350 | 4,202,626 | -3,276 | 4,214,268 | 4,194,040 | +20,228 |
| phases | 8 | 3,746,522 | 3,791,587 | -45,065 | 3,731,575 | 3,722,257 | +9,318 |
| sorted | 1 | 2,053,273 | 2,048,304 | +4,969 | 1,908,833 | 2,118,455 | -209,622 |
| tiny | 1 | 591 | 311 | +280 | 591 | 411 | +180 |
| unique | 1 | 5,952,792 | 5,851,883 | +100,909 | 5,981,265 | 5,964,664 | +16,601 |
| unique | 2 | 5,843,007 | 5,774,167 | +68,840 | 5,799,926 | 5,785,679 | +14,247 |
| unique | 4 | 5,885,105 | 5,842,074 | +43,031 | 5,873,764 | 5,800,928 | +72,836 |
| unique | 8 | 5,891,096 | 5,859,368 | +31,728 | 5,808,682 | 5,826,986 | -18,304 |

On empty frames the clocks added 310 ns in both pairs, 79% of the measured serial median. On one draw the differences were 280 and 180 ns, with first-run synchronization alone at 5,561 ns. At 100k inputs paired differences ranged from −218 to +192 µs. The sign reversed between repeats in several groups. These runs cannot resolve a stable clock cost at that scale.

Ranked first-run exclusive medians in **µs** for one worker. The last columns show measured total median and tails, including setup and dispatch. The remainder includes outer clock costs. On short frames the individual stage values are close to timer resolution, so their order is descriptive only.

| Scene | Largest | Second | Third | Peak B | Total | P95 | P99 |
|---|---|---|---|---:|---:|---:|---:|
| empty | other 0.121 | resolve 0.040 | emit 0.030 | 112 | 0.521 | 0.531 | 0.551 |
| identical | sort 1,078.619 | validate 907.178 | batch 303.328 | 19,325,356 | 4,824.720 | 5,177.831 | 5,512.187 |
| materials | validate 1,825.297 | sort 1,242.767 | batch 715.079 | 19,341,676 | 6,590.205 | 6,982.830 | 7,200.357 |
| phases | validate 1,775.132 | sort 954.797 | batch 700.542 | 19,391,296 | 6,225.904 | 6,306.685 | 6,706.343 |
| sorted | validate 1,023.456 | sort 350.666 | batch 301.905 | 19,325,356 | 4,222.844 | 4,523.537 | 4,578.259 |
| tiny | other 0.182 | emit 0.081 | resolve 0.050 | 552 | 6.452 | 7.945 | 9.478 |
| unique | emit 2,301.478 | validate 959.155 | sort 942.774 | 29,725,252 | 7,875.711 | 8,470.605 | 8,500.771 |

On empty frames emission, allocation and batching tied for third. On tiny frames resolution, allocation and partitioning tied for third. Unique emission leads at every worker count, with validation and ordering trading places behind it. At eight workers identical ordering and validation are close (907 and 891 µs). Validation leads materials and phases at every worker count. First-run one-worker recording / compilation cost per input in ns was 21.46 / 20.53 sorted, 21.09 / 26.95 identical, 20.07 / 59.53 unique, 21.34 / 44.44 materials and 18.61 / 43.45 phases. Each large input occupies 80 B of T1. T2 bytes per emitted draw, batching ratios and peaks match the [M5 representation](baselines.md#draw-choice-and-representation).

### Hardware counters

Host probes targeted the compiler-clock-free binary with `--extended` for the large streams. Both failed before sampling on this host. We left host settings unchanged.

| Metric | Linux perf probe | Outcome |
|---|---|---|
| Cache references and misses | `perf stat -e cache-references:u,cache-misses:u` | Unavailable. Access denied with `perf_event_paranoid=4` |
| DRAM read and write bandwidth | `perf stat -M umc_mem_read_bandwidth,umc_mem_write_bandwidth` | Unavailable. No UMC event source in sysfs, and perf could not resolve `umc_cas_cmd.wr`. No resctrl monitoring groups were exposed |

Occupied bytes and encoded transfers cannot establish cache misses or DRAM traffic. A process-wide perf run would include oracle and setup work. Keep any such results separate from the timed serial interval.

### GPU controls for 6G

NVIDIA GeForce RTX 5080, driver 620.73.04, SDL Vulkan, 800 × 600. The [offscreen runner](../../benchmarks/vrx/gpu/vrx_gpu_controls.c) uses the demo shaders, a hidden window, SDL GPU debug mode off, one clear/store pass, three fenced slots and the existing [Vulkan timestamp layer](../../benchmarks/support/gpu/vrx_gpu_time.c). No cycling or execution path changed. The [2,424 samples](../data/vrx-6a/gpu/samples.csv.gz) cover two independent runs with 101 optimized measurements per scene. Each group first verifies a reference and an optimized frame, then warms all three slots. The final measured submission also gets a readback after timing. The [checker](../../benchmarks/tools/vrx_gpu_samples.py) pairs every render command buffer by frame number and checks device, counts, sizes and complete groups. Readback commands have no render pass and are excluded.

The draw controls render a 64 × 64 triangle grid with identical uploads. The unique scene uses separate geometry slices. The batched scene reuses a single slice and the four-phase scene distributes shared geometry by sequence modulo four. All 4,096 centers must be covered and all 480,000 pixels must match the scene’s reference. The bulk controls fill one storage slice, with a matching no-copy clear using the same 64 MiB staging and storage budgets per slot. The [small-write patterns](baselines.md#destination-patterns) use the M5 sizes and strides. Downloads check every useful byte and initialized tail against the expected values, including both interleaved destinations. CPU replay separately checks untouched gaps.

Times in **µs**. GPU top-to-bottom command-buffer timestamps include copies, rendering and device scheduling. CPU time spans begin through submit including slot waits, validation and replay. The intervals can overlap. The [per-run summary](../data/vrx-6a/gpu/percentiles.csv) includes compilation, CPU and GPU tails and occupied bytes. [6G.1](scaling.md#scaling-results) separates submission and waits. [6G.2](staging.md#isolated-upload-scaling) measures isolated copy throughput.

| Scene | Draws | Copies | Transfer B | CPU median 1 | GPU median 1 | GPU P95 1 | GPU P99 1 | GPU median 2 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| unique | 4,096 | 3 | 598,016 | 827.619 | 104.768 | 120.448 | 121.344 | 104.832 |
| batched | 1 | 3 | 598,016 | 200.295 | 36.032 | 52.736 | 54.752 | 35.808 |
| phases | 4 | 3 | 598,016 | 216.285 | 36.320 | 54.368 | 54.976 | 36.288 |
| uploads | 0 | 1 | 65,536 | 75.873 | 5.344 | 5.376 | 5.376 | 5.344 |
| fragmented | 0 | 8,192 | 65,536 | 7,478.207 | 7,470.016 | 7,506.016 | 7,524.288 | 7,467.744 |
| interleaved | 0 | 8,192 | 65,536 | 6,635.991 | 6,613.824 | 6,884.896 | 6,976.128 | 6,607.200 |
| no_copy | 0 | 0 | 0 | 14.417 | 1.440 | 1.504 | 1.568 | 1.440 |
| 1MiB | 0 | 1 | 1,048,576 | 57.477 | 42.240 | 42.848 | 43.904 | 42.208 |
| 4MiB | 0 | 1 | 4,194,304 | 188.683 | 151.072 | 152.896 | 154.560 | 152.448 |
| 16MiB | 0 | 1 | 16,777,216 | 709.888 | 589.536 | 596.992 | 603.744 | 591.136 |
| 32MiB | 0 | 1 | 33,554,432 | 1,590.006 | 1,115.616 | 1,289.152 | 1,313.248 | 1,173.408 |
| 64MiB | 0 | 1 | 67,108,864 | 3,020.544 | 2,044.800 | 2,405.952 | 2,468.416 | 2,105.760 |

The 8,192-copy cases took 6.61–7.47 ms at the median versus 5.34 µs for one contiguous copy. Preserve the controls for [6B](../../TODO-DONE.md#6b-upload-allocation-and-fragmentation) and 6G. The normal [twelve-frame swapchain series](../data/vrx-6a/demo.csv) separately measured 8,512 ns GPU and 14.61 ms CPU including waits, versus 9,088 ns / 15.00 ms in M5 and 10,048 ns / 15.19 ms in M1. Those small samples include startup and presentation pacing. The new offscreen cases have no historical GPU counterparts.
