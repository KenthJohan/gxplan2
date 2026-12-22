# 6K.1 Direct Vulkan reference

On the RTX 5080, **where the CPU wrote the 4 MB upload** changed asteroid GPU time more than any tested shader, descriptor or barrier change. With SDL's staging type, the independent Vulkan path took about 179 µs on the GPU. With bgfx's staging type it took 45 µs. This more than spans the [original 179 vs 58 µs gap](external.md#equivalent-images-with-resident-geometry). Writing that memory cost more CPU time. Keep both controls when evaluating a renderer backend.

## Staging placement

The [memory audit](../../benchmarks/support/gpu/external_audit.h) followed each 4,000,000-byte copy through its buffer bindings to Vulkan allocation properties. All destinations were device-local (flags 1). The sources were coherent and host-visible, with flags 14 for SDL, 7 for bgfx. Direct Vulkan varied only the source type, then separately tested a bulk host copy before submission. All paths kept one GPU copy, 1,000 mesh-ordered draws, 50,000 instances and the same output.

[Placement samples](../data/vrx-6k1/placement/samples.log.gz) · [Per-run percentiles](../data/vrx-6k1/placement/summary.csv). Times are µs, medians of four run medians. FPS is the median of four completed rates. Preparation includes Flecs and runs outside renderer wall time.

| Path and source | Flags | Prepare | Pack | Record | Wall | GPU | Drained latency | FPS |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| SDL, cached host | 14 | 1329 | 222 | 96 | 327 | 178.5 | 575 | 591 |
| Vulkan, cached host | 14 | 1324 | 212 | 68 | 284 | 179.0 | 493 | 607 |
| Vulkan, uncached host | 6 | 1198 | 260 | 71 | 339 | 113.3 | 484 | 638 |
| Vulkan, mapped device | 7 | 1203 | 264 | 74 | 346 | 45.0 | 417 | 635 |
| Vulkan, host pack then memcpy to mapped device | 7 | 1219 | 363 | 71 | 442 | 45.0 | 517 | 592.5 |
| bgfx, mapped device | 7 | 1258 | 204 | 85 | 571 | 57.7 | 723 | 538.5 |

Moving the source to mapped device memory reduced Vulkan GPU time and increased renderer wall in every pair against cached host. CPU stores occur before the command buffer executes. GPU timestamps exclude those stores. The preparation change is also large enough to affect completed FPS. The device-local and uncached-host FPS ranges overlap. The extra memcpy increased wall in every pair while GPU time stayed flat. Do not select a placement from GPU time alone.

The remaining 13 µs between Vulkan and bgfx with the same memory flags is unresolved. bgfx used 1,000 vertex binds, one index bind and 1,000 descriptor set binds. Packed Vulkan used one bind per geometry buffer and 4,000 sets across 1,000 calls. bgfx also uses its own shader binaries, vec4 base, RGBA target, dynamic buffers, scratch packing, synchronization and synchronous frame call. Its pack clock excludes work done in that call. Allocation flags identify permitted access, without measuring cache traffic, PCIe traffic or physical residency.

## Geometry addressing

The 125 × 80 grid has 10,000 distinct resident triangles, 10,000 indexed draws and a single 800,000-byte copy. Each vertex is 20 bytes. Every mesh has the same local 16-bit indices 0, 1, 2. A wrong first index can therefore pass an image comparison. For mesh i, the native audit checked both the individual operands and the effective addresses `vertexOffset + 20 × baseVertex = 60 × i` and `indexOffset + 2 × firstIndex = 6 × i`, against the setup buffers. First instance stayed zero.

The remaining tables combine the [first matrix](../data/vrx-6k1/summary.csv) and [full repeat](../data/vrx-6k1/repeat/summary.csv). Each value is the median of eight run medians or rates. Times are µs. Compare within each API against slices.

| API | Draw offsets | Vertex / index binds | Record | Wall | Process CPU | GPU | FPS |
|---|---|---:|---:|---:|---:|---:|---:|
| SDL | Neither | 10k / 10k | 885.8 | 918.0 | 919.8 | 215.1 | 995.5 |
| SDL | First index | 10k / 1 | 757.7 | 789.8 | 791.0 | 202.6 | 1139 |
| SDL | Base vertex | 1 / 10k | 709.3 | 743.4 | 744.4 | 161.3 | 1207 |
| SDL | Both | 1 / 1 | 584.2 | 616.2 | 617.0 | 155.1 | 1402 |
| Vulkan | Neither | 10k / 10k | 654.6 | 690.0 | 690.6 | 216.9 | 1287 |
| Vulkan | First index | 10k / 1 | 571.7 | 605.9 | 606.9 | 202.8 | 1440 |
| Vulkan | Base vertex | 1 / 10k | 554.5 | 588.1 | 588.9 | 161.4 | 1490 |
| Vulkan | Both | 1 / 1 | 462.2 | 495.1 | 496.7 | 154.8 | 1717 |

Both offsets together improved wall, GPU and FPS in all eight pairs on each API. Base vertex contributed more GPU time than first index. SDL first index alone lost one CPU comparison in the repeat's second run. Recording reached 930 µs there, compared with 748–759 in the other three repeat runs. GPU time stayed within 2 µs and the increase did not persist. These direct loops omit T2, validation and compiler costs. Base vertex changes the vertex ID seen by shaders. The [existing zero-offset contract](../../vendor/vrx/README.md#draw-contract) remains in force.

## Descriptors and instance base

Keep the mesh-ordered asteroid bins, host-cached staging and packed addressing. The audit counted **writes** separately from the four sets bound at every draw. On this adapter the dynamic uniform pages fit 447 draws each. Frame updates cost two storage writes plus three uniform writes. The material path updates a separate set at every change or binds an immutable set prepared once per texture. Slot fences protect every mutable set, page and staging allocation.

| Vulkan change | Storage / uniform / texture writes | Record | Wall | GPU | FPS |
|---|---:|---:|---:|---:|---:|
| Update both groups | 2 / 3 / 1000 | 69.0 | 289.6 | 179.0 | 606 |
| Cache material | 2 / 3 / 0 | 50.5 | 269.8 | 179.0 | 615 |
| Cache frame | 0 / 0 / 1000 | 70.1 | 305.2 | 179.0 | 604.5 |
| Cache both | 0 / 0 / 0 | 53.2 | 282.5 | 179.0 | 612.5 |
| Push base | 2 / 0 / 1000 | 79.9 | 310.8 | 178.1 | 605 |
| Explicit XY shader | 2 / 3 / 1000 | 70.1 | 282.1 | 179.2 | 609.5 |
| Three storage destinations | 2 / 3 / 1000 | 69.8 | 292.7 | 179.0 | 608.5 |
| Uncached host uniforms | 2 / 3 / 1000 | 70.5 | 300.8 | 179.6 | 604.5 |
| All-command storage barriers | 2 / 3 / 1000 | 73.6 | 310.6 | 179.3 | 597.5 |

Material caching reduced recording in every pair against updates. The frame-only result split evenly. Packing variability affected wall rankings. Material caching alone took 247 µs wall in the first series and 291 µs in the repeat, with packing at 195 and 229 µs. Only the recording effect was consistent. Push constants increased recording in all eight comparisons. Neither the shader nor barrier variation reproduced the staging effect. The slot experiment kept the same barriers to isolate destination choice.

The [vertex variants](../../support/rendering/shaders/triangle.vert) keep two read-only std140 buffers at set 0 bindings 0 and 1, backed by the same storage. A uint in set 1 binding 0 gives the first record at `4 × instance count + bin offset`. Add the zero-based instance ID, fetch one 16-byte record and use its first word to index a 64-byte matrix. The push variant replaces only the base source with a four-byte vertex push range at offset zero, leaves set 1 empty and removes dynamic offsets and page writes. Set 2 always holds the combined fragment sampler, set 3 is empty. The separate XY variant uses columns 0, 1 and 3 for these zero-Z triangles. It retains the uniform and layout.

## Draw order and wraparound

All three direct controls visited exactly the same mesh bins with matrices and record offsets fixed. Material order visits meshes 0, 10, …, 990 then 1, 11, … by texture. Adjacent material runs fall from 1,000 to 10. The table shows mesh → material order and the number of paired wall improvements.

| API | Record | Wall | GPU | FPS | Lower wall |
|---|---:|---:|---:|---:|---:|
| SDL | 94.5 → 67.0 | 322.6 → 283.7 | 178.7 → 178.4 | 597.5 → 607 | 6/8 |
| Vulkan | 69.0 → 53.7 | 289.6 → 287.1 | 179.0 → 178.8 | 606 → 607 | 4/8 |
| bgfx | 84.6 → 28.5 | 565.8 → 508.2 | 57.8 → 57.3 | 538.5 → 565 | 8/8 |

Recording improved every time. Completed FPS improved in 5, 4 and 7 pairs respectively. As in the [independent 6I evaluation](external.md#independent-evaluation), keep mesh order as the matched reference and retain material order as a separate strategy.

The [runner](../../benchmarks/external/native.py) verifies frames 1, 49, 50, 99, 100, 106 and 207 outside throughput. Strict VRX, matched SDL and matched bgfx emit 50,000 draws. Automatic and consecutive VRX emit 1,000, 1,001, 1,001 and 1,000 at the four wraparound steps. VRX binning and all resident direct variants retain 1,000. The eight original paths and all added variants matched strict VRX byte for byte. Unique meshes use frames 1, 106 and 207. Per-slot pixel checks precede full comparisons.

## Method and evidence

2026-12-19, `e2927f7` plus this change. Linux 7.3.0-15 x86-64, Ryzen 7 7800X3D, GeForce RTX 5080, NVIDIA 620.73.04, Vulkan 1.4.357, SDL 3.5.0 `d629eb3bf`, glslang 15.4.0, GCC/G++ 15.3.0. Use the [pinned Flecs and bgfx dependencies](../../benchmarks/external/README.md#reproduction), [build flags](../../benchmarks/external/build.sh), [shader header hashes](../data/vrx-6k1/shaders.sha256) and [run commands](../../benchmarks/external/README.md#direct-vulkan-reference). GNU C11, `-O3`, renderer assertions off, probe assertions on. Desktop active, no fixed clocks or thread pinning.

- The [direct renderer](../../benchmarks/external/vulkan.c) uses Vulkan 1.1, one graphics queue, three fenced primary command buffers and no surface. The shared input uses 60 vertex bytes and 6 index bytes per mesh, 256 one-pixel RGBA8 textures, point sampling, 800 × 600 BGRA8 UNORM, opaque black clear, store, one sample and no depth or blending. Negative viewport height matches SDL orientation. Setup uploads geometry once from offsets 0 and the vertex byte length. Each frame copies the full matrix and record buffer at zero source and destination offsets. The default SPIR-V matches SDL byte for byte.
- SDL creates a hidden window and manages pooled buffers, pages, command buffers, transitions and fence release. The reference preallocates descriptors, uses dedicated allocations and persistent coherent mappings, fixes viewport and scissor in the pipeline and begins the command buffer before packing. It writes storage and uniform descriptors separately and skips empty updates. SDL groups writes, can issue zero-write updates and acquires its command buffer after packing. Both use a 4 KiB uniform range, 32 KiB pages and 64-byte dynamic steps here. The native pass orders previous color writes and readbacks before discarding the old contents. Storage barriers order vertex reads before overwrite and transfer writes before vertex reads. The broad variant widens both stage masks while retaining the accesses.
- [First log](../data/vrx-6k1/samples.log.gz) · [Repeat log](../data/vrx-6k1/repeat/samples.log.gz) · [Placement log](../data/vrx-6k1/placement/samples.log.gz). The placement series followed the first matrix. The repeat includes the new memory flags probe in audits. Each matrix runs forward, reverse, forward, reverse in fresh processes. One cold frame and four warm-ups precede 101 continuous and 101 individually drained frames. Renderer wall and aggregate process CPU exclude preparation and end at submission. GPU timestamps span the render command buffer including copies. Completed FPS counts 101 consecutive GPU completion intervals, including preparation and gaps. Drained latency adds device idle. The summaries include nearest-rank P50/P95/P99. Each P99 is only the second-largest observation in its run.
- Across the three series the checker paired 57,133 frames and validated 501 readbacks. Separate four-frame processes enabled Khronos core and synchronization validation for strict VRX and direct SDL and Vulkan variants. The runner verified device-layer activation and detected no validation errors. The pre-existing bgfx comparison used image and work checks. Audits and validation are excluded from timing. The [ordinary probe](../../benchmarks/support/gpu/vrx_gpu_time.c) still counts draws, instances and transfer work on timed runs.
- Median asteroid setup took 274 / 98 / 105 ms for SDL / Vulkan / bgfx. End-of-run process RSS was 184 / 150 / 263 MB and outstanding Vulkan allocations 115 / 20 / 239 MB. These overlap and include different pool capacities. Offscreen Vulkan avoids window setup. The warmed mesh-order wall P99 medians were 382 / 368 / 662 µs. No sustained tail guarantee follows.

## Shared checks

The [unchanged control](../data/vrx-6k1/unchanged.log.gz) used the original external build at `e2927f7`. For scenes 3 then 1 run `compare 0 SCENE 0 REF 1` then `compare 1 SCENE 1 REF 0` under the 6I timing layer. Direct SDL took 332 / 611 µs wall and 179 / 155 µs GPU for resident asteroids / unique meshes. The original three image signatures match the new audit. The original method included readbacks outside sampled windows.

The standard CPU harness ends at compilation with SDL doubles. All 32 [before](../data/vrx-6k1/before.csv), [after](../data/vrx-6k1/after.csv) and [6J](../data/vrx-6j/after.csv) rows agree on draws, instances, copies, useful and transferred bytes, T1, T2 and peak bytes. Median row CPU change was +0.85% against 6J. The local before run overlapped dependency compilation and is useful only for counts. All 22 shared [M1](../data/vrx-baseline.csv) rows retain inputs, draws, instances and useful bytes, with a third of the original traffic for nonempty rows. Optimized 100k unique took 7.35 / 4.17 / 4.18 ms for M1 / 6J / 6K.1. M1 omitted backend begin and later ownership and validation work. No library performance change was made.

Nine VRX suites, recursive Bake rebuild, explicit example and Flecs benchmark rebuilds, formatting, shell syntax, strict Python typing, checker tests, historical summary regeneration, Doxygen and SPIR-V validation passed. The [GPU smoke test](../data/vrx-6k1/demo.log) matched 480,000 pixels and recorded 12 frames. The [triangle](../data/vrx-6k1/triangle.log) and [Flecs](../data/vrx-6k1/flecs_instancing.log) examples each ran 12 SDL GPU frames with 80 and 960 bytes per frame respectively using the [6J commands](ownership.md#shared-checks). Native VRX example execution depends on 6K.3. This reference has no VRX backend entry point.
