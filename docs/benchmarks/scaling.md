# GPU scaling and timing boundaries

[Benchmark index and measurement boundaries](../benchmarks.md)

## Milestone 6G.1 GPU scaling and measurement boundaries

**The largest cost at 100k unique inputs was recording SDL commands during replay.** It took 14.80 / 14.81 ms in two continuous runs. Vulkan measured 2.19 ms of GPU work per frame. The identical scene rendered the same instance count with one draw and sustained 279 / 276 completed frames per second versus 43 / 43 for unique geometry. No VRX algorithm, execution policy or resource contract changed.

### Reproducing the draw measurements

2026-12-16, code at `344ea8c` plus the test changes here. `a08c9be` changed the roadmap only. Linux 7.3.0-15-generic x86-64, Ryzen 7 7800X3D (8 cores, 16 threads), GeForce RTX 5080, NVIDIA 620.73.04, SDL 3.5.0 Vulkan with debug mode off. GPU in use by the desktop, OS thread placement, no fixed clocks. GCC 15.3.0, GNU C11, `-O2 -Wall -Wextra -Werror -pthread`, normal compiler clocks. The [runner](../../benchmarks/run.sh) builds a temporary Bake application from the same translation units and headers as the other tests. Its explicit `-O2` follows Bake's debug defaults, without LTO. The [fragment shader](../../benchmarks/support/shaders/vrx_gpu_scaling.frag) uses glslc (shaderc 2026.3-1, SPIR-V 1.0). Run from the repository root with [Vulkan and display access](../../benchmarks/README.md#gpu-scaling). Use fresh directories.

```sh
# Before editing, on the 6F source tree
bash benchmarks/run.sh --gpu-controls /tmp/vrx-before
bash benchmarks/run.sh > /tmp/vrx-before.csv

# With the scaling harness
bash benchmarks/run.sh --gpu-scaling /tmp/vrx-scaling
bash benchmarks/run.sh --gpu-controls /tmp/vrx-controls
bake rebuild
bake rebuild -r
bake run examples/triangle -- --frames 4
bash benchmarks/run.sh --gpu > /tmp/vrx-gpu.log
bash benchmarks/run.sh --extended > /tmp/vrx-extended.csv
python3 -B benchmarks/tools/vrx_percentiles.py /tmp/vrx-extended.csv
```

[8,080 scaling samples](../data/vrx-6g1/scaling/samples.csv.gz) and [80 summaries](../data/vrx-6g1/scaling/percentiles.csv). Launch order was latency, throughput, throughput, latency, with a fresh process for each. For every scene and size, check one reference and one optimized image, warm three optimized frames, retain 101 optimized frames, then download the last result. No logging or readback inside the measured series. Independent nearest ranks 51, 96 and 100 give the median, P95 and P99. Each row in the tables uses the first run unless marked otherwise. Do not add independent percentiles.

| Field | Measurement |
|---|---|
| Prepare | Reserve and populate dynamic vertices, indices and matrices |
| Record | Obtain the encoder, select geometry, phase and material and encode all T1 packets on one thread |
| Compile | Entire inline compile call, including validation, ordering, table generation, copy planning and T2 emission |
| Validation, replay, submit | [6B probes](../../benchmarks/vrx/gpu/vrx_upload_times.c) around backend T2 validation while mapped, SDL command recording and the SDL submit call returning a fence |
| Slot wait, CPU | Wait call on the earlier use of the slot. CPU spans backend begin through successful submit including that wait, all preceding stages, mapping, setup, command acquisition and accounting |
| Completion wait, latency | In serialized runs only, explicitly wait for the **current** submitted slot's fence. Latency spans just before begin through this wait returning. The backend still releases fences and retires pins on reuse |
| GPU | [Vulkan timestamp pair](../../benchmarks/support/gpu/vrx_gpu_time.c) from top to bottom of the same command buffer, including copies, render and device scheduling. Query results are read after device completion. GPU and CPU time can overlap |
| Completion interval, FPS | In continuous runs only, use all three slots with ordinary reuse waits. Subtract consecutive Vulkan bottom timestamps starting with the last warm-up. Divide 101 by the sum of those 101 intervals in seconds. This includes queue gaps. CPU submit-to-submit intervals give a separate rate within 0.12% in all 40 groups |

