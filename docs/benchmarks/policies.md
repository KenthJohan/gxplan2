# Geometry bindings, depth and mixed scenes

Use the [historical runner](../../benchmarks/README.md#historical-experiments) at `ff6a675` for the experiment commands below.

[Benchmark index and measurement boundaries](../benchmarks.md)

## Milestone 6G.4 mixed scenes and rendering policies

**Both geometry bindings cost time on the packed grid.** Keep zero-offset VRX draws until the compiler and backend can preserve shader-visible indices and validate the addressed ranges. Keep state-first opaque ordering as the default. Explicit depth bands paid off when they removed expensive fragment work. The existing per-phase and per-interval batching checks recovered most of the shared-geometry gain in mixed frames.

### Reproducing the policy experiments

2026-12-16 on `3b3e012` plus the test changes. Same [RTX 5080, driver 620.73.04, Ryzen 7 7800X3D, SDL Vulkan, GCC and build flags](scaling.md#reproducing-the-draw-measurements). No fixed clocks or presentation. Run from the repository root with fresh output directories.

```sh
# Unchanged source
bash benchmarks/run.sh > /tmp/unchanged.csv
bash benchmarks/run.sh --overdraw /tmp/unchanged-depth
bash benchmarks/run.sh --gpu-replay /tmp/unchanged-replay

# Policy experiments
bash benchmarks/run.sh --depth-policies /tmp/depth
bash benchmarks/run.sh --gpu-policies /tmp/policies
bash benchmarks/run.sh --gpu-policies /tmp/repeat
```

[Unchanged depth samples](../data/vrx-6g4/unchanged-depth/samples.csv) and [tails](../data/vrx-6g4/unchanged-depth/percentiles.csv) reproduce the [6D control](ordering.md#depth-buckets-and-gpu-checks). The complete [unchanged replay series](../data/vrx-6g4/unchanged-replay/samples.csv.gz) and [summaries](../data/vrx-6g4/unchanged-replay/percentiles.csv) include both direct and VRX paths. The new [policy fixture](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/vrx/gpu/vrx_gpu_policies.h) and [checker](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/tools/vrx_gpu_policies.py) cover 4,848 measured frames per sweep, split between 1,616 direct and 3,232 mixed frames. See [first samples](../data/vrx-6g4/policies/samples.csv.gz), [first percentiles](../data/vrx-6g4/policies/percentiles.csv), [repeat samples](../data/vrx-6g4/repeat/samples.csv.gz) and [repeat percentiles](../data/vrx-6g4/repeat/percentiles.csv). The first sweep checked eligibility on the optimized verification frame and repeated it as group metadata. The repeat counts eligible packets after every submission and strengthens the independent address audit below.

All new groups have one reference and one optimized image check, three warm-ups, 101 continuous samples and a final readback after timing. Use nearest ranks 51, 96 and 100. Compare full images within each workload, including all binding or batching alternatives. One encoder, inline compilation and three fenced slots. CPU measures begin through submission including slot waits. Replay includes recording uploads and the render pass. GPU timestamps include uploads and rendering and can overlap CPU. Completed FPS uses consecutive GPU end timestamps including idle gaps. Native region, byte, draw and instance counts matched throughout. Validation, ordering and batching within compilation are nested timings. Backend validation is separate. Report occupied working bytes from VRX, excluding fixture arrays, attachment storage, retained capacity and driver allocations.

### Vertex and index rebinding

Use the [direct SDL loop](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/vrx/gpu/vrx_direct_sdl.h) on the same unique 100 × 10 or 400 × 250 grid as [6G.3A](replay.md#direct-sdl-recording). Strict sequence, one transform and uniform push per draw, no combining, one material, one pipeline and three uploads totaling 146 B per input. The first mesh is at the current slot's upload offset. Mesh j advances by 60 vertex bytes and 6 index bytes. Each fixed binding instead advances the corresponding draw argument by 3j elements. All four cases still build and validate the same T2, including 200,002 buffer bindings at 100k. This measures replacing only replay. T2 remains 6,800,204 B and peak 36,331,528 B at 100k.

The [separate audit](../data/vrx-6g4/policies/bindings.csv) and [repeat](../data/vrx-6g4/repeat/bindings.csv) check five direct frames per group and their VRX references. The [Vulkan probe](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/support/gpu/vrx_gpu_time.c) checked effective addresses relative to the first binding, then against the actual upload destinations and buffer identities in the repeat. Every mesh has the same local triangle indices, so image comparison alone would miss a stale first index. Each frame bound one pipeline and four descriptor sets per draw. Each changing buffer had N native binds and each fixed buffer had one. Audit timings are excluded.

The first run increases size, then the second process reverses both size and policy order. Forward / reverse medians from the first sweep. Replay tails divide whole-frame recording times by draw count.

| Draws | Rebind | Replay ns/draw | Replay P99 ns/draw | CPU µs | GPU µs |
|---:|---|---:|---:|---:|---:|
| 1k | Both | 81.7 / 90.8 | 107 / 102 | 169 / 180 | 32.4 / 59.4 |
| 1k | Vertex | 74.3 / 81.0 | 159 / 96 | 163 / 171 | 31.1 / 54.0 |
| 1k | Index | 68.5 / 77.1 | 86 / 85 | 157 / 167 | 26.9 / 56.1 |
| 1k | Neither | 56.0 / 67.4 | 67 / 76 | 146 / 157 | 26.3 / 51.1 |
| 100k | Both | 131.1 / 140.3 | 155 / 149 | 21,521 / 22,317 | 2,172 / 2,175 |
| 100k | Vertex | 106.0 / 105.8 | 154 / 113 | 18,835 / 18,770 | 2,038 / 2,028 |
| 100k | Index | 101.1 / 100.8 | 108 / 106 | 18,320 / 18,275 | 1,629 / 1,621 |
| 100k | Neither | 67.1 / 55.1 | 73 / 59 | 14,949 / 13,751 | 1,559 / 1,557 |

Unchanged direct SDL with both bindings measured 97.0 / 97.7 ns at 1k and 138.8 / 139.3 ns at 100k. The focused run omits earlier state, residency and sparse controls. The 1k GPU median moved substantially after 100k, so compare policies within an order. At 100k, removing vertex changes saved more GPU time than removing index changes. Fixing both raised completed FPS from 46.0 / 44.6 to 66.7 / 72.3. GPU tails still varied, including a 5.16 ms reverse P99 for both bindings.

The repeat retained the median lead for neither binding in both orders at both sizes. At 100k, replay in ns/draw was 128.0 / 141.7 for both, 104.7 / 105.7 vertex, 100.4 / 107.1 index and 67.0 / 56.6 neither. The two single-bind CPU rankings therefore depend on run order. Fixing both reduced CPU from 21.13 / 22.41 to 15.07 / 13.92 ms and GPU from 2.16 / 2.17 to 1.57 / 1.58 ms. At 1k, reverse GPU time for both fell back to 32.9 µs in the repeat.

**Keep the [VRX draw contract](../../vendor/vrx/README.md#draw-contract).** A nonzero base vertex can change a shader's vertex ID. Packed triangles with one stride and index format do not establish equivalence for arbitrary slice offsets, strides, generations or formats. First index alone looks promising and leaves vertex IDs intact. A production candidate must preserve slice validation and prove a common binding, account for encoding costs and test nonuniform indices and offsets. Keep the direct loop as a control for [renderer comparisons](external.md#equal-physical-work).

### Depth bands and fragment cost

The [depth fixture](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/vrx/gpu/vrx_overdraw.c) retains 64 opaque layers on each of 64 tiles, a D32 less-than test with writes and precise occlusion queries. State groups by material then depth. Bands use eight consecutive near-to-far phases with state order inside each. The [heavy fragment shader](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/support/shaders/vrx_overdraw.frag) performs 32 dependent vector iterations, writes the result into red and blue and preserves green to verify the nearest layer. Reference, optimized and last-frame images matched byte for byte across both patterns and both policies for each size and shader. Run 2 reverses the four groups. GPU time includes the query commands. The queries count depth successes. Shader invocation counts are unavailable.

Clustered material changes every four layers. Bands raise draws from 8 to 16 and reduce passing layers from 8 to 2. Passing samples fell from 1,249,280 to 312,320 at 800 × 600, 4,915,200 to 1,228,800 at 1600 × 1200 and 19,660,800 to 4,915,200 at 3200 × 2400. Cycling changes every layer. Bands raise draws from 8 to 64 and leave all eight passing layers. Each optimized frame copies 328,168 B in three regions. Peak VRX bytes rise from 796,272 to 797,452 clustered or 801,676 cycling.

Each row links 808 raw samples and the corresponding percentiles. State → bands, medians in µs. CPU columns use the forward run.

| Resolution | Shader | Cluster CPU | Cluster GPU | Cluster GPU reverse | Cycle CPU | Cycle GPU | Cycle GPU reverse |
|---|---|---:|---:|---:|---:|---:|---:|
| 800 × 600 | [Simple](../data/vrx-6g4/depth/1x-simple/samples.csv) · [tails](../data/vrx-6g4/depth/1x-simple/percentiles.csv) | 153 → 158 | 33.8 → 35.0 | 33.8 → 35.2 | 154 → 165 | 35.3 → 35.0 | 35.1 → 34.3 |
| 800 × 600 | [Heavy](../data/vrx-6g4/depth/1x-heavy/samples.csv) · [tails](../data/vrx-6g4/depth/1x-heavy/percentiles.csv) | 152 → 159 | 61.3 → 36.2 | 61.3 → 35.7 | 153 → 164 | 62.2 → 60.1 | 62.4 → 60.7 |
| 1600 × 1200 | [Simple](../data/vrx-6g4/depth/2x-simple/samples.csv) · [tails](../data/vrx-6g4/depth/2x-simple/percentiles.csv) | 154 → 161 | 49.4 → 43.8 | 48.8 → 44.2 | 155 → 166 | 46.2 → 55.5 | 45.3 → 56.1 |
| 1600 × 1200 | [Heavy](../data/vrx-6g4/depth/2x-heavy/samples.csv) · [tails](../data/vrx-6g4/depth/2x-heavy/percentiles.csv) | 156 → 158 | 160.1 → 68.3 | 160.3 → 67.1 | 157 → 168 | 160.3 → 167.8 | 161.1 → 167.0 |
| 3200 × 2400 | [Simple](../data/vrx-6g4/depth/4x-simple/samples.csv) · [tails](../data/vrx-6g4/depth/4x-simple/percentiles.csv) | 153 → 159 | 122.2 → 86.3 | 122.3 → 86.2 | 155 → 167 | 116.3 → 133.5 | 116.4 → 134.3 |
| 3200 × 2400 | [Heavy](../data/vrx-6g4/depth/4x-heavy/samples.csv) · [tails](../data/vrx-6g4/depth/4x-heavy/percentiles.csv) | 565 → 202 | 555.9 → 194.9 | 558.9 → 194.8 | 566 → 602 | 557.1 → 592.8 | 556.1 → 589.5 |

The original small shader result holds at 800 × 600. With more pixels or heavier shading, the clustered GPU ranking reverses. Only the largest heavy case also clearly lowers CPU through submission, which includes slot waits. GPU P99 there fell from 564 / 565 to 199 / 200 µs. Cycling GPU P99 rose from 565 / 566 to 600 / 593 µs. Keep bands explicit where order is legal and measurements justify them. VRX cannot infer depth rejection or shader cost from material count.

### Shared geometry in mixed frames

Use four opaque phases of 25,000 inputs each and 256 deterministic materials. Replace the last one or eight meshes of phase zero with a second mesh. Leave them in the same interval, insert a boundary before them or give them a separate phase. The other three phases stay identical. Like the [6E comparison](parallelism.md#compatibility-by-frame-phase-and-interval), this tests how far a failed frame proof propagates. Here the changed packets come late, the encoder records in phase order and the full frame runs on real hardware. All optimized variants upload 14.6 MB in three regions. Each vertex and index array contains all 100k triangles to hold preparation and transfer size fixed even when most draws select mesh zero.

The [fixture](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/vrx/gpu/vrx_gpu_policies.h) compares normal local checks with a test-only control that clears interval eligibility **after** ordering. Both pay for classification and form the same legal batches. This isolates savings in the batch scan. It does not measure deleting the proof stage. Before timing, an independent comparison sort checks every expanded matrix index and verifies that batches stay inside the intended phase, interval, mesh and material. A separate count checks native draws. Center pixels and full reference images agree. The two processes reverse both scene and policy order.

First sweep forward medians in µs except for counts. Fast inputs use the state-only batch scan. Each pair compares local / full checks, with ordinary ordering, validation and GPU shown for local.

| Scene | Fast inputs | Draws | Validate | Order | Batch | Compile | CPU | GPU |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Shared | 100,000 | 1,024 | 336 | 186 | 46 / 673 | 857 / 1,487 | 3,824 / 4,425 | 602 |
| Same interval, 1 | 75,000 | 1,025 | 336 | 446 | 203 / 682 | 1,277 / 1,755 | 4,236 / 4,699 | 600 |
| Cut, 1 | 99,999 | 1,025 | 336 | 524 | 46 / 681 | 1,197 / 1,833 | 4,167 / 4,771 | 599 |
| Separate phase, 1 | 99,999 | 1,025 | 337 | 446 | 46 / 679 | 1,119 / 1,755 | 4,079 / 4,700 | 602 |
| Same interval, 8 | 75,000 | 1,032 | 339 | 447 | 204 / 682 | 1,279 / 1,759 | 4,237 / 4,691 | 599 |
| Cut, 8 | 100,000 | 1,032 | 338 | 524 | 46 / 680 | 1,196 / 1,834 | 4,153 / 4,767 | 601 |
| Separate phase, 8 | 100,000 | 1,032 | 335 | 445 | 46 / 679 | 1,116 / 1,754 | 4,059 / 4,680 | 599 |
| World | 92,000 | 8,770 | 380 | 444 | 84 / 659 | 1,303 / 1,872 | 5,370 / 5,931 | 730 |

**Unaffected phases keep the fast scan.** Isolating one exception restores the shared batch time but still costs about 260–338 µs extra ordering. A singleton cannot form a run. Eight exceptions share the second mesh and qualify together even though their distinct materials prevent merging. The repeat gave 204–205 µs for the affected-interval batch scan and 45–46 µs after isolation. Preserve declared cuts and phases. Introducing a cut just for speed can also block legal merges.

World keeps 90k shared inputs in three opaque phases. A fourth adds 4,000 draws on 16 meshes with 1,024 depth keys. Then come 2,000 back-to-front alpha inputs, 2,000 strict UI inputs and 2,000 strict debug inputs alternating meshes. Each alpha pair records near before far and blends at 50% over black. Each UI pair writes the higher material first. Reversing either visible order fails the center check. This grid uses depth for sorting, with hardware depth tested separately above. The three shared phases plus UI account for the 92k eligible packets. T2 occupied 536,452 B and peak work 26,783,904 B, equal for both scans.

World compilation P95 / P99 was 1.35 / 1.37 ms local versus 1.91 / 1.94 ms full, and 1.46 / 1.64 versus 1.91 / 1.95 in reverse. Completed FPS rose from 168 to 186 and 166 to 184. Repeat CPU medians fell from 5.98 to 5.42 ms and 5.94 to 5.40 ms. GPU differences changed sign. These results concern batching on a deterministic grid with precomputed object descriptions, small triangles and 1 × 1 textures. They exclude scene extraction and do not predict the cost of a production world.

### Rendering policy regression checks

The [unchanged CPU control](../data/vrx-6g4/unchanged.csv), [final standard rows](../data/vrx-6g4/standard.csv) and [6G.3B](../data/vrx-6g3b/standard.csv) agreed on work, traffic, T1, T2 and peak across 32 rows. All 22 shared [M1](../data/vrx-baseline.csv) rows agreed on inputs, draws and instances. Optimized single-worker identical / unique 100k CPU medians in ms were 3.243 / 7.354 in M1, 2.153 / 4.201 in 6G.3B, 2.263 / 4.179 before and 2.102 / 4.159 after. Final unique recording / compilation cost 12.94 / 28.64 ns per input. The five-trial standard measurements leave [6G.6](../../TODO-DONE.md#6g6-integrated-regression-evaluation) regression questions open.

Both Bake rebuilds, installed header comparisons and consumer compilation, all eight CPU suites, 808 extended trials, four demo frames, 480,000 matching pixels and twelve timestamped frames passed. Use the [shared commands](../../vendor/vrx/README.md#tests), `bash benchmarks/run.sh --extended`, `bake run examples/triangle -- --frames 4` and `VRX_REPLAY_AUDIT=1 bash benchmarks/run.sh --gpu-replay /tmp/audit`. The latter reproduced the [6G.3A binding audit](../data/vrx-6g3a/bindings.csv) byte for byte. Clang 19 warnings, syntax and static analysis on the new paths, formatting, Bash syntax, strict mypy 2.4.1 and Doxygen passed. The experiment leaves production code and execution contracts unchanged.
