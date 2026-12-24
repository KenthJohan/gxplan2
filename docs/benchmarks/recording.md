# Readable graph recording and the Flecs example

Verified 2026-12-24 on the working tree following `a5b6994`. The control is `92c15e2`. The intervening commit only changed the roadmap. [Recording contract](../../vendor/vrx/README.md#graph-compilation) · [Architecture](../architecture.md#current-recording-and-ordering) · [Evidence directory](../data/vrx-7i/)

## From extraction to presentation

In the [old example](https://github.com/KenthJohan/gxplan2/blob/92c15e2/examples/flecs_render_graph/src/graph.c), an application packet and a separately authored logical draw could disagree about which bytes a shader would read. The compiler had to match them by group and sequence. A title request built a second graph. The [current example](../../examples/flecs_render_graph/src/graph.c) has 90 lines including the ID definitions, down from 159. The two draws and one dispatch each have one description. The application still owns Flecs, projection, simulation and shaders.

| Step | Earlier application | Recorded application |
|---|---|---|
| Begin and extract | Build pass, phase, work and version tables. Reserve two slices and patch the tables. | Begin on one target. Allocate named bodies and motion, then extract in one query order. |
| Select geometry | Repeat geometry and instance extents in draw and logical bindings. | Name the initialized mesh and produced arrow prefix. Each draw selects its input versions once. |
| Produce and consume | Match packets, attachment entries and storage access arrays. | Record overlay 1 first. It loads scene color 6 from scene 2 and reads arrow vertices 5 from dispatch 3. It stores color 7. |
| Present and inspect | Update a root and optionally rebuild for the title. | **V** selects 6 or 7 at presentation. **G** reads the completed compile counters. |

An encoder value carries a generation so stale copies cannot publish or cancel a later frame. Each worker records privately. The join resolves forward references, checks uniqueness and keeps the original request, layout and owner across overwrites. Copy and compute ranges are relative to the selected version. Dead groups undergo the same coverage, sequence and device checks. The [test-only schedule check](../../vendor/vrx/tests/support/schedule.c) compares counts with public analysis across compiled graph fixtures, including recompilation, clear-only, target-free and empty schedules. Submission still checks frozen group boundaries and selected records before unmap.

## Window and title checks

Before the count change, after it, and on the recorded path the [seven paused comparisons](../data/vrx-7i/asteroids/paused.csv) matched [7H.4](compact-asteroids.md#images-and-live-work) exactly. The [window driver](../../benchmarks/vrx/gpu/asteroids/run.sh) runs 168 attempts per layout, backend and mode. All 1,344 passed, with one injected acquisition skip per run. It covers populations 16, 80, 96, 112 and 512, wide and tall resizing, restored projection, motion, arrow positions and all three slots. The original matrix source and rendering support come from `79c87b0`, its VRX and probe from `92c15e2`.

| Presentation | Declared / live | Recorded / emitted draws | Dispatches | Schedule |
|---|---:|---:|---:|---|
| Scene | 3 / 1 | 2 / 1 | 0 | 2 |
| Overlay | 3 / 3 | 2 / 2 | 1 | 2, 3, 1 |

The [probe](../../benchmarks/vrx/gpu/asteroids/controls.c) checks both producer dependencies, the exact active arrow byte range and the public schedule outside timing. Either root transfers `40N + 8` bytes per submitted compact frame, 3,848 or 20,488 at the timed populations. The velocity input still uploads after culling the dispatch. Reference emits three regions and optimized emits two. Skips keep the counts with zero native transfers. Setup and changed projection uploads are separate. See [SDL](../data/vrx-7i/asteroids/compact-sdl-0.log) and [Vulkan](../data/vrx-7i/asteroids/compact-vulkan-1.log) examples.

An additional fresh process per backend and mode repeats the first 21 compact attempts with counts off. [All 84 comparisons](../data/vrx-7i/asteroids/commands.sha256) matched raw T2, upload requests and source bytes. Comparing different generations of one slot failed because buffer handles change each generation. Replaying identical attempts preserves those identities. Any direct application call to public graph construction fails the probe. The [matrix timing replay](../data/vrx-7i/asteroids/summary.csv) separately checks both layouts over six rounds of 501 frames with [raw samples](../data/vrx-7i/asteroids/frames.csv.gz) and [window metadata](../data/vrx-7i/asteroids/windows.csv). Those layout differences are excluded from the following API comparison.

## Execution control for 8.1

The unchanged control and count-only build reproduced the archived [7H graph audit](compact-asteroids.md#graph-control-for-81) exactly. Use the same matrix workload for planning. The [7I rows](../data/vrx-7i/graph/audit.csv) change compiler peak and retained graph capacity. All 52 combinations of 13 scenes, two backends and two modes preserve accesses, live order, dependency reasons, output, native transfer counts, command sizes, generated references and retirement. The [manifest](../data/vrx-7i/graph/outputs.sha256) matches 7H.4 for every GPU artifact. The [runner](../../benchmarks/vrx/gpu/graph/current.sh) compares each backend and the uncompressed commands, tables and decoded references within each mode. The verified identical copies remain in [7H.4](../data/vrx-7h4/graph/).

| Mode | T2 bytes | Generated bytes | Decoded references |
|---|---:|---:|---:|
| Optimized | 1,500,212 | 685,120 | 42,820 |
| Reference | 3,531,452 | 685,120 | 42,820 |

The portable files mix successful commands with diagnostics. [Trace comparison](../../benchmarks/vrx/gpu/graph/traces.py) authenticates the [old traces](../data/vrx-7i/before/) against 7H.4, then checks mode and every successful byte. All 8 integration, 20 copy and 4 compute streams matched. This caught a four-byte truncation of three 64-byte vertex bindings. Byte inputs retain trailing bytes while vertex counts use complete elements. The [new traces](../data/vrx-7i/graph/) contain 30, 5 and 11 rejected compiles with work or version IDs. Two prior invalid copies now fail when naming a stale or frame-owned buffer as resident. The tests assert both early failures.

## Paired frame cost

The [timing probes](../../benchmarks/vrx/gpu/graph/intervals.h) run each revision's own workload against its own library in optimized mode without inspection. A round runs both versions of each case. The next reverses the entire order. Each process runs 32 warm-up frames, drains, then measures 3,001 paused compact frames or 101 resident or explicit frames, including a final drain. Every window checks the final image against 7H.4 and every frame checks work, bytes and native transfers.

[Final samples](../data/vrx-7i/paired/frames.csv.gz) · [96 windows](../data/vrx-7i/paired/windows.csv) · [All stage medians, P95 and P99](../data/vrx-7i/paired/summary.csv)

Each cell below shows the median of four window medians before → after, or the median of their nearest-rank P99 values. FPS includes completion. The change column takes the median of the four paired FPS ratios minus one. CPU time spans frame begin through submission, including slot waits. GPU timestamps cover the command buffer including transfers. The two intervals overlap.

| Backend and workload | FPS | Paired change | CPU µs | CPU P99 µs | GPU µs |
|---|---:|---:|---:|---:|---:|
| SDL 96 scene | 82,000 → 82,829 | +0.66% | 8.77 → 9.10 | 35.35 → 33.96 | 5.74 → 5.73 |
| SDL 96 overlay | 51,382 → 51,848 | +0.45% | 12.50 → 12.84 | 42.26 → 41.79 | 12.61 → 12.64 |
| SDL 512 scene | 62,682 → 62,233 | -0.23% | 11.89 → 11.99 | 37.93 → 37.69 | 9.36 → 9.55 |
| SDL 512 overlay | 40,646 → 41,265 | +0.80% | 17.02 → 16.85 | 48.75 → 48.41 | 17.15 → 16.91 |
| SDL resident | 848 → 1,289 | +50.82% | 1165.18 → 769.17 | 1247.11 → 843.67 | 41.74 → 41.86 |
| SDL explicit | 2,836 → 3,593 | +29.67% | 340.60 → 274.28 | 435.63 → 348.63 | 41.73 → 41.86 |
| Vulkan 96 scene | 74,094 → 73,890 | +2.27% | 7.94 → 8.08 | 36.86 → 36.38 | 6.30 → 6.30 |
| Vulkan 96 overlay | 45,533 → 45,504 | +0.00% | 19.06 → 20.01 | 45.34 → 43.73 | 14.53 → 14.53 |
| Vulkan 512 scene | 58,478 → 59,593 | +4.63% | 11.03 → 11.15 | 41.57 → 39.91 | 9.65 → 9.60 |
| Vulkan 512 overlay | 36,655 → 37,350 | +0.84% | 18.20 → 21.07 | 60.65 → 49.28 | 19.78 → 19.81 |
| Vulkan resident | 851 → 1,282 | +50.81% | 1165.98 → 779.26 | 1258.73 → 847.16 | 42.22 → 42.22 |
| Vulkan explicit | 2,950 → 3,637 | +22.76% | 335.56 → 270.98 | 355.77 → 306.51 | 42.22 → 42.11 |

### What changed inside a frame

Stage times below are nanoseconds. Extraction wraps `field_extract`. Recording starts on return from backend begin and ends at entry to frame compilation, less extraction. This includes reservations, initialization, graph setup and the application loop. Resolution covers the registry snapshot and, for the new path, the join. Expansion wraps standalone logical construction or recorded access expansion. Schedule wraps the private execution builder. Packet validation precedes partitioning. Submission validation is timed separately. The compile column includes resolution, expansion, scheduling, packet validation and remaining compiler work. Independent medians need not sum to a frame.

| Workload | Extract | Record | Resolve | Expand | Schedule | Packets | Submission check | Compile |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| SDL 96 scene | 897 → 902 | 210 → 220 | 40 → 381 | 461 → 290 | 420 → 401 | 40 → 40 | 331 → 340 | 1,488 → 1,638 |
| SDL 96 overlay | 962 → 982 | 221 → 236 | 40 → 420 | 506 → 315 | 541 → 546 | 50 → 45 | 441 → 456 | 1,768 → 1,908 |
| SDL 512 scene | 2,926 → 2,896 | 225 → 220 | 45 → 391 | 466 → 290 | 421 → 411 | 50 → 40 | 1,042 → 1,037 | 1,739 → 1,898 |
| SDL 512 overlay | 3,030 → 3,061 | 241 → 240 | 50 → 431 | 501 → 310 | 541 → 541 | 50 → 40 | 1,158 → 1,177 | 2,049 → 2,225 |
| SDL resident | 0 → 0 | 273,753 → 209,964 | 65 → 248,276 | 554,194 → 70,934 | 93,110 → 89,518 | 37,090 → 38,994 | 18,460 → 18,314 | 864,416 → 530,289 |
| SDL explicit | 0 → 0 | 222,466 → 159,138 | 60 → 50 | 0 → 0 | 0 → 0 | 37,074 → 37,696 | 18,344 → 18,234 | 86,312 → 86,608 |
| Vulkan resident | 0 → 0 | 273,563 → 211,366 | 60 → 254,216 | 549,190 → 72,296 | 96,551 → 91,020 | 38,086 → 39,694 | 18,495 → 18,350 | 865,898 → 540,378 |

The 10k resident case emits one indexed draw, 800,000 B of entry transfers and 196 B of T2. Explicit emits 192 B. The old application loop prepared shared draw metadata even in the explicit case. The new explicit loop goes directly to its draw call. Both paths benefit from simpler recording. Comparing just the two **new** applications leaves about 0.50 ms CPU per 10k resident frame for graph work. That is the appropriate planning control. No shader, grouping or upload policy changed.

### Regression investigation

1. The [first recorder](../data/vrx-7i/first/summary.csv) lost about 21% completed resident FPS in all eight pairs. On SDL resolution rose from 65 ns to 260 µs and expansion from 548 to 653 µs. It reconstructed logical draws and repeated range searches after the join had already resolved the corresponding packet. This version was rejected.
2. Writing selections in place, using the checked ranges directly and counting accesses during resolution cut expansion to [71 µs on SDL](../data/vrx-7i/tuned/summary.csv). Sampled views still need matching. The [next sweep](../data/vrx-7i/expanded/summary.csv) included packet diagnostics and the final example layout. Resident gains persisted. Small Vulkan cases lost throughput. The [eight-pair investigation](../data/vrx-7i/vulkan/summary.csv) measured −0.41% at 96 with overlay and −4.68% at 512 scene-only. The latter lost six pairs. GPU medians were stable, CPU P99 rose from 40 to 59 µs and compilation grew by 0.31 µs.
3. Expansion was sorting and allocating the same name indices that the join had just validated. Reusing the indices removed that cost. Compact frames retain a **0.09–0.18 µs** median compile increase across the main comparison from joining the names and ranges. On a fresh [eight-pair repeat](../data/vrx-7i/recheck/summary.csv) the 96 overlay gained 1.43% and the 512 scene lost 0.65%, with five losses in eight pairs and P99 of 38.65 → 39.15 µs. The main 512 comparison moved in the opposite direction. Keep the small compile cost in the baseline. These data do not establish an interactive FPS gain.

All sweeps use the same [reader](../../benchmarks/vrx/gpu/graph/paired.py). Each directory includes its own windows, compressed frames and summary. The earlier recorder variants are available as [first](../data/vrx-7i/first/recorder.patch), [direct expansion](../data/vrx-7i/tuned/recorder.patch) and [before index reuse](../data/vrx-7i/expanded/recorder.patch) patches against the accepted library. The focused run used the last of these. They reproduce the library choices with the current probe and equivalent example declarations. The early runs preceded final formatting and naming local example descriptors.

### Storage

[Peak](../../vendor/vrx/README.md#measurements) counts occupied packet and compiler bytes, including graph selections, joined arrays and upload working storage. Retained bytes measure reusable command, schedule, phase, batch, copy, operation, selection and graph capacities at the end of one process per case. Both exclude temporary dependency-builder memory, driver memory and application tables. Retained also excludes fixed, shared encoder and upload budgets. These are different accounting boundaries.

| Workload | Peak bytes before → after | Retained bytes before → after |
|---|---:|---:|
| 96 scene | 4,800 → 10,080 | 1,160 → 528,400 |
| 96 overlay | 5,364 → 10,644 | 1,888 → 529,128 |
| 512 scene | 21,440 → 26,720 | 1,160 → 528,400 |
| 512 overlay | 22,004 → 27,284 | 1,888 → 529,128 |
| 10k resident | 2,080,528 → 3,202,480 | 481,040 → 14,082,008 |
| 10k explicit | 2,080,372 unchanged | 480,892 unchanged |

The compact workload adds 5,280 occupied bytes. The default worker reserves a 512 KiB graph arena at first graph begin. The graph probe budgets 100k draws, so its worker reserves 13.6 MB even for 10k. Storing selections and variable metadata at opposite ends reduced resident retained storage from 24,482,088 B in the first experiment. The old runner separately reserved a 15,200,000 B static logical draw array, using 1,520,000 B for the resident case. The new 112-byte selection per draw replaces this caller-owned storage. T1 still reports 80 bytes per indexed packet. The multi-scene audit retains 13,804,512 B of graph capacity after the 128-writer case, even in the following explicit frame. Compare that high water separately from the isolated rows.

## Shared checks

The [count-only build](../data/vrx-7i/counts/), [recording build](../data/vrx-7i/expanded/checks/) and accepted index reuse passed the shared checks. Both final graph audits matched. The [GPU suite](../data/vrx-7i/gpu.log) passed 15 portable and SDL-double suites, SDL and Vulkan image and skip tests, and native lifetime and recovery checks. Both modes passed all eight placements on [RTX](../data/vrx-7i/nvidia.log) and [integrated Radeon](../data/vrx-7i/radeon.log). Radeon coverage here is limited to placement. The [Radeon shader follow-up](../../TODO.md#follow-up-from-7h4) remains open.

The Bake library, recursive build, 75 Flecs checks and three examples on both backends passed. Installed public headers matched. GCC and Clang 19 accepted the library and each public header with warnings as errors. [Six suites](../data/vrx-7i/sanitizers.log) passed with address, leak and undefined-behavior checks. Doxygen, formatting, shell syntax, strict mypy, 17 external checks, placement buckets and SPIR-V validation passed. The external instance variants built at four validator offsets before the final index change.

The [original](../data/vrx-7i/before.csv), [accepted](../data/vrx-7i/after.csv) and [repeat](../data/vrx-7i/repeat.csv) CPU runs preserved work, command size, peak and upload counts for all 32 rows against the [preceding milestone](../data/vrx-7h4/repeat.csv). Median elapsed ratios were 1.004 and 1.013 against the original, 0.998 and 1.003 against 7H.4, and 0.726 and 0.725 on 22 matching [M1](../data/vrx-baseline.csv) rows. The [standard harness](../benchmarks.md#sources-and-measurement-boundaries) uses one warm-up and five trials or 101 for pairs. M1 differs in setup and upload accounting and had no equivalent graph.

On repeat, optimized 100k unique draws on one worker took 15.03 ns to record and 29.92 ns to compile per input. Each used 80 B T1 and 68.00124 B T2. VRX coalesced 100,001 requests to one copy with all 8 MB useful. On identical inputs four workers sped up recording 3.00×. The [first](../data/vrx-7i/after.log) and [second](../data/vrx-7i/repeat.log) standard GPU runs matched all 480,000 pixels. Each timestamped frame transferred 148 B in three regions. Median GPU times for 12 frames were 8.784 and 8.880 µs against [9.296 and 9.104 at 7H.4](compact-asteroids.md#shared-checks) and [10.048 at M1](early.md#1-establish-correctness-and-performance-baselines). CPU medians of 15.88 and 16.11 ms include presentation waits. The [isolated controls](../data/vrx-7i/controls/percentiles.csv) run before index reuse used [two sets of 101 samples](../data/vrx-7i/controls/samples.csv.gz) per case. A 64 MiB upload took 2.110 and 2.042 ms, about 29.6 and 30.6 GiB/s including fixed costs.

## Reproduction

Linux x86-64, Ryzen 7 7800X3D, RTX 5080 driver 620.73.04, SDL 3.5.0, Vulkan 1.4.357, GCC 15.3.0. Use GNU C11, binutils with link wrapping, glslc, X11 or XWayland, validation layers and the Bake debug Flecs install in `~/bake3`. The timing builds use `-O2 -Wall -Wextra -Werror -pthread`, the shared GPU smoke uses Bake debug. Keep the X11 client visible through 1280 × 600 and 700 × 900. With Xvfb use a display large enough for both resizes, such as 1920 × 1200. Desktop presentation slowed during part of the window test. Replaying under Xvfb reproduced the same paused images and command traces. Neither window run supplies timing data.

Timed workloads use instrumented, offscreen, paused or fixed inputs. They exclude setup, event handling, simulation, resizing, presentation, capture and public inspection. Each process runs one workload on one device without locked clocks or CPU affinity. CPU tails include synchronization and host scheduling. Work moved between the application and library, so compare matched frames, retained capacity and the explicit control together.

Run from the repository root with Git history. For the pre-change baseline run the original CPU, graph and window probes in a separate checkout of `92c15e2`. The paired build extracts its control directly. Run timings sequentially.

```bash
set -euo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
out=$(mktemp -d)
probe=benchmarks/vrx/gpu
data=docs/data/vrx-7i
bake rebuild
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash examples/smoke.sh
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json bash vendor/vrx/tests/run.sh --placement
bash "$probe/asteroids/run.sh" "$out/window"
cmp "$data/asteroids/paused.csv" "$out/window/paused.csv"
(cd "$out/window" && sha256sum -c -) < "$data/asteroids/commands.sha256"
python3 -B "$probe/asteroids/measure.py" "$out/window" --run > "$out/window/summary.csv"
bash "$probe/graph/current.sh" "$out/graph"
diff -u "$data/graph/audit.csv" "$out/graph/audit.csv"
cmp "$data/graph/outputs.sha256" "$out/graph/outputs.sha256"
bash "$probe/graph/paired.sh" "$out/paired"
python3 -B "$probe/graph/paired.py" "$out/paired" --run > "$out/paired/summary.csv"
mkdir "$out/recheck"
cp "$out/paired/"{asteroids-*,timing.so,vrx_timing.json} "$out/recheck/"
python3 -B "$probe/graph/paired.py" "$out/recheck" --run --vulkan-repeat > "$out/recheck/summary.csv"
bash benchmarks/run.sh --gpu > "$out/after.out"
bash benchmarks/run.sh --gpu > "$out/repeat.out"
bash benchmarks/run.sh --gpu-controls "$out/controls"
```

For each intermediate experiment use a separate copy of the 7I sources. Apply `patch -p1 < docs/data/vrx-7i/first/recorder.patch` or the corresponding patch in `tuned` or `expanded` before the paired build. The patches apply only to the library. Recompute the published summaries without a GPU using the following commands. Each frame identifies a zero-based window row. The first 32 records per window are warm-up.

```bash
set -euo pipefail
probe=benchmarks/vrx/gpu
data=docs/data/vrx-7i
for series in first tuned expanded paired vulkan recheck; do
    flags=()
    if [[ $series == vulkan || $series == recheck ]]; then flags+=(--vulkan-repeat); fi
    python3 -B "$probe/graph/paired.py" "$data/$series" "${flags[@]}" | cmp - "$data/$series/summary.csv"
done
python3 -B "$probe/asteroids/measure.py" "$data/asteroids" | cmp - "$data/asteroids/summary.csv"
```