The [checker](../../benchmarks/tools/vrx_gpu_scaling.py) pairs every render buffer by frame number, including verification and warm-up. It checks copy counts and bytes against native regions, T2 draw and instance totals against intercepted `vkCmdDrawIndexed` calls and material runs against independent per-material counts. CPU stages must fit inside the CPU interval. CPU plus completion wait must fit inside latency. Unmeasured fields are `NA`. The current-fence wait includes host wake-up and queue delay. It never substitutes for GPU execution.

### Matched 6A draws

The original 64 × 64 grid, demo shaders, 800 × 600 offscreen target, shared staging, three slots, timings and 101-sample groups remain intact. Each optimized frame has 4,096 instances and three copies totaling 598,016 B. All 2,424 rows of the complete control series matched the archived counts, transfer sizes, command bytes and peaks in each new capture. [6A observations](../data/vrx-6a/gpu/samples.csv.gz) and [summary](../data/vrx-6a/gpu/percentiles.csv), [unchanged observations](../data/vrx-6g1/before/samples.csv.gz) and [summary](../data/vrx-6g1/before/percentiles.csv), [final observations](../data/vrx-6g1/controls/samples.csv.gz) and [summary](../data/vrx-6g1/controls/percentiles.csv).

Times in µs. GPU and CPU cells give median / P95. CPU ends at submission.

| Control | Draws | 6A GPU | Unchanged GPU | Final GPU | Final GPU repeat | 6A CPU | Final CPU | Final CPU repeat |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Batched | 1 | 36.03 / 52.74 | 36.26 / 52.74 | 35.78 / 54.56 | 36.00 / 54.37 | 200.30 / 210.12 | 133.48 / 142.76 | 132.53 / 139.56 |
| Unique | 4,096 | 104.77 / 120.45 | 105.31 / 114.43 | 105.34 / 121.41 | 105.09 / 115.97 | 827.62 / 843.21 | 711.49 / 1,157.33 | 703.99 / 729.54 |
| Four phases | 4 | 36.32 / 54.37 | 37.12 / 54.43 | 36.48 / 53.54 | 36.35 / 52.86 | 216.29 / 224.98 | 142.54 / 179.46 | 140.39 / 152.15 |

First-run CPU medians fell 33%, 14% and 34% from 6A. Compilation fell from 86.97 to 26.73, 230.41 to 131.43 and 104.27 to 34.84 µs respectively. This gain was already present before the harness changes. GPU medians moved less than 1%. The elevated unique CPU P95 did not persist on repeat. There is no evidence here of a comparable GPU speedup.

The 6A CSV retained no pixels. For a direct comparison, we rebuilt the 6A source and captured the three images per grid again, outside timing. All nine current images matched the nine historical renders byte for byte, including all 4,096 centers. Each 1,920,000-byte image had SHA-256 `f8f71e0c03f038c81586a09e8607411bdc7785c9f64298e009c513bdd3b70db0`. Reproduce the comparison in disposable copies with the first three scenes only.

```sh
set -euo pipefail
tmp=$(mktemp -d)
mkdir "$tmp/old" "$tmp/current"
git archive 9e80722 vendor/vrx apps/demo1/src tests | tar -x -C "$tmp/old"
cp -R --parents vendor/vrx/{include,src} benchmarks/vrx/gpu support/rendering "$tmp/current"
for tree in old current; do
    (
        cd "$tmp/$tree"
        if [ "$tree" = old ]; then
            source=tests/vrx_gpu_controls.c
            shared=()
        else
            source=benchmarks/vrx/gpu/vrx_gpu_controls.c
            shared=(vendor/vrx/src/backend/*.c)
        fi
        sed -i '/const uint32_t \*pixels =/a\        if (s->kind <= PHASES) CHECK(fwrite(pixels, 4, PIXELS, stdout) == PIXELS);' "$source"
        sed -i 's/i < (experiment ? SDL_arraysize(experiments) : SDL_arraysize(scenes))/i < 3/;s/i < SDL_arraysize(scenes)/i < 3/; s/printf("frame=/fprintf(stderr, "frame=/' "$source"
        cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include "$source" "${shared[@]}" vendor/vrx/src/{*,recording/*,resources/*,compiler/*,backend/sdlgpu/*}.c $(pkg-config --cflags --libs sdl3) -o check
        ./check > images 2>frames.log
        test "$(wc -c < images)" = 17280000
        split -b 1920000 images image-
        sha256sum image-*
    )
done
cmp "$tmp/old/images" "$tmp/current/images"
```

