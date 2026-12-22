# Integrated regression evaluation

Use the [historical runner](../../benchmarks/README.md#historical-experiments) at `ff6a675` for the experiment commands below.

[Benchmark index](../benchmarks.md) · [Retained runs](../data/vrx-6g6/)

## Method and reproduction

2026-12-17, base `b0d384c` with these test changes. Linux x86-64, Ryzen 7 7800X3D, eight cores and 16 threads, GeForce RTX 5080 on NVIDIA 620.73.04, SDL 3.5.0 Vulkan. Desktop active, normal scheduling and clocks. GCC 15.3, GNU C11, `-O2 -Wall -Wextra -Werror -pthread`, [Bake and layer settings](scaling.md#reproducing-the-draw-measurements). No production policy changes. Run serially from the repository root with fresh output paths.

```sh
d=$(mktemp -d)
for s in gpu-scaling gpu-staging gpu-replay controls efficiency gpu-controls; do
    bash benchmarks/run.sh --$s "$d/$s"
done
bash benchmarks/run.sh --ordering > "$d/ordering.csv"
bash benchmarks/run.sh > "$d/base.csv"
for s in scheduling gpu-memory gpu-scheduling; do
    VRX_INTEGRATED=1 bash benchmarks/run.sh --$s "$d/$s"
done
bash benchmarks/tools/vrx_unique.sh "$d/unique"
bash benchmarks/run.sh --ordering > "$d/order2.csv"
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json bash benchmarks/run.sh --gpu-staging "$d/amd"
bake rebuild -r
bash benchmarks/run.sh --gpu > "$d/demo.out"
bash benchmarks/tools/vrx_unique.sh "$d/caller" --standard
VRX_REPLAY_AUDIT=1 bash benchmarks/run.sh --gpu-replay "$d/audit"
VRX_INTEGRATED=1 bash benchmarks/run.sh --gpu-policies "$d/policies"
python3 -B benchmarks/tools/vrx_ordering.py docs/vrx-6d/matrix-{after,repeat-after}.csv.gz "$d"/{ordering,order2}.csv > "$d/matrix.csv"
python3 -B benchmarks/tools/vrx_regression.py "$d"
```

Each suite directory contains the observations and its percentile table. Retain the runs separately. Unless specified, timing groups have 101 post-warm-up observations with nearest ranks 51, 96 and 100. A single stall can move P99. The [comparison script](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/tools/vrx_regression.py) requires equal group dimensions, counts and footprints before subtracting archived values from current values. Delta columns use the original units. Percentage changes in the discussion use the archived value as denominator. Cross-date changes include driver state, code layout and background load.

## Scaling

[Samples](../data/vrx-6g6/gpu-scaling/samples.csv.gz) · [Stage distributions](../data/vrx-6g6/gpu-scaling/percentiles.csv) · [All 80 differences](../data/vrx-6g6/scaling-delta.csv) · [6G.1 controls](scaling.md#scaling-results)

All five scenes at 1k, 10k, 50k and 100k passed image and native checks twice per mode. Draws, instances, materials, samplers, copies, bytes, command sizes and peak matched throughout. CPU spans preparation through submission including slot reuse. Latency waits for completion. Continuous FPS uses completed intervals after warm-up. Across matched rows, median relative changes for CPU median/P95/P99 were +6.0/+7.0/+7.4%. Median serialized latency rose 5.5% and completed FPS fell 5.7% across their respective 40 pairs. CPU P99 changes ranged from −73 to +283%.

| 100k inputs | Serialized median ms, old → new | Completed FPS, old → new | New submit median µs |
|---|---|---|---|
| Identical | 3.89/3.87 → 4.34/4.31 | 279/276 → 258/260 | 3.2/3.0 |
| Unique | 25.40/25.22 → 25.66/25.43 | 43.0/43.1 → 42.4/42.8 | 11.4/9.6 |
| Materials | 4.12/4.16 → 4.61/4.59 | 260/258 → 243/243 | 3.1/3.1 |
| Mixed | 8.25/8.24 → 8.70/8.69 | 129/128 → 126/126 | 4.8/4.8 |
| Phases | 4.06/4.05 → 4.52/4.55 | 262/260 → 248/246 | 3.2/3.2 |

Identical continuous preparation rose from 1.23/1.24 to 1.47/1.48 ms while compile fell from 0.67 to 0.66 ms. Unique preparation rose from 0.98/1.03 to 1.25/1.29 ms while compile fell from 3.20/3.18 to 3.07/3.06 ms. The grid fill implementation changed since 6G.1. Isolate matrix generation and mapped writes on matched builds before attributing the slowdown. Unique replay still dominated at 14.92/14.83 ms against 14.80/14.81.

## Staging

[RTX observations and summaries](../data/vrx-6g6/gpu-staging/) · [6G.2 differences](../data/vrx-6g6/rtx-delta.csv.gz) · [Original planner differences](../data/vrx-6g6/control-delta.csv.gz) · [Timing boundaries and gap checks](staging.md#planning-the-sealed-suffix)

All 420 RTX groups matched both controls on work and memory. For 100k unique full uploads the three copies still moved 14.6 MB. Continuous planning median/P95/P99 in µs fell from 141.60/148.81/176.59 and 142.11/150.08/151.79 to 0.29/0.66/1.19 and 0.21/0.26/0.30. Compile ms moved from 3.19/3.28/3.37 and 3.19/3.27/3.30 to 3.08/3.48/3.84 and 3.06/3.11/3.14. Keep the sealed span for planning. Compile tails varied and throughput barely moved (42.84/44.04 → 42.79/43.59 FPS). GPU copy medians were 429/387 → 364/369 µs.

[Radeon measurements](../data/vrx-6g6/amd/) and [differences](../data/vrx-6g6/amd-delta.csv.gz) used Mesa 26.2.4 RADV Raphael/Mendocino on the integrated GPU. Both devices passed reference readbacks, including sparse gaps, and all 420 Radeon groups matched archived work. For 8 MiB fragmented into 128 runs, packing cut copies from 128 to two. Serialized medians fell from 617/619 to 592/597 µs on RTX and 794/764 to 613/602 µs on Radeon. Continuous GB/s on RTX **fell** from 19.09/19.46 to 16.38/16.47 while Radeon **rose** from 13.70/13.79 to 16.10/15.69. Even this one point across the three sizes and five fragmentation levels rules out a general count-only rule. Keep repacking experimental.

## CPU and replay

[Standard comparisons](../data/vrx-6g6/standard.csv) · [Current CPU samples](../data/vrx-6g6/controls/) · [GPU controls](../data/vrx-6g6/gpu-controls/) · [Original boundaries](baselines.md#milestone-5-comparison)

The short standard series uses five trials for the large cases. Single-worker optimized 100k CPU medians in ms for identical/unique were 3.24/7.35 in M1, 4.34/7.61 in M5 and 2.09/4.18 here. M1 excluded frame begin and timed sorting separately from compilation. It replicated 8 MB across three copies (24 MB transferred), with fewer checks and smaller command and workspace footprints. M5 and current each copied 8 MB once with the same 19.33/29.73 MB peaks and 192/6,800,124 T2 bytes. M5 → current record ms were 1.80/1.74 → 1.37/1.29 and compile 2.54/5.86 → 0.72/2.88. These are historical totals. Only match the same scene, worker count, mode and input. M1 lacks separate recording clocks.

The [12-frame demo](../data/vrx-6g6/demo.csv) passed reference readback. Against [M5](../data/vrx-milestone-5-gpu.csv), both issued two draws and transferred 148 bytes. Median compile rose from 2.80 to 3.73 µs, CPU including presentation changed from 15.00 to 14.02 ms and GPU from 9.09 to 8.93 µs. This short display-paced sample cannot establish tails or sustained throughput.

The [ordering checker](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/tools/vrx_ordering.py) matched draws, T2 and peak for all 25 cases against both 6D after runs. All 5,050 current trials passed replay. Across cases, median relative compile changes for median/P95/P99 were −15.6/−17.7/−18.2% and −16.9/−17.8/−17.3%. Every matched rank improved. See the [100 paired rows](../data/vrx-6g6/matrix.csv) and [first](../data/vrx-6g6/ordering.csv.gz) and [second](../data/vrx-6g6/order2.csv.gz) raw series.

[Fixed probes](../data/vrx-6g6/efficiency/) · [6C](../data/vrx-6c/after-probes/percentiles.csv) · [6D](../data/vrx-6d/after-probes/percentiles.csv) · [6E](../data/vrx-6e/after-probes/percentiles.csv)

Serial sequential validation ns/input for shared geometry was 3.36/3.37 → 3.38/3.40 → 3.54/3.48 → 3.43/3.40. The small increase over 6C remains. The second repeat matches 6D, and neither reaches 6E. Unique was 7.29/7.55 → 7.36/7.58 → 7.48/7.73 → 7.49/7.47. The traversal probe isolates the serial walk. Worker counts apply to recording. Encoder cost divides the longest worker interval by 100k inputs. Dispatch covers the full synchronized call. The final column includes frame begin through compile on the separate persistent unique workload, first clocks-off run.

| Workers | Encoder ns/input 6C | Encoder now | Dispatch ms now | Unique total median/P95/P99 ms |
|---|---|---|---|---|
| 1 | 13.90/13.47 | 12.33/12.18 | 1.242/1.227 | 4.42/4.70/4.75 |
| 2 | 7.61/7.60 | 6.79/6.36 | 0.692/0.645 | 3.79/3.92/3.99 |
| 4 | 3.79/3.83 | 3.84/3.82 | 0.394/0.392 | 3.28/3.47/3.56 |
| 8 | 2.26/2.26 | 2.15/2.27 | 0.230/0.240 | 3.21/3.49/3.67 |

### Single-worker unique regression

The [pre-6G.3A control](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/tools/vrx_unique.sh) uses revision `09abae0`. Both versions used the same compiler options. [Persistent observations](../data/vrx-6g6/unique/) matched on work and footprints. Times in ms, median/P95/P99, 101 samples after one warm-up.

| Execution order | Record | Compile | Total |
|---|---|---|---|
| Control | 1.343/1.394/1.668 | 2.794/2.887/3.069 | 4.147/4.243/4.762 |
| Current | 1.643/1.765/1.832 | 2.856/3.052/3.189 | 4.526/4.711/4.813 |
| Current | 1.624/1.731/1.755 | 2.936/3.167/3.278 | 4.576/4.788/4.895 |
| Control | 1.358/1.692/1.710 | 2.784/3.023/3.129 | 4.155/4.678/4.794 |

The persistent worker increase repeated in both positions, concentrated in recording. The [standard calling-thread repeats](../data/vrx-6g6/caller/) instead gave control → current CPU 4.17 → 4.13 and 4.24 → 4.15 ms, record 1.40 → 1.37 and 1.37 → 1.37 ms, compile 2.77 → 2.76 and 2.87 → 2.78 ms. These are components of the five-trial median CPU frame. The original calling-thread increase did not repeat. The encoder source is unchanged between revisions. Pool layout and dispatch instrumentation changed. Separate placement, code layout and pool effects before assigning cause.

### Direct replay

[Native binding audit](../data/vrx-6g6/audit/bindings.csv) · [Ordinary and profiled replay](../data/vrx-6g6/gpu-replay/) · [6G.3A](replay.md#replay-regression-checks)

The ordinary 100k continuous pairs passed image, native draw/instance and command checks. Replay ns/draw, median/P95/P99, excludes backend validation and submission. First run ascends sizes with VRX first, second descends with SDL first.

| Work | VRX first run | SDL first run | VRX second run | SDL second run |
|---|---|---|---|---|
| Geometry | 154.7/160.0/162.6 | 142.1/146.6/147.8 | 149.6/152.4/157.0 | 140.3/145.8/147.6 |
| Pipeline | 571.3/586.4/606.2 | 543.8/558.3/563.7 | 575.4/580.7/583.3 | 546.7/552.7/555.7 |

The earlier geometry rise (149.7 → 160.2 VRX and 137.6 → 148.1 SDL) reversed. Ordinary full unique also stayed close at 149.9/149.0. Direct SDL led both pipeline orders here. The archived opposite ranking in the second run prevents a general guarantee.

## Compiler contention

[Raw trials and simulation windows](../data/vrx-6g6/scheduling/) · [All stage percentiles](../data/vrx-6g6/scheduling/percentiles.csv) · [6G.3B reference](contention.md#dispatch-latency-and-imbalance)

At 16,384 random packets over four phases, each four-worker pool rotated inline, automatic and forced strategies for 501 trials each. Busy runs used independent eight-thread Flecs. Values below are wall µs median/P95/P99. Process CPU excludes Flecs. Dispatch spans launches to first worker, summed over calls.

| Order | Inline | Automatic | Auto process CPU | Auto dispatch |
|---|---|---|---|---|
| Fast first | 217/357/379 | 177/214/249 | 369/451/474 | 11/14/15 |
| Delayed second | 211/341/364 | 236/275/292 | 431/509/526 | 72/75/76 |
| Delayed first | 210/346/366 | 234/276/311 | 419/502/543 | 72/75/77 |
| Fast second | 240/331/355 | 176/206/222 | 369/425/467 | 11/14/15 |

Fast automatic won both medians at increased CPU cost. Adding 20 µs to each of three launches lost both medians while still reducing P99 relative to that pool's own inline trials. Inline medians were slower alongside the fast pool in both positions, particularly the second time when median validation rose to 74 µs against 59 alongside delayed. Inline never dispatches, so the association does not establish a direct delay cost. Keep the inline option.

## Frames with competing simulation

[Frame and tick samples](../data/vrx-6g6/gpu-scheduling/) · [All frame and tick percentiles and rates by window](../data/vrx-6g6/gpu-scheduling/percentiles.csv) · [Standalone brackets](../data/vrx-6g6/gpu-scheduling/simulation.csv)

4,848 continuous frames passed image and native checks. Each policy rendered phases, mixed and unique at 100k. Busy order was inline through eight workers then reversed. Idle runs surrounded the simulation series. The first standalone window used idle duration and the second used busy duration. Standalone 16.85/18.43 s versus busy 18.66/18.43 s includes process startup in renderer windows. Only complete ticks between warm-up and final submission count in each frame group. Tick times bracket Flecs progress. Rates include gaps.

| Workers | Phases FPS | Mixed FPS | Unique FPS | Simulation P99 µs, phases / mixed / unique by run |
|---|---|---|---|---|
| Inline | 228.6/216.3 | 123.0/119.3 | 39.2/38.8 | 277/239/104 and 227/220/105 |
| 2 | 229.3/231.6 | 118.3/117.9 | 38.5/39.9 | 270/225/106 and 273/208/108 |
| 4 | 237.1/234.6 | 118.1/118.0 | 39.7/41.1 | 291/237/107 and 284/227/105 |
| 8 | 229.4/230.2 | 114.3/120.4 | 39.9/40.5 | 277/185/130 and 268/217/127 |

The earlier two-worker mixed lead disappeared. Inline led once and eight workers once. Four led phases twice. Standalone ticks/s varied from 12,431 to 14,547 against 11,553/11,539 busy. This variation exceeded the difference between average busy and the slower standalone rate. P99 alone was 109/93 µs against 151/150 busy. Every phases and mixed window exceeded both standalone tails, even inline. Unique was near standalone except with eight workers. No single pool size optimizes both rates and tails.

## Memory at repeated peaks

[Snapshots, churn and teardown](../data/vrx-6g6/gpu-memory/) · [6G.5 boundaries](memory.md#command-buffers-and-process-memory)

Separate from timing, each process repeated eight identical blocks of 100k draws, four state patterns × two paths × 16 frames including checks and warm-up. The ascending and descending labels now distinguish VRX-first and SDL-first. After idle at each block end, RSS in MiB was 1374.24, 1397.50, 1374.25, 1374.26, 1374.26, 1374.26, 1374.27, 1374.27 and 1376.14, 1399.40, 1376.15, 1376.16, 1376.16, 1376.16, 1376.17, 1376.17. Both returned from the second-block excursion to a stable range. Each endpoint had 16 MiB T2 capacity, two render command handles, 258 allocated handles and 100.19/118.33 MiB local/other tracked memory. RSS includes allocator and driver storage. Neither the transient nor the retained plateau can be assigned to command storage from these counters.

## Local compatibility and bindings

[11,312 measured frames](../data/vrx-6g6/policies/samples.csv.gz) · [Median/P95/P99 by order](../data/vrx-6g6/policies/percentiles.csv) · [64 native audits](../data/vrx-6g6/policies/bindings.csv) · [Scene definitions](policies.md#shared-geometry-in-mixed-frames)

Local, full scan and frame-only ran forward then backward. Full clears eligibility after ordering. Frame-only retains the global proof and disables both local scans during ordering. All three still batch and passed expanded order, reference images and native work checks. Differences below are local minus frame-only, forward/reverse, µs for median stages and CPU through submission. Scan saved is full minus local batch time. Stage medians need not sum.

| Scene | Order | Batch | Compile | CPU | FPS change | Scan saved |
|---|---|---|---|---|---|---|
| Shared | 0/2 | 0/0 | −1/9 | 3/27 | +1.1/+0.2 | 632/629 |
| Same 1 | 259/257 | −477/−476 | −218/−220 | −222/−201 | +11.7/+10.6 | 481/478 |
| Cut 1 | 265/260 | −632/−630 | −362/−372 | −303/−359 | +16.0/+18.9 | 639/635 |
| Phase 1 | 261/260 | −632/−628 | −370/−367 | −341/−340 | +18.6/+18.9 | 633/631 |
| Same 8 | 259/257 | −476/−476 | −222/−224 | −202/−254 | +10.5/+13.8 | 481/479 |
| Cut 8 | 259/262 | −632/−630 | −372/−377 | −373/−337 | +18.4/+18.0 | 637/636 |
| Phase 8 | 261/262 | −630/−630 | −364/−368 | −343/−468 | +19.2/+24.7 | 638/634 |
| World | 142/142 | −572/−572 | −429/−430 | −451/−412 | +13.6/+12.6 | 575/572 |

Keep local proofs. All seven mixed scenes recovered their ordering cost in both directions. Shared already had frame-wide eligibility and provides a null comparison.

For direct SDL, forward starts at 1k and reverse at 100k. The suffix 0–3 rotates the starting position in both, vertex, index, neither order. Names indicate **rebound** buffers. The audit checked effective addresses, bind counts and equal images separately from timing. Each replay median below is ns/draw at 100k. The linked table includes both sizes, tails, GPU timestamps and full CPU timing.

| Size order | Rotation | Both | Vertex | Index | Neither |
|---|---|---|---|---|---|
| Forward | 0 | 129.3 | 105.6 | 101.6 | 67.6 |
| Forward | 1 | 139.3 | 94.7 | 101.5 | 66.9 |
| Forward | 2 | 173.9 | 145.5 | 102.4 | 88.4 |
| Forward | 3 | 139.1 | 104.8 | 101.7 | 54.7 |
| Reverse | 0 | 129.6 | 108.0 | 102.6 | 67.7 |
| Reverse | 1 | 152.1 | 93.9 | 101.1 | 66.8 |
| Reverse | 2 | 139.0 | 104.9 | 90.4 | 66.8 |
| Reverse | 3 | 138.4 | 105.1 | 100.8 | 54.5 |

Vertex-only led index-only only when vertex ran first at 100k. Index-only GPU medians remained lower (1.61–1.64 vs 2.03–2.07 ms). At 1k index-only led seven of eight replay comparisons. Neither always won replay, saving 23–34 ns/draw at 1k and 62–86 at 100k against both. Position affects magnitude. Retain the slow forward rotation 2 and avoid treating the direct packed offsets as general VRX semantics.
