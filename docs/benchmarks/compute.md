# 7E. Compute and synchronization

2026-12-20 on `e1d8961` plus the 7E changes. [Contract](../../vendor/vrx/README.md#compute-and-synchronization) · [Operation order](../architecture.md#scheduled-buffer-transfers) · [Benchmark index](../benchmarks.md)

## Scheduled execution checks

A count of preceding render passes gives the same position to both copies in a copy → dispatch → copy sequence. Joining those transfers changes the value the shader reads. VRX now freezes one entry per live operation, including render identity and the unmerged transfer ranges. The compiler and submission validator walk this sequence separately. Entry uploads keep their existing log. On x86-64 each frozen operation occupies 96 B, a T2 dispatch takes 88 B and a graph pass begin takes 36 B including its ID. Explicit pass begins remain 32 B.

The [adjacent updates](../../vendor/vrx/tests/support/compute.h) start from four words, `1, 2, 3, 4`. Two copies replace the middle words with 20 and 30. A shader consumes the intermediate version and writes to another buffer. A third copy saves the result. Both compiler modes on SDL GPU and native Vulkan must produce these [readbacks](../../vendor/vrx/tests/support/compute_images.h) with three device copies, one dispatch and zero render passes.

| Buffer | Expected words | What it checks |
|---|---|---|
| Updated input | 1, 20, 30, 4 | Both writes and untouched ends |
| Shader output | 7, 8, 20, 3 | New first word and old second word at a different offset |
| Export | 11, 20, 3, 14 | A later copy observes the shader write |

The graphics fixture forces consecutive dispatches to overwrite the same temporary buffer, first with zeros and then with two matrices. Another dispatch reads those matrices into frame storage. A draw must see both before the fourth dispatch clears the 128 bytes. The test checks all 4,096 pixels and the final zeros. It releases the inputs and pipeline between two compilations of the sealed recording. The [7D checks](scheduled-copies.md#scheduled-execution-checks) still verify the two possible intermediate images, untouched bytes, device copy counts, same-buffer hazards and copy-only fences.

The [CPU tests](../../vendor/vrx/tests/compute.c) reject incompatible queue and pipeline limits, conflicting or specialized workgroup sizes, invalid group counts, stale identities, unsupported usages and invalid ranges. They alter every four-byte word of the dispatch, move the following copy ahead of it and remove the dispatch. Each invalid list fails while mapped. A replacement pipeline can reuse the compact slot while a failed fence wait retains the submitted generation. The [render checks](../../vendor/vrx/tests/integration.c) also swap groups with identical attachment actions and draw counts.

The [indirect fixture](../../vendor/vrx/tests/graph.c) shuffles work, versions and passes 128 times. The fetch covering bytes [12, 36) needs both producers of a 64-byte buffer. A write to [16, 24) must follow that fetch and the first producer. A second fetch at [40, 56) needs only the second producer and can run after the overwrite. All five dependency pairs and the schedule are checked. Native indirect execution belongs to [Milestone 9](../../TODO.md#9-add-gpu-driven-rendering-incrementally).

## Submission outcomes

The [window fixture](../../vendor/vrx/tests/support/compute_window.h) wraps only acquisition, returning a null SDL image or Vulkan out-of-date result. Each mode on each backend runs two cycles of the sequence below, starting with export 17 and counter 31. Copy and increment are independent of presentation. Readback follows each attempt.

| Frame | Acquisition | Result | Export and counter after first cycle step | After second cycle step |
|---|---|---|---|---|
| Presentation unavailable | Forced missing | Skipped, false | 17, 31 | 94, 33 |
| Presentation available | Real image | Submitted | 92, 32 | 96, 34 |
| Compute only | Bypassed | Submitted | 92, 33 | 96, 35 |
| Copy only | Bypassed | Submitted | 94, 33 | 98, 35 |

A skip drops all recording pins, submits an empty command buffer and advances the slot. The next use must complete its fence. Submitted compute retains one pipeline reference through that fence. The explicit frame API preserves its previous successful skip convention. Both APIs expose the outcome. A fully culled graph still has no submission or slot rotation.

These tests exercise one queue. SDL uses separate passes without cycling. Vulkan waits for readers before replacement and makes transfer and shader writes visible to later consumers. The conservative barriers can order unrelated work. There is no second queue contract, ownership transfer or measured overlap here, so asynchronous compute remains deferred. Shader declarations and the guarantee of writing the declared bytes belong to the application. The fixtures measure correctness. [7F](../../TODO-DONE.md#7f-integrated-verification) will measure graph cost.

## Explicit frame controls

[Fresh 7D control](../data/vrx-7e/before.csv) · [First run](../data/vrx-7e/after.csv) · [Repeat](../data/vrx-7e/repeat.csv) · [Archived 7D](../data/vrx-7d/repeat.csv) · [M1](../data/vrx-baseline.csv)

The [standard suite](../../benchmarks/README.md#cpu-baseline) uses GCC 15.3, GNU C11, `-O2` and SDL doubles. Elapsed time spans frame begin through compile, including thread startup and join. Replay and cancellation follow the timer. Each row selects the median trial of five after warm-up, or 101 trials for two draws. M1 omitted part of begin and replicated uploads. See [measurement boundaries](../benchmarks.md#sources-and-measurement-boundaries).

| Optimized elapsed µs | M1 | 7D | Fresh control | 7E | Repeat |
|---|---:|---:|---:|---:|---:|
| Identical 100k, one worker | 3243.4 | 2133.9 | 2182.4 | 2094.2 | 2119.5 |
| Identical 100k, four workers | 3832.9 | 1270.7 | 1278.3 | 1285.4 | 1276.5 |
| Unique 100k | 7354.5 | 4056.0 | 4147.6 | 4140.3 | 4148.6 |
| 256 materials, 100k | 3996.5 | 2261.9 | 2321.8 | 2283.5 | 2257.7 |
| Transparent 64, four workers | 54.1 | 50.8 | 59.3 | 53.7 | 50.3 |
| 8192 five-byte uploads | 27.7 | 52.0 | 52.3 | 51.5 | 64.9 |

All 32 cases preserved draws, batches, instances, bindings, requests, transfers, T1, T2 and measured peak bytes against both 7D controls. The median of per-case elapsed ratios was 1.002 / 1.007 against the fresh control, 1.016 / 1.009 against archived 7D and 0.640 / 0.643 across the 22 shared M1 cases. The repeat recorded and compiled 100k unique draws in 1.335 and 2.811 ms, including 718 µs validation. Each input used 80 B T1 and each output about 68 B T2. One 8 MB transfer covered 100,001 requests at 29,725,252 B peak. Identical inputs combined into one draw. Four workers recorded them in 450 µs against 1,373 µs with one.

### Paired controls

The [base](../data/vrx-7e/final-1.csv), [candidate](../data/vrx-7e/final-2.csv), [candidate](../data/vrx-7e/final-3.csv) and [base](../data/vrx-7e/final-4.csv) processes gave median candidate/control ratios of 1.014 and 0.996 across all cases. For 8,192 small optimized uploads they took 52.7, 52.6, 53.2 and 56.8 µs including planning at 11.4–11.8 µs. All combined 40,960 useful bytes into one 65,536 B transfer. The four-worker transparent reference took 56.2, 78.6, 64.4 and 53.0 µs. Its [synchronization interval](../../vendor/vrx/tests/support/replay.h) alone took 51.1, 73.1, 60.2 and 48.8 µs. That field subtracts the longest worker recording time from the elapsed launch and join interval. It includes thread creation and scheduling.

A [16-process recheck](../data/vrx-7e/recheck.csv.gz) alternated the same binaries after GPU timing. Each workload retained its work and storage counters. The median of the 32 candidate/base ratios of process medians was 0.997. The four-worker transparent reference took 57.8 µs on 7D and 59.8 µs on 7E, with overlapping ranges of 55.6–62.1 and 54.8–72.5 µs. Its compile medians were 3.15 and 3.12 µs. Small optimized uploads took 54.4 and 53.3 µs. The large initial slowdowns did not repeat consistently. Keep the [persistent worker and allocator checks](../../TODO.md#84-upload-placement-and-staging-budgets) open. These process medians cannot isolate small implementation costs or estimate frame-time tails.

### GPU smoke checks

The [first demo](../data/vrx-7e/after.log) and [repeat](../data/vrx-7e/repeat.log) matched all 480,000 pixels. Each of the next twelve presentation frames transferred 148 B in three regions. The SDL Vulkan Bake debug GPU command-buffer medians were 9.168 / 8.800 µs against [7D](scheduled-copies.md#gpu-smoke-checks) at 9.200 µs and [M1](early.md#1-establish-correctness-and-performance-baselines) at 10.048 µs. CPU medians including waits were 15.978 / 16.348 ms. Presentation pacing and startup limit the comparison.

## Five-path comparison

The [permanent controls](../../benchmarks/external/README.md#integrated-controls) use explicit frames. Linux x86-64, Ryzen 7 7800X3D, RTX 5080, NVIDIA 620.73.04, Vulkan 1.4.357, SDL 3.5.0. [Pinned dependencies](../../benchmarks/external/README.md#reproduction) were bgfx `480b30456`, bx `7aa5c5952`, bimg `8ac8ecf85` and Flecs `fa6554710`. Both graphics builds reproduced the [7D shader digests](../data/vrx-7e/shaders.sha256). The [build script](../../benchmarks/external/build.sh) uses GCC 15.3 with GNU C11, `-O3 -DNDEBUG -DFLECS_NDEBUG -pthread` and release64 bgfx.

The [protocol](backends.md) uses three slots, an 800 × 600 offscreen target, one queue and a fresh process for each trial. One cold frame and four warm-ups precede 101 continuous and 101 individually drained frames. The second sweep reverses order. Renderer wall time starts after preparation and ends at submission, including slot waits. GPU timestamps include uploads and rendering. FPS includes gaps. Drained latency ends at idle. The summaries retain setup, RSS, Vulkan memory, process CPU, waits, bindings and P50/P95/P99. Each P99 is the second slowest observation. Image checks, validation and native counter audits run separately.

The [first build](../data/vrx-7e/initial/) ran all four groups before the final graph pass ID, descriptor range and shader size checks. Some low-priority builds and tests overlapped this sweep. The final build repeated the thread, encoding and core groups in that order. No draw or placement policy changed.

### Core and encoding controls

[Core](../data/vrx-7e/core/summary.csv) · [Core samples](../data/vrx-7e/core/samples.log.gz) · [Encoding audits](../data/vrx-7e/modes/summary.csv) · [Audit samples](../data/vrx-7e/modes/samples.log.gz) · [7D](../data/vrx-7d/core/summary.csv)

All seven retained group summaries regenerated byte for byte. Both builds matched reference placement in all 142 core timing cases and 26 encoding audits. Draw counts, bindings, T1, T2, measured peak, regions and bytes matched 7D. The SDL and VRX paths used memory flags 14 → 1, bgfx used 7 → 1 and direct Vulkan included the 14, 6 and 7 source controls. The summaries give the complete breakdown per trial.

Renderer wall time in µs for matched / resident work, median of both run orders on the final build with ordinary slice bindings. Inputs are 10k except for 50k asteroids.

| Scene | VRX SDL | Direct SDL | VRX Vulkan | Direct Vulkan | bgfx |
|---|---:|---:|---:|---:|---:|
| Repeated | 1011 / 43 | 628 / 26 | 763 / 43 | 512 / 25 | 1129 / 56 |
| Unique | 1692 / 1620 | 940 / 931 | 1284 / 1236 | 683 / 668 | 1327 / 1309 |
| Materials | 1895 / 310 | 1226 / 102 | 1155 / 267 | 650 / 53 | 1867 / 169 |
| Asteroids | 5172 / 370 | 3094 / 369 | 3769 / 338 | 2494 / 329 | 5638 / 552 |
| Strict UI | 1482 / 1457 | 813 / 847 | 1127 / 1099 | 638 / 667 | 1761 / 1761 |

In the first order on VRX Vulkan, producer-binned materials took 85 µs against 272 µs for ordinary resident grouping, both at 256 draws and 800 kB. Fixed asteroid bins took 347 µs against 317 µs for consecutive runs, both at 1,000 median draws and 4 MB. The summaries include automatic grouping with dynamic geometry and strict UI ordering.

Median per-case renderer wall ratios against 7D were 1.002 on VRX SDL and 0.992 on VRX Vulkan. The corresponding GPU ratios were 0.999 and 1.000. Wall ratios against the initial build were 1.002 and 0.997. No small timing difference determined a command encoding or backend policy.

### Thread budgets

[Summary](../data/vrx-7e/threads/summary.csv) · [Samples](../data/vrx-7e/threads/samples.log.gz) · [First run](../data/vrx-7e/initial/threads/summary.csv) · [7D](../data/vrx-7d/threads/summary.csv)

All 88 timed rows at 50k inputs matched the reference placement. The table gives completed FPS in forward / reverse order with eight competing simulation threads. Five threads means four workers and a coordinator. The separate bgfx render-thread test counts three encoders, one coordinator and one renderer.

| Path | Unique, inline | Unique, five | Asteroids, inline | Asteroids, five |
|---|---:|---:|---:|---:|
| VRX SDL | 101.6 / 100.9 | 103.7 / 99.2 | 144.6 / 140.8 | 140.7 / 147.4 |
| VRX Vulkan | 138.1 / 139.4 | 145.7 / 159.2 | 182.6 / 171.7 | 181.7 / 183.7 |
| bgfx | 147.4 / 146.6 | 111.8 / 114.3 | 126.2 / 119.9 | 99.2 / 96.4 |

Without competing simulation, four workers improved VRX throughput on both backends in both orders. Under contention the outcome varied. The first native VRX five-thread asteroid comparison gave 191.5 / 138.4 FPS. The isolated repeat gave 181.7 / 183.7. Its first order raised median process CPU from 3.79 ms inline to 5.10 ms with four workers while simulation P99 moved from 177 to 164 µs. Keep inline execution available for small CPU budgets. The dedicated bgfx render thread reached 75.1 / 76.3 FPS with median waits of 8.81 / 8.78 ms. As at 7D, multi-encoder bgfx asteroid vertex binding counts varied with encoder order.

### Scaling

[Summary](../data/vrx-7e/scale/summary.csv) · [Samples](../data/vrx-7e/scale/samples.log.gz) · [7D](../data/vrx-7d/scale/summary.csv)

Median of both renderer wall medians in µs for VRX SDL / VRX Vulkan. The [resident grids](backends.md#scaling) keep visible inputs and overdraw equal across APIs at each size. At 1M the grid repeats ten times. The last layer supplies the visible centers. The native count and unique-address audits cover hidden draws too.

| Inputs | Repeated | Mixed | Unique |
|---|---:|---:|---:|
| 1k | 9.5 / 9.5 | 38.7 / 32.9 | 155 / 124 |
| 10k | 44.8 / 42.9 | 335 / 272 | 1,593 / 1,222 |
| 100k | 351 / 351 | 3,559 / 2,718 | 20,136 / 11,924 |
| 1M | 7,276 / 7,327 | 62,109 / 33,987 | 663,639 / 139,220 |

Both direct and VRX paths completed all sizes. The pinned bgfx draw limit excludes 100k unique, 1M mixed and 1M unique. Of 114 timed rows, 112 matched the reference placement. The two repeated 1M bgfx uploads used flags 6 → 1 for 80 MB. Keep these separate from 7 → 1. The full breakdown, work and storage counters agree with 7D. Across corresponding VRX cases, median wall ratios against 7D were 1.001 on SDL and 1.005 on Vulkan.

For 1M repeated inputs, preparation took about 6 ms and packing 4.1 ms. Replay led the mixed and unique workloads. At 1M unique, VRX recorded in 13–14 ms, compiled in about 30 ms and replayed in 590–592 ms on SDL or 67–68 ms on Vulkan. Direct SDL wall was 597 / 593 ms and direct Vulkan 110 / 109 ms. See [7D's separate SDL tracking probe](scheduled-copies.md#scaling-and-sdl-tracking). VRX SDL GPU P50 varied from 58.73 to 20.91 ms between orders, with P99 of 148 / 152 ms. Native VRX P50 was 19.43 / 19.27 ms. The sweep lacks per-frame clocks and cannot explain the GPU variation. Small wall differences do not establish a speedup.

## Reproduction

Run the [shared checks](../../TODO.md#implementation-and-verification-checklist) from the repository root. Capture `bash benchmarks/run.sh` before editing. Follow the [paired CPU commands](compiler-integration.md#reproduction) with `e1d8961` as the base, retaining all four outputs in process order. For the additional CPU check, run those same two binaries in the order base, final, final, base, final, base, base, final twice. Prefix each CSV row with its process number and program, keeping one header. Run `bash benchmarks/run.sh --gpu` twice on the final tree.

```bash
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
for app in triangle flecs_instancing; do
    bake run "examples/$app" -- --frames 12
    bake run "examples/$app" -- --vulkan --frames 12
done
bash vendor/vrx/tests/run.sh --gpu
for driver in nvidia radeon; do
    VK_DRIVER_FILES="/usr/share/vulkan/icd.d/${driver}_icd.json" bash vendor/vrx/tests/run.sh --placement
done
```

Prepare the [pinned checkouts](../../benchmarks/external/README.md#reproduction) under `$deps`. Use a fresh output directory for each build. The second invocation of the checker rebuilds each summary from its compressed sample log.

```bash
out=$(mktemp -d)
BGFX_DIR="$deps/bgfx" bash benchmarks/external/build.sh "$out/build" --vulkan
bash benchmarks/external/ids.sh "$out/build"
for group in core modes threads scale; do
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" "$out/build"
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" > "$out/$group-checked.csv"
    gzip -cdf "$out/$group"/summary.csv* | cmp - "$out/$group-checked.csv"
done
```

For the test module digests, compile each GLSL variant with the same defines used by the suite. Check the resulting binary before comparing its digest.

```bash
for shader in 'buffer.comp' 'buffer.comp -DINCREMENT' 'ids.vert' 'ids.vert -DARRAY' 'ids.frag' 'ids.frag -DPLAIN'; do
    glslc vendor/vrx/tests/$shader -o "$out/$shader.spv"
    spirv-val "$out/$shader.spv"
done
(cd "$out" && sha256sum *.spv)
```

## Verification

The [full suite](../data/vrx-7e/gpu.log) passed with warnings as errors, synchronization validation, both compiler modes, the forced acquisition cases and Vulkan lifetime and recovery checks. Offscreen validation covered all eight placements on the [RTX 5080](../data/vrx-7e/nvidia.log) and [integrated Radeon](../data/vrx-7e/radeon.log). The window cases also passed on software Vulkan under Xvfb. [Sanitizers](../data/vrx-7e/sanitizers.log) covered all 15 CPU suites with address, undefined behavior and leak detection.

The [four encoding builds](../data/vrx-7e/ids.log) passed the offscreen checks. The library, recursive projects, examples and Flecs benchmark rebuilt with Bake. Both examples completed 12 frames on each backend. Installed header comparisons, installed-library logical and graph tests, Clang 19 module, example and benchmark caller checks, formatting, shell syntax, strict mypy 2.5.0, 14 Python tests, placement bucket checks, SPIR-V validation, Doxygen and all 11 Mermaid renders passed. Clang static analysis of dispatch, command validation, scheduling, copy planning and emission reported no diagnostics.

## Archived sweeps

The local archive `~/Documents/VRX-archives/sweeps-068bca6.tar` has SHA-256
`e535716a14ab1aa50a9b74493300610263db04eedfee51076529418ec5544aa4`. The
[restore procedure](contention.md#archived-sweeps) also works from Git history.
Use the original `docs/vrx-7e/initial/` paths inside the restored tree
for the superseded core, modes and threads sample logs. The summaries and
final runs remain [in the checkout](../data/vrx-7e/).
