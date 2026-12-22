# Scheduling under simulation load

[Benchmark index and measurement boundaries](../benchmarks.md)

## Milestone 6G.3B parallel scheduling and Flecs contention

**Keep automatic dispatch available alongside inline compilation.** With a fast pool, four workers still paid off at 16,384 random packets under load. An extra 20 µs per dispatch usually reversed the median result there. Neither sampler complexity nor estimated bytes consistently justified earlier emission. In the mixed GPU scene, limiting compilation to two workers improved concurrent throughput despite slower compilation.

### Reproducing the contention measurements

2026-12-16 on `0ff34fc` plus test changes. Ryzen 7 7800X3D, eight cores and 16 hardware threads, Linux, GCC 15.3, SDL 3.5.0, Vulkan, RTX 5080 driver 620.73.04. GNU C11, `-O2`, pthreads, warnings as errors for the harness. No thread pinning. Flecs 4.2.0 distribution at `fa6554710d0ddf8b87282aadcad574202493f580`, compiled with `FLECS_NDEBUG`. Use fresh directories from the repository root.

```sh
out=$(mktemp -d)
export FLECS_DIR=$(realpath ../flecs)
git worktree add --detach "$out/before" 0ff34fcd4c40a6d0839c524c9f64060746099075
git worktree add --detach "$out/after" 90840fa9c5d6d354546de616400de1b00d631a8b
(
    cd "$out/before"
    bash tests/vrx_baseline.sh > "$out/unchanged.csv"
    bash tests/vrx_baseline.sh --emission "$out/control"
)
(
    cd "$out/after"
    bash tests/vrx_baseline.sh --scheduling "$out/cpu"
    bash tests/vrx_baseline.sh --gpu-scheduling "$out/gpu"
    bash tests/vrx_baseline.sh > "$out/standard.csv"
)
git worktree remove "$out/before"
git worktree remove "$out/after"
```

