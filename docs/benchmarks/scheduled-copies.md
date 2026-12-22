# 7D. Scheduled copies

2026-12-20 on `350db6a` plus the 7D changes. [Contract](../../vendor/vrx/README.md#scheduled-copies) · [Upload path](../architecture.md#current-upload-path) · [Benchmark index](../benchmarks.md)

## Scheduled execution checks

A transfer's position matters when a reader needs the old value of a neighboring range. The [GPU fixture](../../vendor/vrx/tests/support/copy_images.h) uses two adjacent 64-byte writes into a 256-byte transform reservation. The first makes the left instance valid, the second makes the right one invalid. A third write changes four bytes at offset 240. The gap from 192 to 240 and both ends of the allocation keep their original bytes.

| Version read by the draw | Left / right triangle | Reference transfers | Optimized transfers |
|---|---|---:|---:|
| After the first write | Yellow / yellow | 7 uploads + 3 device copies | 3 uploads + 3 device copies |
| After both adjacent writes | Yellow / red | 7 uploads + 3 device copies | 3 uploads + 2 device copies |

Both cases check all 4,096 pixels against the explicit image and clear color, then require the same final 256 bytes. There are ten logical requests and 582 useful bytes per case. The only extra transfer bytes are the two zeros owned by the initial index upload. The two adjacent writes merge only when both can precede the draw. Publishing the second update directly from the CPU before submission would destroy the intermediate image. Only the entry log can use direct writes.

A copy-only graph copies four words, preserves 202 in a separate buffer and overwrites that word with 404. Readback requires `101, 404, 303, 404` and the saved 202. This covers transfer reads after writes, writes after reads and successive writes. Two disjoint moves within one buffer must remain separate because their combined ranges would overlap. The second reads the first result and produces `101, 101, 101, 404`. A graph with no live work emits zero command bytes and leaves the slot unchanged.

The [submission tests](../../vendor/vrx/tests/copies.c) compare reverse job dispatch with inline encoding. They reject changed ranges and handles, reordered or omitted copies, a changed clear, a missing draw, padding, stale generations and oversized exports. Releasing both buffers after compilation preserves them through recompilation and a failed fence wait. The successful wait retires both. A copy-only submission succeeds with target acquisition set to fail.

The [graph tests](../../vendor/vrx/tests/graph.c) select the exact producers of inherited gaps and remove a fully replaced seed. An independent word-by-word model checks the intermediate value, final state and exact live writers across all 648 combinations of three range updates and one intervening single-word read on a three-word buffer. The [allocator tests](../../vendor/vrx/tests/coalesce.c) claim two independent reservations with gaps at either end, both or neither. Both modes reproduce the same destination including sentinels. Only the final allocator claim can replace a per-request scan. Summing all bytes after sealing cannot prove address continuity.

## Explicit frame controls

[Fresh control](../data/vrx-7d/before.csv) · [First run](../data/vrx-7d/after.csv) · [Repeat](../data/vrx-7d/repeat.csv) · [7C](../data/vrx-7c/repeat.csv) · [Milestone 1](../data/vrx-baseline.csv)

The [standard CPU suite](../../benchmarks/README.md#cpu-baseline) uses GCC 15.3, GNU C11, `-O2` and SDL doubles. Elapsed time covers frame begin through compile with thread startup and join. Replay and cancellation follow the timer. Each row is the median trial of five after warm-up, or 101 trials for two draws. These explicit workloads skip graph construction. M1 excluded parts of begin and replicated uploads. See the [measurement boundaries](../benchmarks.md#sources-and-measurement-boundaries).

| Optimized elapsed µs | M1 | 7C | Fresh control | 7D | Repeat |
|---|---:|---:|---:|---:|---:|
| Identical 100k, one worker | 3243.4 | 2195.4 | 2123.3 | 2173.3 | 2133.9 |
| Identical 100k, four workers | 3832.9 | 1265.4 | 1321.1 | 1268.5 | 1270.7 |
| Unique 100k | 7354.5 | 4153.7 | 4052.9 | 4147.3 | 4056.0 |
| 256 materials, 100k | 3996.5 | 2411.1 | 2317.5 | 2344.2 | 2261.9 |
| Transparent 64, four workers | 54.1 | 57.2 | 52.7 | 50.5 | 50.8 |
| 8192 five-byte uploads | 27.7 | 65.3 | 52.8 | 53.1 | 52.0 |

Both runs preserved work counts, T1, T2, upload and measured peak bytes across all 32 cases against 7C and the fresh control. Median per-case elapsed ratios were 0.999 and 0.986 against the control, 0.995 and 0.983 against 7C and 0.656 and 0.647 across the 22 shared M1 cases. The repeat recorded and compiled 100k unique draws in 1.319 and 2.735 ms, including 678 µs validation. Each input used 80 B T1 and each output about 68 B T2. One 8 MB transfer covered 100,001 requests at 29,725,252 B peak. Identical inputs combined into one draw. Four workers recorded them in 454 µs against 1,416 µs with one.

### Reservation checks

The [initial run](../data/vrx-7d/initial/after.csv) and [repeat](../data/vrx-7d/initial/repeat.csv) checked the whole generated suffix against one reservation count in the upload iterator. Planning 8,192 small optimized writes took 13.0 / 13.3 µs against 11.4 µs on the fresh control. Recording the final claim's count and byte length at allocation lets the iterator subtract the certified count directly. Planning took 11.4 µs in both final runs. The 8,192 requests combined into one copy of 65,536 B with 40,960 B useful.

In process order the [control](../data/vrx-7d/final-1.csv), [candidate](../data/vrx-7d/final-2.csv), [candidate](../data/vrx-7d/final-3.csv) and [control](../data/vrx-7d/final-4.csv) took 65.0, 65.6, 52.9 and 57.1 µs total on those small uploads. Median candidate/control ratios across all cases were 1.019 and 0.992. The 16 MB reference upload and four-worker transparent cases varied by more than 10% in one order each. Keep the [allocator follow-up](../../TODO.md#84-upload-placement-and-staging-budgets). These process runs cannot isolate the effect of a single instruction or estimate tails.

### GPU smoke checks

The [first demo](../data/vrx-7d/after.log) and [repeat](../data/vrx-7d/repeat.log) matched all 480,000 pixels. Each of the next twelve presentation frames transferred 148 B in three regions. The SDL Vulkan Bake debug GPU command-buffer medians were 9.168 / 9.200 µs against [7C](compiler-integration.md#gpu-smoke-measurements) at 9.040 µs and [M1](early.md#1-establish-correctness-and-performance-baselines) at 10.048 µs. CPU medians including waits were 8.259 / 16.157 ms. Presentation pacing and startup limit this comparison.

## Five-path comparison

The [permanent controls](../../benchmarks/external/README.md#integrated-controls) exercise explicit frames. They check the shared replay and synchronization paths. The scheduled fixtures above measure correctness. End-to-end graph performance remains in [7F](../../TODO-DONE.md#7f-integrated-verification).

Linux x86-64, Ryzen 7 7800X3D, RTX 5080, NVIDIA 620.73.04, Vulkan 1.4.357 and SDL 3.5.0 at `d629eb3bf`. The [pinned dependencies](../../benchmarks/external/README.md#reproduction) were bgfx `480b30456`, bx `7aa5c5952`, bimg `8ac8ecf85` and Flecs `fa6554710`. [Shader header digests](../data/vrx-7d/shaders.sha256) agreed across builds. The [build script](../../benchmarks/external/build.sh) uses GCC 15.3, GNU C11, `-O3 -DNDEBUG -DFLECS_NDEBUG -pthread` for renderer code and release64 bgfx.

The [6K.4 protocol](backends.md) uses three slots, an 800 × 600 offscreen target, one queue and a fresh process per trial. Each timing run has a cold frame, four warm-ups, 101 continuous and 101 individually drained frames. Reverse the order on repeat. Preparation is outside renderer wall time, which covers entry through submission including slot waits. GPU timestamps include uploads and rendering. Completion rate includes gaps. Drained latency ends at idle. The summaries include setup, RSS, Vulkan memory, process CPU, waits, bindings and P50/P95/P99. P99 is the second slowest of 101. Validation, counter audits and full image reads use separate processes.

### Core and encoding controls

[Core summary](../data/vrx-7d/core/summary.csv) · [Raw samples](../data/vrx-7d/core/samples.log.gz) · [Encoding audits](../data/vrx-7d/modes/summary.csv) · [Audit samples](../data/vrx-7d/modes/samples.log.gz) · [6L control](../data/vrx-6l/nvidia/core/summary.csv)

The [initial build](../data/vrx-7d/initial/) ran the core, encoding, thread and scale matrices before the final reservation bookkeeping and additional render validation. The final build repeated the core and encoding matrices. All six summaries regenerated byte for byte. The two core runs preserved the 6L counts for draws, bindings, T1, T2, measured peak, upload regions and bytes. All 142 timed rows and 26 encoding audits per build matched their path's memory placement. SDL and both VRX paths used 14 → 1, bgfx used 7 → 1 and direct Vulkan included the explicit 14, 6 and 7 source controls. The summaries give the complete region and byte breakdown.

Renderer wall time in µs for matched / resident work, median of both orders with ordinary slice bindings. Inputs are 10k except for 50k asteroids.

| Scene | VRX SDL | Direct SDL | VRX Vulkan | Direct Vulkan | bgfx |
|---|---:|---:|---:|---:|---:|
| Repeated | 1021 / 44 | 601 / 27 | 759 / 42 | 492 / 26 | 1149 / 57 |
| Unique | 1663 / 1594 | 930 / 911 | 1320 / 1239 | 680 / 681 | 1331 / 1315 |
| Materials | 1872 / 311 | 1211 / 104 | 1153 / 263 | 669 / 53 | 1888 / 168 |
| Asteroids | 5168 / 409 | 3240 / 367 | 3855 / 367 | 2545 / 322 | 5720 / 584 |
| Strict UI | 1475 / 1445 | 819 / 834 | 1109 / 1122 | 639 / 648 | 1761 / 1769 |

In the first order on VRX Vulkan, producer-binned materials took 86 µs against 261 µs for ordinary resident grouping, both at 256 draws and 800 kB. Fixed asteroid bins took 361 µs against 365 µs for consecutive runs, both at 1,000 median draws and 4 MB. The summaries retain the automatic grouping controls with dynamic geometry and the ungrouped strict UI cases.

Across matching cases, final VRX SDL and VRX Vulkan median wall ratios against 6L were 0.970 and 0.962. Median GPU ratios were both 1.000. Wall ratios against the initial build were 0.992 and 0.994. Multiple intervening changes and process variation prevent assigning a speedup to scheduled copies. No draw or placement policy changed.

### Thread budgets

[Summary](../data/vrx-7d/threads/summary.csv) · [Raw samples](../data/vrx-7d/threads/samples.log.gz) · [6K.4 control](../data/vrx-6k4/threads/summary.csv)

At 50k inputs all 88 timed rows matched placement. The table gives completed FPS in forward / reverse order with the eight-thread simulation active. Five threads means four workers plus the coordinator. The separate bgfx render-thread case counts coordinator, three encoders and renderer.

| Path | Unique, inline | Unique, five | Asteroids, inline | Asteroids, five |
|---|---:|---:|---:|---:|
| VRX SDL | 95.8 / 94.6 | 101.3 / 100.2 | 134.6 / 133.7 | 141.4 / 138.6 |
| VRX Vulkan | 136.3 / 135.8 | 147.4 / 155.9 | 163.4 / 169.5 | 183.2 / 188.5 |
| bgfx | 135.6 / 138.5 | 112.4 / 115.9 | 136.2 / 130.7 | 96.8 / 98.4 |

Idle VRX throughput also improved in both orders with four workers. The cost matters under contention. In the first busy asteroid run, native VRX median process CPU rose from 4.10 to 5.14 ms and simulation P99 from 155 to 175 µs. Keep inline execution available for limited CPU budgets. The dedicated bgfx render thread reached 71.6 / 70.0 FPS on busy asteroids. Multi-encoder asteroid vertex bind ranges varied from the 6K.4 run with encoder order. Draw, instance and placement checks held.

### Scaling and SDL tracking

[Summary](../data/vrx-7d/scale/summary.csv) · [Raw samples](../data/vrx-7d/scale/samples.log.gz) · [Clock samples](../data/vrx-7d/clocks.csv) · [6K.4 control](../data/vrx-6k4/scale/summary.csv)

Median of the two renderer wall medians in µs, VRX SDL / VRX Vulkan. The [resident grids](backends.md#scaling) use the same visible inputs and a strict reference image at each size. At 1M the 100k grid repeats ten times. The last layer supplies the visible centers. The native counts and unique-address audits also cover hidden draws.

| Inputs | Repeated | Mixed | Unique |
|---|---:|---:|---:|
| 1k | 9.7 / 8.8 | 39.8 / 32.0 | 152 / 123 |
| 10k | 42.8 / 42.7 | 336 / 272 | 1,583 / 1,217 |
| 100k | 352 / 349 | 3,501 / 2,710 | 20,129 / 11,939 |
| 1M | 7,519 / 7,476 | 62,056 / 33,722 | 666,326 / 139,332 |

All VRX and direct points ran. The pinned bgfx draw limit of 65,535 excludes unique 100k, mixed 1M and unique 1M. Of 114 timed rows, 112 matched placement. In both repeated 1M runs bgfx used flags 6 → 1 for the 80 MB upload. Keep those runs separate from 7 → 1. This repeats the [large allocation behavior](backends.md#upload-placement).

At 1M repeated, preparation took about 6 ms and packing 4.3 ms in the first order. Mixed and unique replay led individual VRX stages. Unique recording took 13–14 ms, compilation about 30 ms and replay 593–596 ms on SDL or 69–70 ms on Vulkan. Direct SDL wall was 592 / 590 ms and direct Vulkan 109 / 109 ms. The sweep used the initial 7D build and overlapped some low-priority builds and CPU checks. Use these timings to identify dominant costs, with no attribution of small differences.

The [isolated SDL probe](../data/vrx-7d/tracking.log) counted calls, pointer comparisons and inclusive time inside ordinary Vulkan buffer tracking. Four frames per path at 100k and 1M unique inputs matched strict readbacks and covered every native address. With resident geometry, both VRX and direct SDL went from 200,228 calls and 22,597,114 comparisons to 2,002,242 calls and 2,241,646,445 comparisons per frame. The 1M tracking timer measured 506–520 ms on VRX and 503–513 ms on direct SDL. This supports the [earlier estimate](backends.md#scaling) that repeated backward searches become expensive. Per-call clocks and counters perturb this separate build. These times include instrumentation and cannot be subtracted from the ordinary timings.

Unique 1M GPU P50 was 58.9 / 58.3 ms on VRX SDL and 19.4 / 19.2 ms on VRX Vulkan. VRX SDL GPU P99 reached 152 / 159 ms. The 111 coarse samples labeled unique 1M ranged from 682 to 2,865 MHz graphics and 405 to 15,001 MHz memory. Sampling began during the first VRX SDL order. The five-second cadence includes idle gaps and cannot associate an individual command buffer with a frequency or explain the tails.

## Reproduction

Run the [shared checks](../../TODO.md#implementation-and-verification-checklist) from the repository root. Capture `bash benchmarks/run.sh` on the unmodified checkout. Use the [7C paired CPU commands](compiler-integration.md#reproduction) with `350db6a` as the control. Keep the four CSV outputs in process order. Use the same section's demo commands twice. The GPU correctness commands are independent of benchmark timing.

```bash
bash vendor/vrx/tests/run.sh --gpu
for driver in nvidia radeon; do
    VK_DRIVER_FILES="/usr/share/vulkan/icd.d/${driver}_icd.json" bash vendor/vrx/tests/run.sh --placement
done
```

Prepare the [pinned checkout and tools](../../benchmarks/external/README.md#reproduction). Use a new directory for each build. Omitting the build argument on the checker regenerates a summary from the retained samples.

```bash
out=$(mktemp -d)
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
BGFX_DIR="$deps/bgfx" bash benchmarks/external/build.sh "$out/build" --vulkan
bash benchmarks/external/ids.sh "$out/build"
for group in modes core threads scale; do
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" "$out/build"
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" > "$out/$group-checked.csv"
    gzip -cdf "$out/$group"/summary.csv* | cmp - "$out/$group-checked.csv"
done
```

To count SDL's buffer searches, build an isolated copy from the installed source revision. Apply the [tracking probe](../../benchmarks/external/sdl-tracking.patch) only to that copy. The instrumented library is selected only for these short probes. `SDL_SRC` names the SDL checkout.

```bash
mkdir "$out/SDL"
git -C "$SDL_SRC" archive d629eb3bf093bc71c3d88e1f680b6bbacb33e0a0 | tar -xf - -C "$out/SDL"
patch --fuzz=0 -p1 -d "$out/SDL" < benchmarks/external/sdl-tracking.patch
cmake -S "$out/SDL" -B "$out/tracking" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DSDL_TEST_LIBRARY=OFF -DSDL_X11_XTEST=OFF
cmake --build "$out/tracking" --target SDL3-shared
(
export VK_ADD_LAYER_PATH="$out/build/audit" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing
export LD_LIBRARY_PATH="$out/build/audit:$out/tracking"
for n in 100000 1000000; do
    echo "reference inputs=$n"
    "$out/build/compare" 0 1 0 "$out/ref-$n" 1 slices probe "$n" 0 0
    for api in 0 1; do
        echo "resident api=$api inputs=$n"
        VRX_AUDIT_UNIQUE=slices "$out/build/compare" "$api" 1 1 "$out/ref-$n" 0 slices probe "$n" 0 0
    done
done
) > "$out/tracking.log" 2>&1
```

For coarse clock samples, run `nvidia-smi --query-gpu=timestamp,clocks.gr,clocks.mem,temperature.gpu,power.draw,utilization.gpu --format=csv,noheader,nounits` every five seconds during scaling. Append the latest trial label printed by the runner to each sample.

## Verification

The [full suite](../data/vrx-7d/gpu.log) passed with warnings as errors, synchronization validation, full images, buffer readbacks and Vulkan lifetime and recovery checks. Both modes passed all eight placements on [RTX 5080](../data/vrx-7d/nvidia.log) and [integrated Radeon](../data/vrx-7d/radeon.log). [Four encoding builds](../data/vrx-7d/ids.log) passed the same image tests. [Address, undefined behavior and leak checks](../data/vrx-7d/sanitizers.log) covered all 14 CPU suites, with the expanded graph and allocator tests rerun.

The library, recursive projects, both examples and Flecs benchmark rebuilt with Bake. Both [examples](../data/vrx-7d/validation.log) completed 12 frames on each backend. Installed header comparisons, Clang 19 module and consumer checks, installed logical and graph tests, benchmark caller syntax, formatting, shell syntax, strict mypy 2.5.0, 14 Python tests, placement bucket checks, SPIR-V validation, Doxygen and all 11 Mermaid renders passed. Standalone Clang analysis assumed an unchecked version lookup or a successful error return in the dependency builder. Analyzing the recording and dependency implementations together resolved those three diagnostics.

## Archived sweeps

The local archive `~/Documents/VRX-archives/sweeps-068bca6.tar` has SHA-256
`e535716a14ab1aa50a9b74493300610263db04eedfee51076529418ec5544aa4`. The
[restore procedure](contention.md#archived-sweeps) also works from Git history.
Use the original `docs/vrx-7d/initial/` paths inside the restored tree
for the superseded core and modes sample logs. The summaries and
final runs remain [in the checkout](../data/vrx-7d/).
