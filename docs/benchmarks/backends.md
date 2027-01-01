# 6K.4 Integrated comparison and regression coverage

2026-12-19, `15d40fd` plus this change. [Runner and reproduction](../../benchmarks/external/README.md#integrated-controls) · [Raw evidence](../data/vrx-6k4/) · [Contracts](../../vendor/vrx/README.md#backend-selection-and-capabilities)

**Prefer cached coherent staging for native VRX.** On this RTX 5080 the old memory choice made CPU validation of 50k instance records take nearly 18 ms. With cached memory it took 0.22 ms. Both paths still validate the complete table. Keep the current T2 and slice bindings as the maintained control. First index alone is a promising replay optimization for packed unique geometry. The asteroid controls give less consistent end-to-end results.

## Method and coverage

Ryzen 7 7800X3D, GeForce RTX 5080, NVIDIA 620.73.04, Linux 7.3.0-15-generic x86-64, Vulkan 1.4.357, SDL 3.5.0 at `d629eb3bf`. Use the [pinned revisions](../../benchmarks/external/README.md#reproduction) of bgfx, bx, bimg and Flecs and the [seven shader header digests](../data/vrx-6k1/shaders.sha256). [Build](../../benchmarks/external/build.sh) with GCC 15.3, GNU C11, `-O3 -DNDEBUG -DFLECS_NDEBUG -pthread`, release64 bgfx, assertions enabled in the layer and `-O2` for the simulation driver. The renderer uses the explicit frame and backend APIs. Only setup assets and readback helpers are shared with direct Vulkan. No device selection or timing code enters the library.

One process per trial, three slots, one graphics queue, 800 × 600 offscreen, no presentation. Setup covers creation through initial idle, including resident uploads and any worker pool, after scene construction. RSS and live Vulkan allocation sizes are post-drain snapshots before teardown. They can overlap and exclude prior peaks. Preparation builds the grid or runs Flecs update, extraction and projection. Renderer wall includes slot acquisition, packing, recording, compilation, validation, replay and submission where applicable. [Linker probes](../../benchmarks/external/probes.c) time whole operations. Emission is inside compilation, validation and replay inside submission. CPU uses process time. GPU covers command-buffer uploads and rendering, excluding CPU writes.

Every timed run has one cold frame, four more warm frames, 101 continuous and 101 individually drained frames. Completed FPS uses the sum of continuous GPU end-to-end intervals including gaps. Latency runs from renderer entry through device idle. CPU and GPU can overlap. Tables give medians across run medians in µs unless specified. Each linked summary retains nearest-rank P50/P95/P99, cold latency, aggregate CPU, counts and bytes per run. P99 is the second slowest of only 101 frames. Repeats reverse process order. No pooling or significance claims.

| Group | Raw log | Checked summary | Timing runs per case |
|---|---|---|---|
| Modes | [Samples](../data/vrx-6k4/modes/samples.log.gz) | [Audit](../data/vrx-6k4/modes/summary.csv) | Checks only |
| Experiments | [Samples](../data/vrx-6k4/variants/samples.log.gz) | [CSV](../data/vrx-6k4/variants/summary.csv.gz) | Four per counter setting |
| Five paths | [Samples](../data/vrx-6k4/core/samples.log.gz) | [CSV](../data/vrx-6k4/core/summary.csv) | Two |
| Fixed bins | [Samples](../data/vrx-6k4/bins/samples.log.gz) | [CSV](../data/vrx-6k4/bins/summary.csv) | Four per counter setting |
| Scale | [Samples](../data/vrx-6k4/scale/samples.log.gz) | [CSV](../data/vrx-6k4/scale/summary.csv) | Two where supported |
| Threads | [Samples](../data/vrx-6k4/threads/samples.log.gz) | [CSV](../data/vrx-6k4/threads/summary.csv) | Two per load |

Across 880 process cases, 130,968 CPU/GPU pairs and 622 image readbacks passed. Nine capacity notices cover three unsupported points including both timing orders. Of 600 timed runs, 598 matched their placement controls, two had changed placement and none were unknown.

The [layer](../../benchmarks/support/gpu/vrx_gpu_time.c) counts both render-pass and dynamic-rendering starts. It timestamps once per primary command buffer, skipping setup and readback buffers with no passes. This requires one serial primary per rendered frame, without resubmission. The [checker](../../benchmarks/external/integrated.py) pairs CPU and GPU ordinals, verifies draw, instance and transfer totals for each frame and compares VRX T1/T2 sizes. Separate audits check native bindings and T2 CRCs across backends. CRCs detect accidental differences. Images are compared byte for byte with strict VRX SDL, also checking expected colors.

The 207-frame experiment audits include two-pass controls on both backends and snapshots at 1, 106 and 207, plus 49, 50, 99 and 100 on asteroids. Other groups use four-frame work probes with readbacks at 1 and 4, covering slot reuse. Simulation repeats use the corresponding idle audit. Separate four-frame validation runs cover strict SDL and Vulkan paths and experimental variants. The [ID runs](../data/vrx-6k4/ids-results.log) check U16 and U32, raw and logical IDs, arrays and full images in both compile modes on both backends across all four builds. [Negative tests](../../benchmarks/external/test_samples.py) reject missing, duplicate and miscounted multi-pass frames, address or binding changes and each independent 6K.1 flag mutation.

## Five paths

Strict inputs use three dynamic copy regions and one draw per instance. The grids each upload 1,460,000 B. Asteroids upload 4,066,000 B and UI 800,068 B. Each cell gives renderer wall / completed FPS.

| Inputs | Direct SDL | VRX SDL | Direct Vulkan | VRX Vulkan | bgfx Vulkan |
|---|---:|---:|---:|---:|---:|
| 10k repeated | 629 / 1313 | 1051 / 868 | 504 / 1683 | 788 / 1120 | 1149 / 819 |
| 10k unique | 928 / 982 | 1719 / 551 | 689 / 1276 | 1332 / 699 | 1337 / 714 |
| 10k varied materials | 1212 / 759 | 1958 / 484 | 664 / 1317 | 1189 / 776 | 1878 / 508 |
| 50k asteroids | 3156 / 217 | 5347 / 147 | 2575 / 244 | 3892 / 184 | 5650 / 143 |
| 10k UI | 824 / 856 | 1494 / 541 | 633 / 1025 | 1125 / 681 | 1775 / 482 |

The 10k unique control illustrates why these clocks should stay separate. Setup is ms and memory is decimal MB.

| Path | Setup | Prepare | Renderer CPU | GPU P50 / P99 | Drained P50 / P99 | RSS / Vulkan |
|---|---:|---:|---:|---:|---:|---:|
| Direct SDL | 271 | 84 | 930 | 251 / 260 | 1224 / 1404 | 163 / 40 |
| VRX SDL | 265 | 97 | 1724 | 247 / 258 | 1965 / 2279 | 165 / 107 |
| Direct Vulkan | 98 | 93 | 691 | 254 / 264 | 961 / 1056 | 125 / 12 |
| VRX Vulkan | 97 | 97 | 1334 | 229 / 236 | 1559 / 1832 | 133 / 15 |
| bgfx | 106 | 61 | 1338 | 192 / 194 | 1552 / 1685 | 256 / 206 |

The direct paths match geometry, draws, instances and copies. Descriptor strategies differ. Each direct path and VRX SDL bind four sets per draw, VRX Vulkan binds storage once, a uniform per draw and a material per change, bgfx binds one set per draw and uses packed indices. SDL also creates a hidden window. VRX costs roughly 42–79 ns/input over direct SDL and 26–64 ns/input over direct Vulkan here. These include producer, validation and binding differences.

With resident geometry each path transfers 80 B/input in one region. Repeated geometry becomes one draw and VRX wall falls to 67 µs on both backends. Automatic compilation alone with dynamic uploads takes 248 / 262 µs (SDL / Vulkan). Varied materials emit 256 draws. Binning before recording cuts resident VRX wall from 337 / 286 to 154 / 113 µs. Unique and strict painter order keep 10k draws. UI wall stays near 1.52 / 1.14 ms. Asteroid VRX consecutive groups can split at wraparound, emitting 1,001 draws on frames 50–99 of each cycle and 1,000 otherwise. Direct mesh bins always emit 1,000. Use fixed bins and material-ordered direct controls for equal counts. VRX scatters matrices and direct paths scatter indirection records. Preparation alone takes about 1.2–1.4 ms on these resident trials.

## Upload placement

The [memory audit](../../benchmarks/support/gpu/external_audit.h) observes each buffer bind and every frame `vkCmdCopyBuffer` region. Counts and bytes in each flag pair must reconcile with the independent copy totals. The [bucket test](../../benchmarks/external/test_placement.c) includes multiple sizes in one command, repeated pairs and mixed sources and destinations. On this adapter destination flags were 1 (device local). Source flags were 14 (cached coherent host) on SDL, VRX and direct Vulkan, 7 (mapped coherent device local) on bgfx and 6 (uncached coherent host) on pre-change native VRX. These are selected path baselines on this device only.

**Changed placement.** The bgfx 1M repeated case used 6 → 1 for the 80 MB upload. Exclude it from the 7 → 1 series. At the pinned revision, [the scratch limit](https://github.com/bkaradzic/bgfx/blob/480b30456b652d39d5bff0e2cdba07755f3bb910/src/config.h#L599-L613) is 16 MiB per allocation. [Larger uploads](https://github.com/bkaradzic/bgfx/blob/480b30456b652d39d5bff0e2cdba07755f3bb910/src/renderer_vk.cpp#L7057-L7104) use a separate host-visible staging allocation. A match means agreement with the selected path control. Cross-path comparisons can still differ in placement.

On direct Vulkan the [6K.1 staging controls](vulkan.md#staging-placement) reproduced the GPU effect with 4 MB per asteroid frame. Cached, uncached, mapped local and scratch-then-copy local gave GPU 179 / 113 / 45 / 45 µs and renderer wall 304 / 341 / 344 / 427 µs. bgfx used 58 µs GPU. Shader and submission differences remain. Direct paths only write the upload. VRX also reads the instance records during validation.

The [old allocator](../../benchmarks/external/original.patch) picked the first compatible coherent type. [Native allocation](../../vendor/vrx/src/rendering/backend/vulkan/device.c) now prefers cached memory among compatible coherent transfer sources, preserving the original choice when none is cached and reporting allocation errors. The following pairs use slices, the same T2, the same device and the draw counter. Native renderer wall improved in all eight pairs per scene including counter-off. The GPU penalty is real. For workloads with little CPU reading the same policy may cost throughput.

| Native VRX resident | Validation old → new | Renderer old → new | GPU old → new | FPS old → new |
|---|---:|---:|---:|---:|
| 10k unique | 3723 → 258 | 4715 → 1273 | 188 → 201 | 208 → 735 |
| 50k asteroids | 17723 → 217 | 18042 → 496 | 113 → 178 | 52 → 525 |

## Addressing and T2

Compare [first index](../../benchmarks/external/first.patch) and [combined draw](../../benchmarks/external/fused.patch) independently with unchanged slices. Each row gives counter-on medians. Direct rows use recording in the replay column. T2 bytes are per frame. The asteroid median has 1,000 draws. Every 1,001-draw frame also saved exactly four bytes per indexed draw with the combined encoding.

| Scene and path | Variant | T2 B | Emit | Validate | Replay | Wall | GPU | FPS |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| Unique VRX SDL | slices | 680140 | 117 | 257 | 978 | 1642 | 215 | 579 |
| | first | 680140 | 116 | 259 | 844 | 1508 | 203 | 628 |
| | combined | 640140 | 114 | 248 | 943 | 1593 | 215 | 589 |
| Unique direct SDL | slices → first | — | — | — | 882 → 752 | 914 → 784 | 214 → 203 | 1011 → 1152 |
| Unique VRX Vulkan | slices | 680140 | 116 | 258 | 605 | 1273 | 201 | 735 |
| | first | 680140 | 116 | 256 | 502 | 1161 | 186 | 805 |
| | combined | 640140 | 113 | 246 | 584 | 1225 | 201 | 765 |
| Unique direct Vulkan | slices → first | — | — | — | 646 → 561 | 681 → 596 | 217 → 202 | 1298 → 1472 |
| Asteroids VRX SDL | slices | 68356 | 12 | 192 | 92 | 471 | 180 | 549 |
| | first | 68356 | 12 | 201 | 86 | 484 | 180 | 535 |
| | combined | 64356 | 12 | 206 | 102 | 516 | 180 | 522 |
| Asteroids direct SDL | slices → first | — | — | — | 130 → 111 | 344 → 317 | 180 → 180 | 579 → 593 |
| Asteroids VRX Vulkan | slices | 68356 | 12 | 217 | 72 | 496 | 178 | 525 |
| | first | 68356 | 12 | 228 | 59 | 495 | 177 | 526 |
| | combined | 64356 | 12 | 227 | 68 | 500 | 178 | 523 |
| Asteroids direct Vulkan | slices → first | — | — | — | 90 → 76 | 308 → 285 | 180 → 180 | 599 → 612 |

**First index belongs in replay.** For the 10k resident meshes every audited draw selected byte offsets `60 × mesh` and `6 × mesh` in the expected buffers. Binding at zero and deriving the first element from the validated offset and width dropped index binds from 10,000 to one. Vertex binds stayed at 10,000 and vertex and instance offsets stayed zero. Both direct controls agreed. All four paths improved wall in 4/4 pairs with and 4/4 without draw counting. Median paired VRX replay savings with / without counting were 134 / 137 µs SDL and 104 / 106 µs Vulkan. No extra T2 operand is needed.

**Retain the shared stream.** Combining the 8 B instance-base push and 12 B indexed draw into a 16 B draw with distinct layout opcodes kept native binding counts unchanged and improved unique wall in all eight pairs per backend. On asteroids the native replay improvement with first index held in 8/8 but wall improved in only 3/8. Combined SDL wall improved in 2/8. The unchanged SDL path in the old allocator binary also lost 6/8 against the control, with movement in preparation and validation. Comparing just these binaries cannot isolate small changes in compiler code layout or system load. Keep the [other T2 decisions](contracts.md#private-t2-decisions). Base vertex can change shader IDs, sampler deltas carry range information and native descriptor reuse already works with both explicit storage binds.

**Fixed-bin repeat.** With 1,000 draws on every frame, material-ordered direct SDL / Vulkan wall was 325 / 305 µs. First index reduced replay in 7/8 SDL and 8/8 Vulkan pairs. Wall improved in only 4/8 on each. Combined SDL wall lost all four counter-on pairs and two counter-off pairs. Median paired deltas were +38 / +16 µs wall, +2 / +3 µs replay, +20 / +11 µs validation and +55 / +47 µs outside the renderer in preparation. Native combined wall improved in 5/8. Fixing draw counts did not remove the variability. [Follow up](../../TODO.md#follow-ups-from-6k) before changing either default.

## Scaling

Every resident point uses the same visible inputs, exact instance count and strict reference image at that size. The 1k, 10k and 100k grids use 40 × 25, 125 × 80 and 400 × 250 cells. At 1M the last grid repeats ten times. All triangles are submitted and the last layer determines the expected center colors. This deliberately adds overdraw. The full-image check alone cannot prove the hidden layers. Native counters and the separate unique address audit cover those draws.

Repeated geometry emits one draw. Mixed uses 20% distinct meshes followed by one shared run. Unique draws once per input. The first and last allocate one packed mesh per input to preserve the original setup control even when only mesh zero is used. Mixed allocates one per distinct mesh. Vertex and local index arrays use 60 and 6 B/mesh, rounding the index array to four bytes. Frame staging and storage require 80 B/input per slot. The VRX encoder has capacity for every input and the upload log for that count plus three.

The pinned bgfx build reports a 65,535 draw limit. It declined 100k unique, 1M mixed and 1M unique before drawing. The log preserves each notice for the probe and both orders. No reduction of useful work or extrapolation fills those points.

One contributor to investigate at 1M is SDL resource tracking. At [the installed SDL revision](https://github.com/libsdl-org/SDL/blob/d629eb3bf093bc71c3d88e1f680b6bbacb33e0a0/src/gpu/vulkan/SDL_gpu_vulkan.c#L2444-L2475) both geometry binds search the command buffer's used buffers backward. [Uniform buffers](https://github.com/libsdl-org/SDL/blob/d629eb3bf093bc71c3d88e1f680b6bbacb33e0a0/src/gpu/vulkan/SDL_gpu_vulkan.c#L2574-L2596) join that list. With 447 draws per 32 KiB page on this adapter, two slice binds per draw encounter approximately `2 × sum(floor(draw / 447))` additional entries as pages accumulate, about 22 million at 100k and 2.24 billion at 1M. This is a source-based estimate. The layer counts native binds, and cannot attribute elapsed time to those searches or explain GPU clock changes.

At 1M unique, direct SDL renderer wall was 594.0 / 594.1 ms in the two orders and VRX SDL was 667.5 / 668.0 ms. Direct Vulkan was 109.6 / 109.2 ms and VRX Vulkan 143.7 / 144.1 ms. The GPU result is much less stable. VRX SDL continuous GPU P50 was 21.0 / 59.0 ms with 43 / 58 of 101 samples above 40 ms. Direct SDL also had 43 / 36 such frames, compared with 4 / 2 on native VRX and 2 / 2 on direct Vulkan. No fixed clocks or thread pinning. Recheck with clock telemetry before attributing the long GPU intervals to a particular command sequence.

| Inputs | Repeated wall SDL / Vulkan | Mixed wall SDL / Vulkan | Unique wall SDL / Vulkan |
|---|---:|---:|---:|
| 1k | 12 / 11 | 41 / 35 | 158 / 127 |
| 10k | 67 / 68 | 366 / 302 | 1620 / 1301 |
| 100k | 600 / 602 | 3831 / 3140 | 20449 / 12378 |
| 1M | 9852 / 9743 | 65112 / 36584 | 667741 / 143915 |

These are VRX renderer times. With one draw, preparation overtook wall at 10k and 100k. At 1M packing alone took 4.1–4.2 ms and validation 3.5 ms versus 6.4 ms preparation and 2.2 ms GPU. Mixed and unique replay led individual VRX stages throughout. At 1M unique, recording took about 13 ms and compilation 30 ms per backend, against 592 / 69 ms replay. RSS reached 2,439 / 2,285 MB with 895 / 742 MB in Vulkan allocations. The changed-placement bgfx 1M repeated trial measured 38.1 ms wall and 2.5 ms GPU. No VRX or direct allocation failed in the sweep.

## Thread budgets

Both VRX paths record 50k strict single-instance draws with dynamic geometry, then compile using the same pool when one is present. The coordinator dispatches and joins contiguous ranges. One application thread runs inline, two add one worker, five add four. bgfx uses the same allocations for encoder workers, or spends one of those extra threads on its render thread. A two-thread asynchronous trial therefore records on the coordinator. Driver and OS threads are outside these budgets. Concurrent bgfx encoders may interleave nonoverlapping opaque objects. The audit checks the total and images and allows changed vertex bind counts on split asteroid spans. UI never uses this policy.

The asynchronous wall clock stops at frame handoff. A flush handoff and device idle drain outstanding work at the continuous boundary and on each isolated observation. VRX waits time fence calls. bgfx wait uses its reported render semaphore wait, which can lag the originating submission. A zero inline bgfx wait means no separate queue measurement. Aggregate CPU per frame is continuous process CPU divided by 101 including preparation, any concurrent work and the final drain. The previous warm submission can overlap the start.

With competition, a separate [eight-thread simulation](../../benchmarks/support/simulation/vrx_simulation.c) updates 100k transforms continuously after 100 warm ticks, checking the final world on shutdown. Count complete ticks inside the renderer's monotonic continuous window only. Simulation CPU is separate. The [first](../data/vrx-6k4/alone-1.csv.gz) and [second](../data/vrx-6k4/alone-2.csv.gz) standalone controls span two seconds from launch each including startup, with only warmed ticks logged. The two runs had 27,063 / 27,436 ticks with P50 84 / 84, P95 90 / 89 and P99 104 / 104 µs.

Each row compares the inline and five-thread budgets. FPS and tick P99 use medians of both orders. CPU is ms/frame. The busy windows contain 6,385–15,912 complete ticks per trial.

| Scene and path | Idle FPS | Idle CPU | Busy FPS | Busy CPU | Tick P99 µs |
|---|---:|---:|---:|---:|---:|
| Unique VRX SDL | 101 → 112 | 9.92 → 10.88 | 98 → 93 | 10.25 → 12.76 | 149 → 159 |
| Unique VRX Vulkan | 136 → 159 | 7.41 → 8.24 | 135 → 145 | 7.44 → 8.91 | 160 → 176 |
| Unique bgfx, inline render | 148 → 124 | 6.76 → 15.19 | 144 → 115 | 6.97 → 15.60 | 106 → 106 |
| Asteroids VRX SDL | 146 → 161 | 6.88 → 7.59 | 129 → 139 | 7.77 → 8.73 | 155 → 162 |
| Asteroids VRX Vulkan | 179 → 203 | 5.59 → 6.33 | 164 → 180 | 6.11 → 7.08 | 161 → 171 |
| Asteroids bgfx, inline render | 141 → 106 | 7.12 → 17.06 | 131 → 98 | 7.68 → 17.23 | 103 → 118 |

For idle unique VRX SDL / Vulkan, four workers cut recording from 656 / 658 to 240 / 246 µs and compilation from 1347 / 1339 to 793 / 836 µs. Median fence calls cost at most 3 µs across these VRX policies. One extra worker offered no consistent throughput benefit. At two threads, asynchronous bgfx spent 10.1 / 8.3 ms waiting on unique / asteroids and completed 83 / 88 FPS idle. At five threads it waited 9.2 / 7.9 ms and completed 80 / 82 FPS. Even synchronous encoder recording rose from 1.18 to 2.46 ms on unique. On asteroids the split encoders also changed vertex binding runs and GPU time rose from 625 to 844 µs. Keep bgfx inline for these workloads.

Prefer four VRX workers when maximizing idle throughput at 50k draws. Under contention, the same policy helped both native workloads and SDL asteroids in both orders. With busy SDL unique, the paired results went from 95.7 to 97.1 FPS and 99.6 to 89.7 FPS. Prefer inline there and when CPU or simulation tails matter. This comparison does not imply a general pool size for grouped or smaller frames.

## Shared checks and CPU regression

Use the [6K.3 build and smoke commands](native-execution.md#reproduction-and-limits) and [external instructions](../../benchmarks/external/README.md#integrated-controls). Recursive Bake, explicit Flecs benchmark and both example builds passed. [Library tests](../data/vrx-6k4/tests.log) include the portable backend, CPU suites, GPU images, shader IDs, sampler deltas, slot and presentation lifetime, failure injection and the [memory type selection test](../../vendor/vrx/tests/vulkan.c). [Triangle SDL](../data/vrx-6k4/triangle-sdl.log), [triangle Vulkan](../data/vrx-6k4/triangle-vulkan.log), [Flecs SDL](../data/vrx-6k4/flecs_instancing-sdl.log) and [Flecs Vulkan](../data/vrx-6k4/flecs_instancing-vulkan.log) ran 12 frames each. No validation errors were reported. The [smoke run](../data/vrx-6k4/demo.log) matched 480,000 pixels and produced 12 GPU samples with a 9.14 µs median. This verifies execution only.

Formatting, shell syntax, warnings as errors, installed headers and example checks with Clang 19, benchmark caller syntax, strict mypy by benchmark directory, ten Python tests, SPIR-V validation, Doxygen and reproducing every linked 6I, 6J, 6K.1 and integrated summary passed. No public type, module boundary or execution diagram changed.

Run `bash benchmarks/run.sh` at each revision for the [standard CPU boundary](../benchmarks.md#sources-and-measurement-boundaries). GCC `-O2`, SDL doubles, begin through compilation, one warm-up then the median of five trials or 101 for pairs. Replay, GPU execution and the native staging choice are outside this harness. All 32 [before](../data/vrx-6k4/before.csv), [after](../data/vrx-6k4/after.csv) and [6K.3](../data/vrx-6k3/after.csv) rows agree on input, draw, batch, instance, binding, request and copy counts and on useful, transferred, peak, T1 and T2 bytes. Median row CPU change was −0.04% against 6K.3. Discard the apparent 25% reduction against the local before run for timing purposes because dependency compilation overlapped it.

All 22 shared [M1](../data/vrx-baseline.csv) rows preserved inputs, draws, instances and useful bytes at one third the transfer volume for nonempty rows. Optimized 100k unique took 7.35 / 4.15 / 4.23 ms on M1 / 6K.3 / 6K.4. Empty optimized took 160 / 611 / 612 ns. M1 omitted backend begin and later ownership and validation work. Optimized painter rose from 54.4 to 61.0 µs against 6K.3. A clean repeat of the standard CPU binaries in [old](../data/vrx-6k4/old-1.csv), [new](../data/vrx-6k4/new-1.csv), [new](../data/vrx-6k4/new-2.csv), [old](../data/vrx-6k4/old-2.csv) order gave 56.3 / 50.1 / 47.6 / 47.4 µs. The binaries compared byte for byte equal. Median row changes were +1.2% and −1.7% in opposite orders. No row regressed by over 5% in both. These short trials do not establish tail behavior.