### Scaling results

The [new grid](../../benchmarks/vrx/gpu/vrx_gpu_scaling.c) uses 40 × 25, 125 × 80, 250 × 200 or 400 × 250 triangles. Every input has one distinct transform and one visible center. A single opaque clear/store pass targets the same resolution without swapchain acquisition or presentation. Each input supplies 60 vertex, 6 index and 64 matrix bytes, plus a generated 16-byte instance record. All five scenes upload equal bytes, including intentionally redundant geometry for shared meshes. All use the same sampled shader. These inputs differ from 6A in shader, geometry colors, grid, budgets and preparation loop. Use only the preceding table for historical GPU comparisons.

| Scene | Geometry and state |
|---|---|
| Identical | One indexed slice, texture and phase |
| Unique | Different vertex and index slices per input, one texture |
| Materials | Shared geometry, 256 sampled one-texel textures with one common sampler. Select by the high byte of sequence × 2,654,435,761 modulo 2³² |
| Mixed | Same 256 materials. Every tenth input has its own mesh. Shared runs split around these meshes after material ordering |
| Phases | Shared geometry and texture, phase = sequence modulo four, one physical pass |

The reference issues one indexed draw per input and N + 3 copies. Optimized frames issue three copies for 146 × N useful bytes, with N instances regardless of draw count. Each of the 240 readbacks checked all center colors against the expected texture and mesh shade. The 160 optimized images also matched their reference across all 480,000 pixels. Mesh shades repeat every 255 slices. The grid checks visibility and binding selection, with separate CPU regression tests for exact identity and ordering.

Median / P95 in **ms**. GPU is from continuous runs. Latency and completion wait are from serialized runs. FPS gives aggregate completed frames per second in run 1 / repeat.

| Scene | Inputs | Vulkan draws | GPU | Completion wait | Latency | Completion interval | FPS |
|---|---:|---:|---:|---:|---:|---:|---:|
| Identical | 1k | 1 | 0.013 / 0.013 | 0.070 / 0.079 | 0.112 / 0.124 | 0.042 / 0.051 | 23,553.0 / 24,009.8 |
| Unique | 1k | 1,000 | 0.032 / 0.034 | 0.095 / 0.103 | 0.271 / 0.290 | 0.175 / 0.185 | 5,691.9 / 5,638.1 |
| Materials | 1k | 256 | 0.016 / 0.018 | 0.078 / 0.083 | 0.190 / 0.201 | 0.115 / 0.120 | 8,688.8 / 8,716.6 |
| Mixed | 1k | 408 | 0.021 / 0.022 | 0.085 / 0.098 | 0.223 / 0.303 | 0.139 / 0.148 | 7,142.7 / 7,166.3 |
| Phases | 1k | 4 | 0.013 / 0.014 | 0.075 / 0.080 | 0.116 / 0.128 | 0.044 / 0.049 | 16,963.8 / 16,367.8 |
| Identical | 10k | 1 | 0.086 / 0.089 | 0.143 / 0.200 | 0.469 / 0.536 | 0.362 / 0.390 | 2,769.9 / 2,720.0 |
| Unique | 10k | 10,000 | 0.246 / 0.259 | 0.330 / 0.343 | 2.078 / 2.142 | 1.849 / 1.928 | 541.5 / 542.4 |
| Materials | 10k | 256 | 0.081 / 0.091 | 0.143 / 0.158 | 0.557 / 0.611 | 0.454 / 0.487 | 2,195.4 / 2,193.9 |
| Mixed | 10k | 2,202 | 0.109 / 0.118 | 0.178 / 0.189 | 0.904 / 1.032 | 0.786 / 0.824 | 1,270.0 / 1,284.4 |
| Phases | 10k | 4 | 0.081 / 0.090 | 0.144 / 0.192 | 0.492 / 0.563 | 0.391 / 0.426 | 2,546.2 / 2,563.0 |
| Identical | 50k | 1 | 0.303 / 0.313 | 0.384 / 0.444 | 1.973 / 2.057 | 1.804 / 1.885 | 554.2 / 552.4 |
| Unique | 50k | 50,000 | 1.165 / 1.179 | 1.261 / 1.594 | 10.998 / 11.664 | 9.805 / 10.405 | 101.2 / 100.7 |
| Materials | 50k | 256 | 0.311 / 0.319 | 0.388 / 0.436 | 2.148 / 2.214 | 1.971 / 2.071 | 501.8 / 498.6 |
| Mixed | 50k | 10,206 | 0.458 / 0.471 | 0.544 / 0.599 | 4.249 / 4.568 | 3.892 / 3.983 | 256.9 / 257.1 |
| Phases | 50k | 4 | 0.306 / 0.315 | 0.380 / 0.433 | 2.086 / 2.390 | 1.905 / 1.944 | 524.4 / 518.5 |
| Identical | 100k | 1 | 0.584 / 0.594 | 0.667 / 0.726 | 3.894 / 4.299 | 3.587 / 3.656 | 278.7 / 276.3 |
| Unique | 100k | 100,000 | 2.187 / 2.395 | 2.335 / 2.483 | 25.396 / 26.207 | 23.105 / 24.151 | 43.0 / 43.1 |
| Materials | 100k | 256 | 0.593 / 0.610 | 0.682 / 0.709 | 4.117 / 4.204 | 3.853 / 3.926 | 259.6 / 257.8 |
| Mixed | 100k | 20,204 | 0.901 / 0.919 | 0.975 / 1.005 | 8.246 / 8.426 | 7.729 / 7.932 | 129.1 / 128.5 |
| Phases | 100k | 4 | 0.588 / 0.600 | 0.669 / 0.681 | 4.063 / 4.116 | 3.803 / 3.861 | 261.8 / 260.2 |

