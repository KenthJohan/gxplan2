# External renderer comparisons

**6I · 2026-12-18 · `fa3746b` plus this benchmark.** With equal indexed draws and uploads, direct SDL used the least renderer CPU time in all five scenes. VRX recovered much of its cost when it could collapse draws. With 256 varying materials, grouping matrices before VRX recording more than halved renderer time again. Unique meshes and strict UI kept 10,000 draws. No library policy changed.

[Reproduction and dependency revisions](../../benchmarks/external/README.md#reproduction) · [Raw samples](../data/vrx-6i/samples.log.gz) · [All stages, medians and tails](../data/vrx-6i/summary.csv) · [Initial controls](../data/vrx-6i/initial/samples.log.gz) · [Initial summary](../data/vrx-6i/initial/summary.csv)

## Equal physical work

Each pair below gives **forward / reverse** medians in µs for renderer wall time through submission. These runs used strict sequence, one indexed triangle per object, one instance per draw, one pass, the same material changes and three dynamic buffer copies. The last column subtracts direct SDL from VRX within each repeat and divides by input count. It includes recording, compilation, validation, replay and differences in buffer management.

| Scene | Objects | Transfer B | VRX | Direct SDL | bgfx | VRX extra ns/input |
|---|---:|---:|---:|---:|---:|---:|
| Repeated | 10,000 | 1,460,000 | 1,009 / 1,049 | 593 / 618 | 1,175 / 1,151 | 42 / 43 |
| Unique | 10,000 | 1,460,000 | 1,739 / 1,698 | 1,092 / 936 | 1,326 / 1,345 | 65 / 76 |
| 256 materials | 10,000 | 1,460,000 | 1,865 / 1,883 | 1,208 / 1,239 | 1,891 / 1,859 | 66 / 64 |
| Asteroids | 50,000 | 4,066,000 | 5,263 / 5,415 | 3,118 / 3,136 | 5,639 / 5,573 | 43 / 46 |
| UI | 10,000 | 800,068 | 1,424 / 1,432 | 797 / 827 | 1,770 / 1,785 | 63 / 61 |

The [6G.3A replay experiment](replay.md#direct-sdl-recording) paid for VRX compilation and validation on both paths. Here the [same SDL draw operations](../../benchmarks/support/gpu/direct_draw.h) run with independent uploads, commands and fences. For unique meshes in the first run, VRX spent 129 µs recording, 280 compiling and 1,298 validating, replaying and submitting. Direct SDL spent 1,052 recording native commands and 3 submitting. bgfx spent 261 building submissions and 1,032 in its synchronous frame call. Compare totals across APIs because the stages contain different work.

The [initial run](../data/vrx-6i/initial/summary.csv) used the same matrix before the additional binned experiment and explicit separation of binding and draw offsets. Its direct unique medians were 928 / 926 µs. The slower forward repeat above limits precision. VRX and bgfx exchanged places on materials. Neither pair supports a general ranking between the libraries.

## What batching buys

Hold dynamic transfers and one input per object fixed. Enable batch permission and opaque sorting for VRX, retaining strict UI order. The table shows renderer wall medians in µs. GPU time covers the render command buffer including transfers. The automatic column isolates the combined effect of ordering and batching.

| Scene | Automatic draws | Automatic CPU | GPU matched → automatic, first run | Resident VRX CPU with consecutive grouping |
|---|---:|---:|---:|---:|
| Repeated | 1 | 256 / 255 | 184 → 77 | 69 / 66 |
| Unique | 10,000 | 1,746 / 1,717 | 249 → 250 | 1,635 / 1,642 |
| Materials | 256 | 346 / 341 | 190 → 79 | 336 / 346 |
| Asteroids | 1,000–1,001 | 1,774 / 1,596 | 757 → 186 | 465 / 544 |
| UI | 10,000 | 1,464 / 1,447 | 156 → 156 | 1,454 / 1,458 |

For repeated geometry, automatic batching moved first-run submission from 697 to 42 µs. Recording still took 130 µs. A single resident grouped packet took 7 µs to record. For UI the two triangles per cell overlap and consecutive textures differ. Keep painter order. Removing a 68-byte mesh upload and granting batch permission gave no repeatable improvement. Unique draws kept the cost of changing both geometry slices.

### Grouping before recording

With resident meshes, the direct and bgfx producers count opaque keys and scatter 16-byte instance records. VRX generates those records internally. The binned VRX producer instead scatters 64-byte matrices and records one packet per key. All counting, placement and recording are timed.

- **Materials.** Binning reduced VRX packets from 10,000 to 256 with identical native work. In the first run packing rose from 13 to 26 µs, recording fell from 134 to 4 µs and compilation from 73 to 10 µs. Total renderer time fell to **153 / 151 µs**. T1 fell from 800,000 to 20,480 B. Both produced 11,428 B of T2.
- **Asteroids.** Consecutive runs already reduced median packets to 2,000. Scattering by mesh kept 1,000 packets and removed the occasional extra draw when the last mesh wrapped to zero. Packing rose from 67 to 166 µs in the first run. Totals were **582 / 511 µs** versus 465 / 544 with consecutive grouping. The ranking reversed. Keep both controls and avoid a universal binning rule.

## Equivalent images with resident geometry

The table preserves the original resident strategies. VRX bins materials and groups consecutive asteroids. Direct SDL and bgfx visit asteroid bins in mesh order. The [independent evaluation](#independent-evaluation) also tested material order. Direct SDL uses first index and base vertex with fixed bindings, legal because the shader ignores vertex ID. bgfx selects subranges and uses sequential submission. Each path uploads one packed storage range, 800,000 B or 4,000,000 B for asteroids. The setup mesh payload is 660,000 B for grids, 66,000 B for asteroids and 68 B for UI. Repeated and material grids retain the original packed geometry control even though only mesh zero is selected.

Times in µs are first-run medians except where marked. CPU is process time across threads for the renderer. Latency ends at device idle in a separate series. FPS counts completed frames including preparation and gaps. See the [summary](../data/vrx-6i/summary.csv) for both orders and P50/P95/P99 of every stage.

| Scene | API | Wall P50 / P99 | CPU | GPU | Latency P50 / P99 | FPS forward / reverse |
|---|---|---:|---:|---:|---:|---:|
| Repeated | VRX | 69 / 84 | 70 | 41 | 173 / 272 | 7,047 / 7,090 |
| | SDL | 27 / 54 | 28 | 41 | 128 / 194 | 10,592 / 9,046 |
| | bgfx | 58 / 85 | 59 | 26 | 134 / 225 | 7,410 / 8,524 |
| Unique | VRX | 1,635 / 1,688 | 1,639 | 215 | 1,860 / 1,953 | 580 / 573 |
| | SDL | 574 / 712 | 576 | 154 | 795 / 939 | 1,472 / 1,406 |
| | bgfx | 1,317 / 1,701 | 1,318 | 189 | 1,528 / 2,147 | 711 / 704 |
| Materials | VRX binned | 153 / 191 | 154 | 42 | 262 / 512 | 4,127 / 4,217 |
| | SDL | 102 / 147 | 103 | 43 | 210 / 326 | 5,484 / 5,281 |
| | bgfx | 173 / 201 | 173 | 27 | 251 / 412 | 4,205 / 4,338 |
| Asteroids | VRX | 465 / 533 | 466 | 180 | 747 / 907 | 555 / 505 |
| | SDL | 291 / 417 | 292 | 179 | 580 / 791 | 606 / 600 |
| | bgfx | 559 / 871 | 561 | 58 | 719 / 1,032 | 549 / 577 |
| UI | VRX | 1,454 / 1,984 | 1,460 | 154 | 1,659 / 2,058 | 563 / 543 |
| | SDL | 790 / 951 | 791 | 154 | 1,042 / 1,390 | 912 / 852 |
| | bgfx | 1,868 / 2,062 | 1,870 | 145 | 2,090 / 2,481 | 458 / 482 |

Preparation can dominate. First-run resident asteroid update, extraction and projection took 1,322 / 1,324 / 1,208 µs for VRX / SDL / bgfx. UI took 291 / 288 / 312 µs. The grid generator alone took 68 µs for repeated VRX. End-to-end throughput and renderer-only wall time answer different questions. Stage medians do not add exactly. GPU time can overlap CPU work.

## Startup and memory

Ranges across the final matrix. Setup covers graphics initialization through device idle, excluding world creation, process startup and offline shader compilation. First-frame latency includes lazy pipeline work. The driver cache was left intact. SDL claims a hidden window while bgfx starts headless.

| API | Setup ms | First renderer latency ms | Post-idle RSS MiB | Live Vulkan allocations MiB |
|---|---:|---:|---:|---:|
| VRX | 254–424 | 0.50–12.50 | 140–216 | 100–109.5 |
| Direct SDL | 257–279 | 0.47–7.86 | 140–209 | 36–109.5 |
| bgfx | 106–123 | 5.36–18.32 | 232–315 | 196–230 |

The transfer counts above give occupied upload bytes, including two padding bytes for UI. Each direct producer also occupies 16 B per planned draw in an array sized to input count. VRX reports [peak frame bytes](../../vendor/vrx/README.md#measurements) including staging and compiler metadata. Repeated fell from 3,153,004 B matched to 812,984 B grouped and resident. Unique occupied 2,972,768 B even with resident meshes. These scopes differ from internal bgfx scratch, which was not separately measured.

RSS includes the world, driver, runtime and readbacks. Vulkan bytes sum outstanding allocation requests after the final readback with resources alive, including pools and host-visible allocations. They do not measure physical VRAM residency. Do not add them to RSS. SDL and bgfx choose their own allocation sizes. VRX partitions destinations across three slots. Direct SDL rotates three fenced transfer buffers and overwrites whole destinations in queue order. bgfx manages dynamic buffers and scratch internally.

## Method and limits

- Linux x86-64, Ryzen 7 7800X3D, RTX 5080, NVIDIA 620.73.04, Vulkan, SDL 3.5.0, GCC/G++ 15.3.0. Release builds with `-O3`, assertions disabled in renderer code and enabled in the [measurement layer](../../benchmarks/support/gpu/vrx_gpu_time.c). One renderer thread, inline compiler, bgfx single-thread mode, three configured slots or maximum frame latency. The same single-worker Flecs pool runs only during preparation. No affinity pinning, presentation or competing simulation.
- [6G grids](scaling.md#scaling-results) use 125 × 80 cells. [6H](flecs.md#grouping-and-layouts) uses the handles layout, all visible, one update per frame with 1% asteroid binding changes or UI table migrations. All paths share 800 × 600 offscreen rendering, clear, triangle positions and colors, texture data, matrix lookup and sampled green channel. SDL uses its embedded SPIR-V and a uint base. bgfx shaderc compiles equivalent math for these inputs with a vec4 base and an explicit zero-Z simplification. Red and blue are equal on RGBA and BGRA targets. Descriptor layouts, native offsets, barriers and shader binaries differ. No attribution of the bgfx GPU advantage to one cause is possible.
- Fresh process per case. Run matched first, then automatic, resident and binned. Reverse renderer order on repeat within each scene. Strategies run in fixed blocks. The last binning experiment has two VRX-only repeats. No assertion of global optimality across other shaders, workloads, threading policies or hardware.
- Each process records one cold and four additional warm-up frames, 101 continuous and 101 individually drained frames. The common Vulkan layer times command-buffer top to bottom and counts indexed draws, instances, buffer regions and bytes. Completed FPS uses elapsed time across 101 consecutive bottom timestamp intervals. Latency includes the same device wait after each submission. Renderer wall and process CPU end at submission, including any earlier queue waits. Use nearest-rank tails as observations from short series.
- All **15,318** rendered frames paired with their expected native work. All **222** readbacks checked visible pixel colors, including the last painter at each UI position. The first strict VRX run supplied full byte references for frames 1, 106 and 207. The remaining cases compared full images at those steps. CRCs remain in the log. The [negative tests](../../benchmarks/external/test_samples.py) reject altered counts, image signatures, intervals and pairings.

## Independent evaluation

On 2026-12-18, a [full repeat](../data/vrx-6i/evaluation/summary.csv) at `b2c1d33` used the same [hardware, build and sampling protocol](#method-and-limits). All 15,318 frames matched expected native work and all 222 readbacks matched the original image signatures. [Raw samples](../data/vrx-6i/evaluation/samples.log.gz) · [CPU baseline](../data/vrx-6i/evaluation/baseline.csv) · [Probe medians](../data/vrx-6i/evaluation/probes.csv) · [Probe logs and source changes](../data/vrx-6i/evaluation/probes.tar.gz) · [Reproduction](../data/vrx-6i/evaluation/README.md)

**Matched renderer cost.** Direct SDL led all five scenes again. The original VRX overhead of 42–76 ns/input reached 82 / 79 ns/input on unique meshes in the repeat. Direct SDL recording fell from 1,052 / 894 to 875 / 876 µs while its GPU medians stayed near 250 µs. The original range depends on control variability.

**Resident asteroid order.** The [producer](../../benchmarks/external/main.c#L20-L46) assigns material `mesh % 10`. Visiting the same bins by material reduced consecutive material runs from 1,000 to 10. Matrix storage and instance placement stayed fixed. Both orders matched the strict images and emitted 1,000 draws, 50,000 instances and one 4,000,000 B upload per frame. Each value below is the median of four continuous run medians in µs. The first strategy alternated within each pair.

| API | Recording, mesh → material | Renderer wall through submission | GPU | Pairs with lower renderer wall |
|---|---:|---:|---:|---:|
| Direct SDL | 84 → 67 | 286 → 278 | 178.7 → 179.1 | 3 of 4 |
| bgfx | 83 → 29 | 556 → 507 | 57.6 → 57.2 | 4 of 4 |

Material order reduced bgfx renderer wall time by **8.7%** using unrounded medians. Completed FPS varied in both directions for each API. This experiment changes draw order only. [Scattering VRX matrices](#grouping-before-recording) also changes packing cost.

**Wraparound coverage.** Frames 1, 106 and 207 all fall in the 1,000-draw part of the asteroid cycle for automatic and consecutive VRX. A separate correctness run checked frames 49, 50, 99, 100, 150 and 199 across eight paths. All 48 readbacks agreed, including the 1,001-draw cases. The [6K.1 runner](vulkan.md#draw-order-and-wraparound) now includes the order comparison and four transition frames.

## Shared checks

[Before](../data/vrx-6i/before.csv) · [After](../data/vrx-6i/after.csv) · [6H](../data/vrx-6h/after.csv) · [M1](../data/vrx-baseline.csv) · [Demo](../data/vrx-6i/demo.log) · [Binding audit](../data/vrx-6i/bindings.csv) · [Audit log](../data/vrx-6i/audit.log.gz)

The unchanged CPU harness uses `-O2` and SDL doubles. All 32 cases preserved input, draws, instances, copies, transfer, T1, T2 and peak bytes against both 6H and the local control. All 22 M1 overlaps preserved inputs, draws, instances and useful bytes. For optimized 100k unique, M1 / 6H / 6I CPU medians were 7.35 / 4.14 / 4.17 ms and sorted took 3.23 / 2.10 / 2.11 ms. M1 replicated uploads and used different setup boundaries. Small writes still cost 49 µs versus M1's 28 µs and 6H's 49 µs. The local before run overlapped dependency compilation and is useful only for counts. No production performance change is claimed.

Recursive Bake, explicit builds and smoke runs of both examples and the Flecs benchmark, all eight warnings-as-errors suites, formatting, shell syntax and Python type checks passed. The GPU smoke matched 480,000 pixels and returned 12 timestamp pairs. The 53 rows from `VRX_REPLAY_AUDIT=1 bash benchmarks/run.sh --gpu-replay DIR` matched the [original binding audit](../data/vrx-6g3a/bindings.csv) byte for byte. Keep the matched and resident cases separate for 6J and repeat these scenes with indirect execution in Milestone 9.
