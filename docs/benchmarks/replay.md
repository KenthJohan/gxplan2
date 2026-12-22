# Backend replay and validation

Use the [historical runner](../../benchmarks/README.md#historical-experiments) at `ff6a675` for the experiment commands below.

[Benchmark index and measurement boundaries](../benchmarks.md)

## Milestone 6G.3A backend replay and validation

**Most of the increase with unique geometry also occurs in direct SDL recording.** On the RTX 5080, changing vertex and index offsets raised recording cost with draw count even without a T2 interpreter. Fixed bindings showed little change. Preserve validation and the current replay path. The evidence supports measuring ways to reduce physical binding work before rewriting dispatch.

### Reproducing the replay comparison

2026-12-16 on `4e2589c` plus the test changes, same [RTX host, SDL Vulkan, flags and slot budgets](staging.md#reproducing-the-upload-measurements). Run from the repository root with fresh directories.

```sh
bash benchmarks/run.sh --gpu-replay /tmp/replay
VRX_REPLAY_AUDIT=1 bash benchmarks/run.sh --gpu-replay /tmp/bindings
```

[12,726 measured frames](../data/vrx-6g3a/samples.csv.gz) and [nearest-rank medians, P95 and P99](../data/vrx-6g3a/percentiles.csv) cover 126 groups of 101. The [runner](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/vrx/gpu/vrx_gpu_staging.c) uses two checked frames and three warm-ups before each group. It checks all 480,000 pixels against the first reference in each pair, expected triangle centers, buffer contents and instance records before timing and on the last frame outside its timer. Sparse readback checks payloads, padding and untouched sentinels. The [checker](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/tools/vrx_gpu_replay.py) reconciles every frame including warm-ups with Vulkan copy regions, bytes, draws and instances. The separate [binding audit](../data/vrx-6g3a/bindings.csv) adds Vulkan pipeline, descriptor set, vertex and index counters for one forward sweep, checking five optimized frames per group. Discard its timings.

Ordinary processes run serialized, continuous, continuous, serialized. Run 2 reverses each geometry pair and the continuous sweep reverses both size and recording path order. State order stays fixed. Two additional continuous processes repeat the five staging controls with validation probes. Use [6G.2 timing boundaries](staging.md#reproducing-the-upload-measurements). Cadence applies only to continuous runs and current completion waits only to serialized runs. No presentation or concurrent simulation. CPU clocks and scheduling can vary. The host denied `perf stat -e cache-misses true` with `perf_event_paranoid=4`. These data cannot distinguish cache effects, SDL allocation behavior or driver costs.

### Geometry residency and queue waits

100k inputs, continuous medians in ms except serialized latency. Slashes separate runs. Fill excludes reservation and T1. GPU copy sits inside whole-buffer timestamps. See the [original pairs](staging.md#resident-geometry-and-dynamic-updates) for the identical resource budgets and 6.6 MB resident allocation.

| Geometry | Fill | T1 | Replay | CPU through submit | GPU copy / whole (run 1) | Latency |
|---|---:|---:|---:|---:|---:|---:|
| Identical full | 1.143 / 1.245 | 1.338 / 1.349 | .006 / .007 | 3.544 / 3.641 | .514 / .572 | 3.939 / 3.983 |
| Identical resident | .706 / .789 | 1.360 / 1.367 | .004 / .005 | 3.107 / 3.208 | .283 / .341 | 3.569 / 3.487 |
| Unique full | .904 / .991 | 1.351 / 1.353 | 14.824 / 15.936 | 22.835 / 24.074 | .435 / 2.231 | 25.175 / 25.253 |
| Unique resident | .582 / .690 | 1.373 / 1.382 | 14.874 / 15.376 | 21.926 / 22.748 | .216 / 2.012 | 24.598 / 24.167 |

Residency again reduced fill, copy and total CPU. The earlier roughly 0.3 ms T1 gap shrank to 18–29 µs in continuous runs. Replay differences changed sign. Both unique paths issued 100k draws, 200,002 T2 buffer bindings and one pipeline and sampler selection. Identical used one draw and four buffer bindings. Physical copies fell from three to one.

Shared sparse issued 8,192 uploads for 65,536 transferred bytes. In run 1, continuous replay took 3.312 ms, submission .219 ms and prior slot wait 3.890 ms. GPU copy took 7.588 ms of 7.592 ms whole, close to the 7.597 ms completion interval. Serialized replay took 3.224 ms with a .4 µs slot wait and 7.604 ms current wait. This queue was transfer limited. Unique full spent only 3.4 µs on slot reuse with a 22.838 ms completion interval, leaving the GPU idle between submissions.

### Direct SDL recording

The [direct loop](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/vrx/gpu/vrx_direct_sdl.h) derives three uploads and the storage base from producer ranges, then records the clear, bindings, uniform pushes and indexed draws without traversing T2. Both paths still record T1, compile, validate and submit normally. Compare only the replay interval for recording overhead. Strict ordering and disabled merging preserve one draw per transform. Fixed uses one mesh, material and pipeline. Geometry changes both offsets, material varies one texture among 256, and pipeline alternates two equivalent pipeline objects, forcing all bindings to be reissued. Each case uploads 146 bytes per input and uses the same shaders. At 100k, pipeline changes produced 400k T2 buffer binds but Vulkan recorded one vertex bind and 100k index binds on both paths. All four cases bound 400k descriptor sets.

Geometry replay in **ns per draw** including pass and copy recording. Tails are frame times divided by physical draws.

| Draws | VRX median / P95 / P99 | SDL median / P95 / P99 | Reverse VRX / SDL medians |
|---:|---:|---:|---:|
| 1k | 102.6 / 122.7 / 143.1 | 96.3 / 106.8 / 121.3 | 112.5 / 102.3 |
| 10k | 104.2 / 119.7 / 126.6 | 95.1 / 98.2 / 102.3 | 113.5 / 104.8 |
| 25k | 113.8 / 124.9 / 130.7 | 102.5 / 109.0 / 112.4 | 121.0 / 111.2 |
| 50k | 123.7 / 130.1 / 138.1 | 113.4 / 116.9 / 122.1 | 135.1 / 123.7 |
| 75k | 135.9 / 140.6 / 142.7 | 126.7 / 133.3 / 137.8 | 147.0 / 136.7 |
| 100k | 149.7 / 158.9 / 164.6 | 137.6 / 144.5 / 147.9 | 160.2 / 148.1 |

The [6G.1](scaling.md#scaling-interpretation-and-limits) 87→148 ns trend recurs with a higher starting point. The strict sweep follows 100k controls and changes grid dimensions and ordering policy. Within this sweep direct SDL rises by 41.3 / 45.8 ns versus VRX by 47.1 / 47.7 ns. The gap at 100k is about 1.21 ms per frame in both orders. Fixed went from 69.8 / 69.2 to 68.5 / 66.2 ns (VRX / SDL, first run), material from 191.2 / 180.4 to 203.1 / 190.3 and pipeline from 340.2 / 317.9 to 570.9 / 549.5. Reverse 100k pipeline measured 573.9 / 589.0, so its path ranking is unstable. The comparison includes differences in loop and resource lookup costs. It cannot isolate opcode decoding alone.

### Validation cost and probe overhead

The [validator](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/vendor/vrx/src/backend/sdlgpu/validate.c) clocks each successful command from header decode through checks. Pass includes copy and render begin/end. Bindings include material selection, samplers and uniform pushes. Run 1 continuous unique full medians follow. Total divided by count gives the instrumented average per command.

| Class | Count | Total ns | ns per command |
|---|---:|---:|---:|
| Upload | 3 | 101,460 | 33,820 |
| Pass | 4 | 180 | 45 |
| Binding | 300,005 | 7,679,754 | 25.6 |
| Draw | 100,000 | 2,794,826 | 27.9 |

The storage upload checks 100,001 logical requests. Resident unique still spent 98,394 ns on its single copy. Sparse spent 278,314 ns on 8,192 independent uploads (34 ns each). The single identical draw checked 100k records in 361,687 ns. Command count alone misses both forms of nested work.

Ordinary versus instrumented validation in ms was 2.647 → 20.060 for unique full, 2.346 → 19.859 for resident unique, .066 → .522 for sparse and .358 → .363 for identical full. Clock reads and accumulation dominate short commands. The outer timer includes bookkeeping outside individual intervals. Use ordinary totals for budgeting and keep per-command probes out of normal builds. No checks were relaxed.

### Replay regression checks

The [unchanged](../data/vrx-6g3a/unchanged.csv), [final](../data/vrx-6g3a/standard.csv) and [6G.2](../data/vrx-6g2/standard.csv) standard series matched all 32 rows on counts, useful and transferred bytes, T1, T2 and peak. Optimized single-worker identical / unique CPU in ms was 3.243 / 7.354 in [M1](../data/vrx-baseline.csv), 2.212 / 4.186 in 6G.2, 2.101 / 4.132 before and 2.176 / 4.490 after. The five-trial unique increase and second-run GPU replay drift warrant the [6G.6 repeat](../../TODO-DONE.md#6g6-integrated-regression-evaluation). Normal library code is unchanged.

Both Bake rebuilds, installed header comparison and compilation, four demo frames, all eight warnings-as-errors suites, 808 extended trials, instrumented backend rejection tests, 480,000 equal demo pixels and twelve timestamped frames passed. Use the [shared commands](../../vendor/vrx/README.md#tests), `bash benchmarks/run.sh --extended`, `bash benchmarks/run.sh --gpu` and `bake run examples/triangle -- --frames 4`. Clang 19 syntax and warnings, clang-format, Bash syntax and strict mypy on both changed Python files passed.