Continuous CPU measurements in **µs**, median / P95. The total is measured through submission. The CSV also reports every stage in the serialized runs.

| Scene | Inputs | Prepare | Record | Compile | Backend validation | SDL replay | Submit | Slot wait | Total CPU |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Identical | 1k | 9.28 / 13.06 | 13.82 / 14.52 | 7.02 / 8.59 | 3.67 / 3.82 | 3.15 / 4.97 | 1.98 / 2.38 | 0.25 / 0.30 | 41.45 / 51.16 |
| Unique | 1k | 9.11 / 9.79 | 13.60 / 14.33 | 31.50 / 33.62 | 27.05 / 28.90 | 86.84 / 95.32 | 2.21 / 2.38 | 0.31 / 0.33 | 174.60 / 185.58 |
| Materials | 1k | 9.06 / 9.60 | 13.62 / 14.19 | 12.86 / 13.38 | 8.46 / 8.83 | 64.41 / 68.28 | 2.18 / 2.52 | 0.94 / 1.00 | 114.63 / 119.26 |
| Mixed | 1k | 9.02 / 9.63 | 13.53 / 13.71 | 18.50 / 20.19 | 12.88 / 14.56 | 77.92 / 85.37 | 2.27 / 2.54 | 0.94 / 1.00 | 138.00 / 147.62 |
| Phases | 1k | 9.06 / 9.57 | 13.44 / 13.71 | 9.42 / 9.98 | 3.72 / 3.81 | 3.38 / 3.56 | 2.02 / 2.33 | 0.26 / 0.31 | 43.48 / 47.87 |
| Identical | 10k | 113.62 / 122.03 | 133.08 / 138.03 | 66.61 / 71.27 | 33.99 / 35.69 | 4.48 / 4.63 | 2.41 / 2.58 | 0.34 / 0.37 | 358.26 / 376.76 |
| Unique | 10k | 123.35 / 129.44 | 133.67 / 138.88 | 330.97 / 346.06 | 286.49 / 298.58 | 967.00 / 999.97 | 3.11 / 6.27 | 0.46 / 0.76 | 1,849.47 / 1,908.20 |
| Materials | 10k | 121.28 / 126.92 | 133.54 / 139.65 | 84.61 / 90.24 | 39.34 / 42.46 | 67.25 / 71.13 | 2.54 / 3.15 | 0.98 / 1.09 | 453.83 / 469.76 |
| Mixed | 10k | 123.81 / 129.07 | 133.50 / 137.80 | 182.17 / 189.07 | 92.33 / 96.91 | 248.95 / 256.26 | 2.69 / 3.55 | 1.02 / 1.17 | 788.33 / 806.92 |
| Phases | 10k | 119.29 / 125.80 | 132.97 / 138.85 | 92.02 / 100.57 | 35.50 / 37.59 | 4.82 / 8.34 | 2.48 / 3.27 | 0.34 / 0.44 | 391.17 / 407.37 |
| Identical | 50k | 615.76 / 638.13 | 667.13 / 673.54 | 340.40 / 351.77 | 169.56 / 180.58 | 4.95 / 11.55 | 2.58 / 4.61 | 0.37 / 0.69 | 1,806.16 / 1,829.18 |
| Unique | 50k | 608.04 / 628.20 | 674.94 / 681.03 | 1,581.12 / 1,621.86 | 1,376.05 / 1,470.43 | 5,558.23 / 6,011.39 | 4.82 / 7.82 | 0.98 / 1.36 | 9,808.43 / 10,408.61 |
| Materials | 50k | 617.03 / 641.66 | 668.02 / 674.12 | 415.53 / 433.27 | 185.42 / 200.95 | 76.94 / 84.00 | 3.12 / 5.36 | 1.05 / 1.33 | 1,975.31 / 2,016.98 |
| Mixed | 50k | 615.84 / 636.39 | 667.07 / 677.64 | 970.66 / 998.55 | 461.26 / 469.90 | 1,167.30 / 1,223.30 | 3.88 / 6.89 | 1.26 / 1.54 | 3,890.82 / 3,952.95 |
| Phases | 50k | 616.85 / 641.93 | 660.06 / 665.75 | 443.65 / 458.51 | 169.71 / 180.30 | 5.38 / 12.55 | 3.01 / 5.20 | 0.37 / 0.65 | 1,904.64 / 1,940.15 |
| Identical | 100k | 1,225.07 / 1,273.81 | 1,331.62 / 1,346.32 | 668.94 / 694.12 | 341.94 / 355.74 | 5.61 / 12.56 | 2.98 / 5.45 | 0.42 / 0.70 | 3,584.56 / 3,644.16 |
| Unique | 100k | 979.51 / 1,267.39 | 1,342.84 / 1,455.35 | 3,203.48 / 3,292.56 | 2,744.69 / 2,878.00 | 14,802.43 / 15,311.79 | 8.56 / 13.12 | 2.20 / 4.12 | 23,110.31 / 24,082.38 |
| Materials | 100k | 1,229.33 / 1,283.69 | 1,335.34 / 1,346.72 | 816.32 / 850.63 | 378.00 / 397.65 | 78.70 / 83.70 | 3.23 / 4.42 | 1.12 / 1.20 | 3,849.99 / 3,914.33 |
| Mixed | 100k | 1,228.80 / 1,272.03 | 1,334.42 / 1,369.66 | 1,917.34 / 1,969.83 | 895.92 / 932.02 | 2,327.65 / 2,396.38 | 4.49 / 6.88 | 1.41 / 1.75 | 7,730.95 / 7,883.80 |
| Phases | 100k | 1,240.98 / 1,282.22 | 1,320.87 / 1,335.09 | 875.32 / 896.95 | 343.64 / 365.78 | 5.44 / 6.94 | 3.01 / 5.39 | 0.39 / 0.65 | 3,800.92 / 3,847.07 |

