# 7C. Compiler integration

Verified 2026-12-20 on `7152ca3` plus the 7C changes. [Benchmark index](../benchmarks.md) · [Graph compilation contract](../../vendor/vrx/README.md#graph-compilation) · [Ordering](../architecture.md#current-recording-and-ordering)

## Execution checks

In the [two-view test](../../vendor/vrx/tests/integration.c), two workers read a shared publication with independent visibility masks. The application overwrote that publication after both readers joined. Six packets included a dead draw and five visible instances. An intervening back-to-front view read the strict view's color before its last group resumed. The three physical passes cleared version 4, loaded 4 to produce 5 and loaded 5 to produce 6. The expected matrix indices were `0, 1, 2, 1, 3`. Both modes produced that sequence. Five reference draws became three optimized draws with two batches. Reversing dispatch order gave identical optimized T2 bytes.

The joined matrix request was usable before any T2 existed. Recompiling the sealed recording invalidated old lists and generated versions, including an earlier logical snapshot. A released dead buffer retired at submission. The shared mesh survived a failed fence wait and retired on successful completion. The [managed tests](../../vendor/vrx/tests/renderer.c) rejected stale pipeline and material generations after slot reuse. They also released buffers, pipelines and materials before compilation, covering fully culled, clear-only and drawing frames. Mismatched bindings, ranges, effects, boundaries and batching flags failed even on dead branches. A live group requiring unsupported indirect execution failed compilation.

The [image fixture](../../vendor/vrx/tests/support/graph_images.h) reproduced the explicit 64 × 64 image across an interrupted phase, including overlapping strict draws and a material change. The next frame filled the target red without any draw. A fully culled frame preserved every pixel and emitted zero command bytes. Both modes passed on SDL GPU and native Vulkan, including all eight private Vulkan placements on the RTX 5080 and integrated Radeon. The explicit replay oracle remains independent of graph scheduling.

Each live render group gets its own pass on one frame color target. This keeps cuts and version loads explicit. Nonempty frames still upload the producer prefix before rendering. Scheduled copies, compute and pass merging remain separate work. [7F](../../TODO-DONE.md#7f-integrated-verification) will measure equivalent live graphs, dead branches and shared inputs. Graph analysis contributes to partition time, and temporary builder allocations are outside the current peak byte counter.

## Explicit frame controls

[Fresh control](../data/vrx-7c/before.csv) · [First run](../data/vrx-7c/after.csv) · [Repeat](../data/vrx-7c/repeat.csv) · [7B](../data/vrx-7b/repeat.csv) · [Milestone 1](../data/vrx-baseline.csv)

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 with `-O2`, SDL 3.5.0 doubles. The [standard runner](../../benchmarks/README.md#cpu-baseline) reports the median trial of five after one warm-up, 101 trials for two-draw cases. Times include frame begin through compilation, including thread startup and join. Replay checks and cancellation follow the timer. These controls skip graph analysis.

| Optimized CPU time in µs | M1 | 7B | Fresh control | 7C | Repeat |
|---|---:|---:|---:|---:|---:|
| Identical 100k, one worker | 3243.4 | 2085.6 | 2480.7 | 2106.3 | 2195.4 |
| Identical 100k, four workers | 3832.9 | 1267.3 | 1584.9 | 1279.8 | 1265.4 |
| Unique 100k | 7354.5 | 4044.8 | 4552.6 | 4278.4 | 4153.7 |
| 256 materials, 100k | 3996.5 | 2263.5 | 2758.4 | 2301.6 | 2411.1 |
| Transparent 64, four workers | 54.1 | 51.3 | 51.7 | 50.6 | 57.2 |
| 8192 five-byte uploads | 27.7 | 52.1 | 54.2 | 52.4 | 65.3 |

Across all 32 cases the median CPU ratios were 0.979 and 0.993 against the fresh control, 1.009 and 1.029 against 7B. Over the 22 shared M1 cases they were 0.639 and 0.663. M1 excluded backend and stream begin and replicated uploads. See [measurement boundaries](../benchmarks.md#sources-and-measurement-boundaries).

Both runs matched 7B and the fresh control for work counts, T1, T2, upload and measured peak bytes. In the repeat, 100k unique optimized draws took 1.392 ms recording and 2.759 ms compiling including 0.661 ms validation. Each input used 80 B of T1 and each output about 68 B of T2. One 8 MB copy covered 100,001 requests at 29,725,252 B peak. Identical draws combined 100k inputs into one draw. Four workers recorded those inputs in 446 µs against 1,460 µs with one worker.

## Recording regression

The first integration increased the returned slice from 24 to 32 bytes on this host and added graph lookup to the typed recorder. GCC emitted calls to reservation helpers in the hot loops. Copy planning also tested for empty graphs on every request. In [alternating runs](../data/vrx-7c/recording.csv.gz) of 8,192 five-byte writes, recording rose from 40–41 to 59–62 µs and copy planning from 11.4 to 20–21 µs. The table gives optimized total CPU time in µs in process order.

| Change and case | Control 1 | Candidate 2 | Candidate 3 | Control 4 |
|---|---:|---:|---:|---:|
| Initial, small uploads | 51.8 | 79.7 | 83.7 | 52.8 |
| Specialize reservations, small uploads | 51.5 | 52.9 | 53.4 | 51.4 |
| Specialize typed recorders too, small uploads | 52.7 | 53.7 | 56.0 | 50.4 |
| Final, small uploads | 51.5 | 53.2 | 55.8 | 54.3 |
| Final, fragmented uploads | 100.4 | 100.7 | 102.4 | 99.0 |
| Final, interleaved uploads | 96.4 | 97.6 | 98.2 | 94.7 |
| Initial, identical 100k, one worker | 2087.0 | 2358.2 | 2308.9 | 2076.5 |
| Final, identical 100k, one worker | 2139.9 | 2115.4 | 2099.2 | 2114.5 |
| Final, identical 100k, four workers | 1255.9 | 1284.9 | 1262.5 | 1235.7 |

Keep the empty decision at the copy plan boundary. Inline the allocator and packet reservations and the two typed recorders so ownership, tag and payload size specialize at the call site. The final copy planning times were 11.4–11.5 µs in all four runs. Median CPU ratios for all 32 cases were 0.990 and 1.013 against the adjacent controls. The large regression disappeared. Small writes still varied, including the 65.3 µs standard repeat. Retain the [allocator follow-up](../../TODO.md#84-upload-placement-and-staging-budgets). These development variants combine changes and cannot isolate individual effects or establish speedups or latency tails.

## GPU smoke measurements

[First demo](../data/vrx-7c/after.log) · [Repeat](../data/vrx-7c/repeat.log) · [7B demo](../data/vrx-7b/repeat.log) · [M1 demo](early.md#1-establish-correctness-and-performance-baselines)

Both explicit comparisons matched all 480,000 pixels. In the next 12 presentation frames per run, the Bake debug demo on SDL Vulkan, RTX 5080 driver 620.73.04, transferred 148 B in three regions. Median GPU command-buffer times were 9.152 and 9.040 µs against 9.120 µs at 7B and 10.048 µs at M1. CPU frame medians including waits were 16.173 and 16.124 ms. These short runs check images and timing instrumentation.

## Reproduction

Run the [shared checks](../../TODO.md#implementation-and-verification-checklist) from the root. Capture the unchanged CPU control with `bash benchmarks/run.sh` before editing. Repeat the following in a fresh directory.

```sh
out=$(mktemp -d)
bash benchmarks/run.sh --gpu > "$out/run.log"
head -33 "$out/run.log" > "$out/standard.csv"
grep -E '^(frame=|gpu_frame=|images=)' "$out/run.log" > "$out/demo.log"
bash vendor/vrx/tests/run.sh --gpu
for driver in nvidia radeon; do
    VK_DRIVER_FILES="/usr/share/vulkan/icd.d/${driver}_icd.json" bash vendor/vrx/tests/run.sh --placement
done
```

For the recording comparison, build once per revision in Bash and run the same binaries in both orders. The compressed table adds a `run` field to the standard CSV. `probe` is an unpaired development run. The intermediate `initial`, `specialize` and `typed` series document the investigation. The following reproduces the retained `final` comparison.

```bash
out=$(mktemp -d)
mkdir "$out/control"
git archive 7152ca3 vendor/vrx benchmarks/vrx/cpu | tar -x -C "$out/control"
compile_control() {
    cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread \
        -Ivendor/vrx/include -Ivendor/vrx/tests/support \
        benchmarks/vrx/cpu/vrx_baseline.c vendor/vrx/tests/support/test_gpu.c \
        vendor/vrx/src/*.c vendor/vrx/src/{recording,resources,graph,compiler,backend,backend/sdlgpu}/*.c \
        $(pkg-config --cflags --libs sdl3) -o "$1"
}
(cd "$out/control" && compile_control "$out/base")
compile_control "$out/final"
i=0
for variant in base final final base; do
    i=$((i + 1))
    "$out/$variant" > "$out/final-$i.csv"
done
```

Portable, logical, graph, integration, SDL, shader ID, full-image and Vulkan lifetime suites passed. Address, undefined behavior and leak sanitizers passed for portable, graph, logical, integration, renderer and upload tests. Library, recursive, example and Flecs benchmark rebuilds passed. Both examples ran for 12 frames on each backend. Installed-library consumers, module and example checks with Clang 19, benchmark caller syntax, formatting, shell syntax, strict mypy 2.5.0, 14 comparison tests, placement bucket test, SPIR-V validation, Doxygen and all 11 Mermaid renders passed.