The [runner](https://github.com/KenthJohan/gxplan2/blob/90840fa9c5d6d354546de616400de1b00d631a8b/tests/vrx_schedule_runs.py) brackets each series with two seconds of simulation alone. Rendering order is idle, busy, busy, idle. Busy means a separate [Flecs process](https://github.com/KenthJohan/gxplan2/blob/90840fa9c5d6d354546de616400de1b00d631a8b/tests/vrx_simulation.c) running without pacing on eight threads. After 100 warm-up ticks it signals readiness. One multithreaded system accelerates 100k entities toward the origin, integrates positions and writes 4×4 matrices each tick. On shutdown it checks all velocities, positions and matrices against scalar integer trajectories for 64 starting speeds. No ECS data enters VRX. This tests CPU competition across pools. It excludes shared task queues, scheduling dependencies and extraction.

[Restored CPU and GPU samples](#archived-sweeps) include `ticks-{alone,busy}-{1,2}.csv.gz`. The original checker uses nearest ranks. Tick duration brackets only `ecs_progress`. Rates include logging, polling and scheduling gaps. Whole-process busy rates include renderer setup and untimed checks. GPU group rates count only ticks fully inside the monotonic interval from the last warm-up submission to the last measured submission. CPU trials interleave policies, so the [CPU simulation totals](../data/vrx-6g3b/cpu/simulation.csv) cover the entire sweep.

### Dispatch latency and imbalance

The [sealed fixture](https://github.com/KenthJohan/gxplan2/blob/90840fa9c5d6d354546de616400de1b00d631a8b/tests/vrx_parallel.c) retains [6E timing and replay checks](parallelism.md#parallel-measurement-method). Each [idle and busy sweep](#archived-sweeps) contains 39,116 observations in 316 groups. Rotate strategies and lane assignments after reference and optimized checks and one warm-up per strategy. Compare poisoned and rewritten T2 and staging bytes after every compile. Test 2, 4 and 8 persistent workers and an additional four-worker pool with 20 µs of coordinator spinning before each launch. This synthetic cost consumes CPU. A blocked queue may behave differently.

[Full percentiles](../data/vrx-6g3b/cpu/percentiles.csv.gz) include outer wall (`cpu_ns`), process CPU, summed pool thread CPU via `pthread_getcpuclockid`, each stage, launch to first worker, last worker to return and summed longest minus shortest job per dispatch. Worker clocks bracket process clocks outside wall time and can include barrier activity. Never add nested intervals or independent percentiles. Host scheduling and adjacent strategies affect tails.

Four balanced random phases and four workers. Values in µs are automatic median / P95 / P99, first runs. [6E repeat](../data/vrx-6e/repeat/percentiles.csv.gz) used 101 trials throughout, before 6F and 6G.2. Compare inside a row against its own inline control for policy effects.

| Packets | Trials per group | Calls | 6E | Idle | Concurrent | Concurrent inline |
|---:|---:|---:|---:|---:|---:|---:|
| 8,192 | 101 | 0 | 140 / 168 / 175 | 104 / 125 / 146 | 106 / 169 / 174 | 106 / 162 / 176 |
| 10,922 | 101 | 0 | — | 136 / 148 / 159 | 197 / 226 / 233 | 196 / 226 / 236 |
| 10,923 | 101 | 1 | — | 129 / 152 / 193 | 143 / 210 / 219 | 145 / 236 / 244 |
| 16,383 | 501 | 1 | — | 184 / 210 / 242 | 195 / 279 / 299 | 206 / 325 / 344 |
| 16,384 | 501 | 3 | 175 / 206 / 234 | 145 / 176 / 185 | 175 / 209 / 261 | 209 / 335 / 358 |
| 65,535 | 101 | 3 | — | 462 / 588 / 600 | 555 / 624 / 655 | 801 / 1,257 / 1,339 |
| 65,536 | 101 | 4 | 535 / 719 / 725 | 463 / 606 / 668 | 489 / 604 / 631 | 784 / 1,172 / 1,273 |
| 100,000 | 101 | 4 | 750 / 985 / 1,057 | 647 / 768 / 788 | 752 / 897 / 905 | 1,255 / 1,780 / 1,974 |

Ordering starts at 8,192 packets off the largest stripe, validation and instance generation at 16,384 total, batching at 49,152 off-stripe. The inline jump at 10,922 illustrates why adjacent sizes alone cannot establish a crossover. At 16,384 the repeat idle and busy automatic results were 150 / 184 / 226 and 174 / 219 / 283. First busy launch and join totaled about 24 µs across three calls. Worker CPU was 254 µs and process CPU rose from inline 210 to 362 µs. Two and eight workers took 218 and 187 µs wall, consuming 200 and 366 µs of worker CPU.

With the slower executor, busy automatic took 238 / 277 / 351 µs and repeated at 236 / 277 / 343 versus inline medians 216 and 207. Launch alone rose to 72 µs. Even idle, delayed automatic lost 209 vs 201 and 220 vs 203. At 100k the same delayed pool still won under contention at 831 and 826 vs 1,182 and 1,165 µs. A [second sweep summary](../data/vrx-6g3b/repeat/percentiles.csv.gz) after simplifying the untimed record check verified another 156,464 compilations. Busy medians at 16,384 were 177 and 175 vs inline 209 and 211. The delayed case won once, 239 vs 275, and lost once, 235 vs 208. The higher inline median did not persist. Prefer inline for marginal work if the executor is expensive, then measure both on the actual pool.

- **Skew.** With 92,500 of 100k packets in one phase, four-worker automatic dispatched validation and gathering only. First busy median / P95 / P99 was 1,375 / 1,787 / 1,835 µs. Forcing all stages including both emission walks took 1,456 / 1,706 / 1,798. Imbalance grew from 69 to 899 µs, repeating at 65 vs 975. The forced median lost despite somewhat better tails.
- **Indivisible draw.** One packet owns 83,617 instances and the other 16,383 own one each. All forbid splitting. With four workers the first job owns 87,712 records and each other job owns 4,096. Automatic took 289 / 368 / 390 µs idle and 355 / 454 / 495 busy versus busy inline 396 / 615 / 648. Busy imbalance reached 91 µs and process CPU rose from 397 to 749 µs. Peak was 10,877,812 B with 327,852 B T2. [Planning tests](../../vendor/vrx/tests/planning.c) also lower the limit by one and require joined rejection with the producer log intact in both modes.

### Emission policy under load

The [unchanged timed](../data/vrx-6g3b/control/emission-on.csv.gz) and [clock-free](../data/vrx-6g3b/control/emission-off.csv.gz) controls repeat [6F](emission.md#parallel-emission). Eight-worker 100k distinct / fragmented automatic medians were 1,392 / 1,886 µs timed, 1,376 / 1,860 clock-free and 1,350 / 1,829 in the first idle scheduling run. See [control percentiles](../data/vrx-6g3b/control/percentiles.csv). Occupied peaks remained 29,725,252 / 28,927,916 B at 68.00 / 60.02 B T2 per draw.

Serial runs everything inline. Front uses automatic preparation and inline emission. Automatic enables parallel emission from four workers and 16,384 planned draws. Forced enables it regardless of worker budget in the stream sweep. The [test-only emission probe](https://github.com/KenthJohan/gxplan2/blob/90840fa9c5d6d354546de616400de1b00d631a8b/tests/vrx_estimate.h) samples 32 evenly spaced adjacent pairs from the planned batches, inside emission time. Both candidates require four workers. Complexity weights each draw by one plus half the incoming sampler count on material change and compares the extrapolation to 16,384. Bytes estimates indexed draw, offset, changed geometry, material and changed sampler runs using private command sizes, with a 512 KiB cutoff. It excludes pass edges, initial binds and copies. These are exploratory thresholds on homogeneous binding patterns. Sampling can miss irregular changes.

101 trials per group. Complete compile medians in µs. Pairs separate runs. CPU is first busy process CPU. Estimates include their own clocks and sample reads.

| Work and workers | Candidate | Idle auto → candidate | Busy auto → candidate | Busy CPU auto → candidate | First busy estimate cost |
|---|---|---:|---:|---:|---:|
| Distinct 8,192 × 4 | Bytes | 230 / 226 → 211 / 192 | 309 / 225 → 303 / 197 | 309 → 457 | 0.4 |
| Same with 20 µs extra | Bytes | 228 / 226 → 235 / 233 | 231 / 303 → 241 / 302 | 232 → 428 | 0.3 |
| Fragmented 8,192 × 8 | Complexity | 298 / 295 → 243 / 237 | 297 / 341 → 306 / 303 | 299 → 857 | 0.3 |
| Fragmented 12,288 × 8 | Complexity | 447 / 452 → 357 / 361 | 601 / 462 → 431 / 415 | 633 → 1,301 | 0.4 |
| Fragmented 12,288 × 8 | Bytes | 447 / 452 → 354 / 355 | 601 / 462 → 431 / 420 | 633 → 1,280 | 1.1 |

At 8,192 fragmented draws, complexity raised first busy P99 from 574 to 992 µs and reduced it from 564 to 482 on repeat. Earlier dispatch at 12,288 paid on eight workers but more than doubled CPU in the first busy group. The delayed four-worker case regressed from 460 to 497 µs with complexity. Keep both candidates experimental. At 100k fragmented draws with eight workers, automatic improved first busy front 3,212 / 4,614 / 4,790 to 2,106 / 2,642 / 2,903 µs while process CPU rose from 4,638 to 9,424 µs. With two workers forced emission took 4,760 and 4,669 µs vs front 3,295 and 3,406. Preserve the worker floor.

### Real frames with competing simulation

[4,848 measured frames](../data/vrx-6g3b/gpu/frames.csv.gz), [percentiles and overlapping ticks](../data/vrx-6g3b/gpu/percentiles.csv), [simulation totals](../data/vrx-6g3b/gpu/simulation.csv). Use [6G.1 continuous boundaries](scaling.md#reproducing-the-draw-measurements) and its single recording thread, dynamic uploads, offscreen target and independent Vulkan counters. Run 2 reverses policy order. Each group checks a serial reference and optimized image, warms three slots and measures 101 frames. Recheck the last image after timing. All 144 readbacks passed, including expected centers and byte equality against each group's reference. The checker pairs all 5,088 render submissions with native counts. No presentation or serialized latency measurement.

100k inputs, 8 MB T1 and 14.6 MB useful and transferred in three copies. Phases / mixed / unique emitted 4 / 20,204 / 100,000 draws and 332 / 1,370,452 / 6,800,204 B T2. Occupied peaks were 25.93 / 28.03 / 36.33 MB excluding pool stacks, driver and simulation. Front and auto use eight workers. Restricted uses the public policy with two workers. CPU covers begin through submission, including slot wait. FPS uses consecutive GPU completion timestamps including idle gaps. Times in ms, first run except the paired rates.

| Scene | Policy | Idle CPU | Busy compile | Busy CPU median / P95 / P99 | Busy GPU | Busy completed FPS, both orders |
|---|---|---:|---:|---:|---:|---:|
| Phases | Serial | 3.87 | .92 | 3.93 / 4.22 / 5.24 | .58 | 250.8 / 238.8 |
| Phases | Front | 3.69 | .63 | 4.04 / 4.70 / 4.83 | .58 | 243.7 / 246.8 |
| Phases | Auto | 3.66 | .66 | 3.94 / 4.63 / 4.84 | .57 | 249.8 / 244.6 |
| Phases | Restricted | 3.69 | .85 | 3.91 / 4.82 / 4.96 | .58 | 243.9 / 243.6 |
| Mixed | Serial | 7.53 | 1.94 | 7.53 / 10.98 / 11.40 | .84 | 121.4 / 118.4 |
| Mixed | Front | 7.65 | 1.79 | 8.39 / 10.43 / 10.88 | .87 | 114.7 / 115.5 |
| Mixed | Auto | 7.50 | 1.59 | 8.14 / 10.02 / 10.51 | .86 | 119.3 / 116.9 |
| Mixed | Restricted | 7.57 | 1.87 | 7.71 / 10.31 / 12.42 | .86 | 123.7 / 126.3 |
| Unique | Serial | 23.34 | 3.04 | 23.63 / 31.49 / 33.19 | 2.16 | 39.8 / 38.2 |
| Unique | Front | 22.52 | 2.45 | 24.17 / 31.85 / 33.88 | 2.16 | 39.3 / 38.8 |
| Unique | Auto | 21.78 | 1.56 | 23.39 / 32.23 / 33.46 | 2.17 | 40.9 / 40.3 |
| Unique | Restricted | 22.95 | 2.89 | 23.46 / 31.96 / 33.02 | 2.16 | 40.2 / 40.2 |

In the first busy unique group, serial → automatic recording held at 1.41 ms, validation rose 2.69 → 2.78 and replay 15.22 → 15.69. Automatic submission took 12.6 µs, prior slot wait 3.0 µs. The [6G.3A full unique control](replay.md#geometry-residency-and-queue-waits) had 1.35 ms recording and 14.82 ms replay in its first continuous run. Small changes in replay can absorb compile savings. Mixed replay rose 2.06 → 2.42 ms. Restricted improved mixed throughput in both orders but lost first-run P99 to automatic. Four physical draws never trigger parallel emission, so front and auto there expose run variability.

Alone the simulation took 84.9 / 89.8 / 104.5 µs median / P95 / P99 over 23,249 ticks and 83.6 / 88.9 / 103.3 over 27,498. During automatic rendering, first-run tick distributions in µs were 85.4 / 163.8 / 286.9 for phases (4,175 ticks), 85.3 / 99.1 / 248.7 for mixed (9,324) and 85.1 / 90.3 / 126.8 for unique (28,468). Repeat P99 was 277, 249 and 138 µs. Phase rendering also raised tick P99 to 278 and 282 µs with serial compilation. The shorter frames compete more frequently. The data cannot isolate cache, memory bandwidth, CPU frequency or scheduler effects. Size pools against both jobs' tails and completed frames.

### Scheduling regression checks

The [unchanged](../data/vrx-6g3b/unchanged.csv), [final](../data/vrx-6g3b/standard.csv) and [6G.3A](../data/vrx-6g3a/standard.csv) standard runs agree on counts, traffic, T1, T2 and peak for all 32 rows. All 22 shared [M1](../data/vrx-baseline.csv) rows match on inputs, draws and instances. Optimized single-worker identical / unique CPU in ms was 3.243 / 7.354 in M1, 2.176 / 4.490 in 6G.3A, 2.100 / 4.136 before and 2.153 / 4.201 after. Final unique recording / compilation was 13.81 / 28.18 ns per input. Five trials cannot settle the [6G.6 regression questions](../../TODO-DONE.md#6g6-integrated-regression-evaluation).

Both Bake rebuilds, installed header comparison and consumer compilation, four demo frames, the eight CPU suites, 808 extended trials, 480,000 matching demo pixels and twelve timestamped frames passed. Use the [shared commands](../../vendor/vrx/README.md#tests), `bash benchmarks/run.sh --extended` and `bake run examples/triangle -- --frames 4`. Clang 19 warnings and syntax, clang-format, Bash syntax and strict mypy passed. No production code or execution contract changed.

## Archived sweeps

The local archive `~/Documents/VRX-archives/sweeps-068bca6.tar` has SHA-256
`e535716a14ab1aa50a9b74493300610263db04eedfee51076529418ec5544aa4`. It
contains the original 6G.3B logs, CPU trials and simulation ticks, the
6G.6 scheduling controls and initial 7D and 7E comparisons. The [6G.6
reference](integrated.md), 6G.3B frame table, unchanged controls, summary
tables and final 7D and 7E comparisons remain in the checkout.

To restore on any machine with the full Git history, run these commands
from the repository root. To use the local copy, replace the `git archive`
command with `cp ~/Documents/VRX-archives/sweeps-068bca6.tar "$out/sweeps.tar"`.

```sh
set -eo pipefail
out=$(mktemp -d)
git -c tar.umask=0002 archive --format=tar 068bca63e23a8bdb2be27fd3d7f39fe2241a422c -- \
    docs/vrx-6g3b docs/vrx-6g6/{scheduling,gpu-scheduling} docs/vrx-7{d,e}/initial > "$out/sweeps.tar"
echo "e535716a14ab1aa50a9b74493300610263db04eedfee51076529418ec5544aa4  $out/sweeps.tar" | sha256sum -c -
tar -xf "$out/sweeps.tar" -C "$out"
```

Rebuild summaries on a scratch copy. The 6G.3B checker expects the original
GPU policy order. The later integrated checker changed that order.

```sh
git archive 90840fa9c5d6d354546de616400de1b00d631a8b tests | tar -xf - -C "$out"
cp -R "$out/docs/vrx-6g3b" "$out/check"
for dir in cpu repeat; do
    python3 -B "$out/tests/vrx_scheduling.py" "$out/check/$dir"
    gzip -dc "$out/docs/vrx-6g3b/$dir/percentiles.csv.gz" | cmp - "$out/check/$dir/percentiles.csv"
done
gzip -d "$out/check/gpu/"*.log.gz
python3 -B "$out/tests/vrx_scheduling.py" "$out/check/gpu" --gpu
cmp "$out/docs/vrx-6g3b/gpu/percentiles.csv" "$out/check/gpu/percentiles.csv"
```