100k continuous medians normalized by input. Each input uses 80 B T1. Peak follows the [occupied memory definition](../../vendor/vrx/README.md#measurements).

| Scene | Record ns/input | Compile ns/input | Inputs/draw | T2 B | T2 B/draw | Peak B |
|---|---:|---:|---:|---:|---:|---:|
| Identical | 13.32 | 6.69 | 100,000.00 | 272 | 272.00 | 25,931,632 |
| Unique | 13.43 | 32.03 | 1.00 | 6,800,204 | 68.00 | 36,331,528 |
| Materials | 13.35 | 8.16 | 390.62 | 11,492 | 44.89 | 25,952,032 |
| Mixed | 13.34 | 19.17 | 4.95 | 1,370,452 | 67.83 | 28,029,120 |
| Phases | 13.21 | 8.75 | 25,000.00 | 332 | 83.00 | 25,932,004 |

### Scaling interpretation and limits

- **Unique.** Replay rose from 86.84 µs at 1k to 14.80 ms at 100k, about 87 to 148 ns per draw. At 100k the median of replay's per-frame CPU share was 64%. Backend validation and compilation also grew with draws. The 8.56 µs submission call and 2.20 µs slot wait were small. This identifies the cost of constructing SDL commands, without attributing it to a particular driver operation.
- **Identical and phases.** In both cases the record loop and data preparation together accounted for about 68–71% of CPU time at 100k. GPU time still grew from about 13 µs to 0.59 ms with increasing transfer bytes and vertex work. Four phases increased compilation from 669 to 875 µs. They retained four draws without four render passes.
- **Materials and mixed.** With 256 texture binds, total replay took 64 µs at 1k and 79 µs at 100k. The latter is about 2% of CPU time. In mixed frames 10,000 distinct slices split runs into 20,204 draws. Replay reached 2.33 ms and compilation 1.92 ms. This mixture sustained about half the material-only rate. Texture size and shader complexity were deliberately small.
- **Latency and throughput.** GPU execution was shorter than the CPU frame in all median comparisons. Continuous 100k unique completion spacing was 23.10 ms compared with 25.40 ms serialized latency. The two modes also changed preparation cost. For identical input, preparation was 1.23 ms continuous versus 0.81 ms serialized. The timings cannot isolate the cause. Short series are sensitive to pauses. At 1k four-phase, sample 46 had a 1.573 ms completion interval with only 13.47 µs of GPU execution. Aggregate FPS includes that pause.
- **Instrumentation.** A separate [throughput diagnostic](../data/vrx-6g1/counter.csv.gz) repeated the same Bake binary with the layer built with, without, without and with `-DVRX_BENCH_SCALING`. Both variants retained GPU timestamps, region checks and backend clocks. Native draw counts were unavailable in the off runs. Unique 100k replay medians were 15.159 / 14.772 / 15.101 / 14.782 ms, P95 15.456 / 15.343 / 15.553 / 15.330 ms. The difference reversed sign. We applied no correction. This does not isolate all clock and layer overhead.
- **Practical limits.** The 100k run fills the configured packet and reference request limits (100,003 requests). Per slot, 15 MiB staging mirrors 6 / 1 / 8 MiB vertex, index and storage budgets. The 14.6 MB payload fits across all three slots independently. The grid leaves as little as two pixels of horizontal spacing. Going higher requires revisiting capacities and the image oracle. Each process stays below the layer's 4,096 recording limit. No second architecture, display latency, isolated copy or rendering time, cache traffic or driver memory measurement is available. These are whole-buffer, single-threaded, offscreen results.

### 6G.1 regression checks

The [unchanged](../data/vrx-6g1/unchanged-standard.csv) and [final](../data/vrx-6g1/standard.csv) standard CPU series matched [6F](../data/vrx-6f/standard.csv) across all 32 rows for commands, transfer counts, T1, T2 and peaks. [M5](../data/vrx-milestone-5.csv) matched except for 12 additional peak bytes in optimized mixed 16 MiB, already present in 6F. The 22 shared [M1](../data/vrx-baseline.csv) rows retained draws, instances and useful payload. Optimized one-worker medians in ns, five trials after warm-up, [historical boundaries](../benchmarks.md#sources-and-measurement-boundaries). These SDL doubles stop at compilation.

| Scene | M1 | M5 | 6F | Unchanged | Final |
|---|---:|---:|---:|---:|---:|
| Empty | 160 | 632 | 641 | 641 | 641 |
| One draw | 350 | 872 | 812 | 821 | 821 |
| Identical 100k | 3,243,440 | 4,338,200 | 2,088,947 | 2,080,922 | 2,163,606 |
| Unique 100k | 7,354,486 | 7,606,117 | 4,295,083 | 4,360,746 | 4,453,750 |
| Materials 100k | 3,996,490 | 5,942,062 | 2,208,641 | 2,256,250 | 2,344,024 |

Large five-trial times rose 4–6% from 6F despite unchanged library code. Empty and one-draw totals still exceed M1. These short series cannot establish a new regression. All eight CPU suites, 808 extended observations, both Bake rebuilds, installed header comparisons and standalone compilation, four demo frames, Clang warning and analysis checks, ASan, UBSan, leak detection, formatting, Bash syntax, strict mypy, SPIR-V validation and Doxygen passed. The original 808-frame 6D depth regression passed with the shared pipeline setup. The demo matched all 480,000 pixels. [Twelve paced frames](../data/vrx-6g1/demo.csv) gave 8,848 ns GPU and 15.86 ms CPU medians including startup, compared with 9,152 ns / 16.58 ms in 6F and 10,048 ns / 15.19 ms in M1.

The [6G.2 comparison](staging.md#milestone-6g2-upload-strategies-and-staging-budgets) retains both synchronization modes, independent native counters and the [6B controls](allocation.md#6b-controls-for-6g). Whole-buffer time cannot isolate bandwidth.
