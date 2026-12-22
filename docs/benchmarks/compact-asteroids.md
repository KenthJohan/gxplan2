# Compact asteroid data and integrated verification

Milestone 7H.4, verified 2026-12-22 at `33e85b4`.
[Example](../../examples/flecs_render_graph/) · [Draw contract](../../vendor/vrx/README.md#draw-contract) · [Benchmark index](../benchmarks.md)

On RTX 5080 the compact layout preserved the [7G scene](asteroids.md) and cut per-frame transfers by 48 B per asteroid on both backends. At 96 bodies extraction was faster but completed throughput varied. At 512 the median paired FPS gain ranged from 5.4% to 7.6% across roots and backends. An independent [Radeon comparison](#cross-device-projection) found small color differences.

## Representation and projection

The [paired build](../../benchmarks/vrx/gpu/asteroids/build.sh) takes the matrix example and its rendering assets from `79c87b0`, after [7H.3](instance-addressing.md#group-verification). Both examples link the same working VRX objects. This holds allocation, byte addressing, selection checks, draw grouping, scene and camera fixed. Both vertex shaders fetch the reference at the uniform base plus the hardware instance ID. They divide its absolute payload byte offset by their own stride.

[Extraction](../../examples/flecs_render_graph/src/field.c) stores the world center and the first axis scaled by size in one aligned 16 B record. This preserves the matrix control's CPU sine and cosine. The [vertex shader](../../support/rendering/shaders/asteroids.vert) forms the perpendicular axis and scales both axes and the center by the view. For drawable aspect *a*, the [example](../../examples/flecs_render_graph/src/main.c) uses *y* = min(1, *a* / 1.6) and *x* = *y* / *a*. Vertex location 2 carries this pair on each of 17 mesh vertices. The [arrow dispatch](../../support/rendering/shaders/arrows.comp) reads the same pair from the motion header and projects the same world centers. Its offsets and lengths are in 32-bit words. Both shader inputs stay within their declared graph ranges.

The first shader left intermediate rounding unconstrained. [Against the matrix image](../data/vrx-7h4/asteroids/precision.csv) the optimized SDL scene differed in one byte at 96 bodies, nine at 512 and two at the tall size. Marking the projected columns and centers `precise` preserves separately rounded products. All 22 paused captures then matched exactly. Reproduce the rejected variant in a disposable tree by removing `precise` in the two shaders and [regenerating their headers](../../support/rendering/README.md). The window probe saves the BGRA files before reporting the mismatch.

## Images and live work

The [unchanged probe](../data/vrx-7h4/asteroids/before.csv) reproduced the [7G hashes](../data/vrx-7g/paused.csv). With synchronization validation, the [extended probe](../../benchmarks/vrx/gpu/asteroids/controls.c) ran 24 steps of seven attempts for each layout, backend and compile mode. All 1,344 attempts passed. Each process skipped acquisition on attempt four, transferred zero bytes on that attempt, submitted the next frame and reused all three slots. The skip retained the compiled plan. Inspection was toggled off and back on. Motion resumed after the deterministic comparisons and the next pause froze the new image.

The [checker](../../benchmarks/vrx/gpu/asteroids/compare.py) required byte equality with the optimized SDL matrix client area for every paused step. It separately checked body centers, arrow colors, tails, shafts and tips against projected orbits. The [seven scene and overlay pairs](../data/vrx-7h4/asteroids/paused.csv) cover 16, 80, 96, 112 and 512 bodies at 1120 × 700 and 96 at 1280 × 600 and 700 × 900. Returning to the original population and size restored both images. Only the test window was read.

Both roots recorded two draws and declared three groups. The scene emitted one draw and no dispatch. The overlay emitted two draws and a dispatch, with two read-after-write dependencies into the overlay. At 96 bodies the GPU writes 17,280 B of arrow vertices when visible. The 92,160 B allocation remains registered with either root.

## Cross-device projection

On 2026-12-22 an independent check of `33e85b4` compared each paused BGRA image with the matrix layout on the same device, backend and compile mode. The original compact shader matched all 56 RTX images. On the integrated Radeon (RADV 26.2.4) it differed in 16 of 28 native Vulkan images. Both compile modes gave the same results. Each affected pixel changed by one unit in one color channel. No pixel changed between background and foreground.

| Radeon Vulkan, 1120 × 700 | Scene pixels changed | Overlay pixels changed |
|---|---:|---:|
| 16 bodies | 0 | 0 |
| 80, 96 or 112 bodies | 2 | 2 |
| 512 bodies | 26 | 23 |

Both other extents matched at 96 bodies. In [separate optimized Vulkan checks](../data/vrx-7h4/projection/variants.log) at 96 and 512 bodies, enabling `AFFINE_XY` in the [matrix control](../../support/rendering/shaders/triangle.vert) reproduced the compact images. Marking the compact shader's final affine sum `precise` left the Radeon differences intact and changed one byte per RTX image. The final expression matters even with separately rounded projected columns.

The experimental variant (`as_mat4`) kept the 16 B body and the three `precise` products. It replaced only the assignment to `gl_Position` in the [compact shader](../../support/rendering/shaders/asteroids.vert) and [regenerated the header](../../support/rendering/README.md). It matched the matrix control in all 84 comparisons. The [follow-up](../../TODO.md#follow-up-from-7h4) covers integration, regression testing and timing. The frame costs below apply to the original shader.

```glsl
mat4 m = mat4(vec4(x, 0, 0), vec4(y, 0, 0), vec4(0, 0, 1, 0), vec4(center, 0, 1));
gl_Position = m * vec4(position, 0.0, 1.0);
```

The [comparison rows and image hashes](../data/vrx-7h4/projection/comparison.csv) cover the seven paused cases, both roots (0 scene, 1 overlay) and both modes (0 optimized, 1 reference) on Radeon Vulkan, RTX Vulkan and RTX SDL GPU. `changed_pixels`, `changed_bytes` and `max_delta` compare the original compact shader with the matrix control. `background_flips` counts pixels that matched the top-left background color in only one image. `candidate_bytes` counts differing bytes for the experimental shader.

The sweep used the [build below](#reproduction) and a temporary version of the [offscreen probe](../../benchmarks/vrx/gpu/asteroids/timing.c) with the target extent and renderer mode set per case. Each fresh process received a pixel-size event before the pause and population keys. It ran 32 warm-ups and four frames under synchronization validation, drained the device and saved the last image. This checks fixed extents. The window probe above covers live resizing. With RADV forced on the NVIDIA desktop, the SDL GPU probe failed during device creation or window claim, leaving [Radeon presentation](../../TODO.md#follow-ups-from-6k) unverified.

To reproduce the 96-body scene with the unmodified probe at `33e85b4`, run from the repository root. On the tested RADV driver, `cmp -l` prints two differences at byte positions 1,207,870 and 2,250,486. Identical images produce no output.

```bash
set -euo pipefail
out=$(mktemp -d)
bash benchmarks/vrx/gpu/asteroids/build.sh "$out/pair"
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json
export SDL_VIDEO_DRIVER=x11 FRAMES=4
export VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_VALIDATE_SYNC=1
for layout in matrix compact; do
    KEYS=' v' CAPTURE="$out/$layout.bgra" "$out/pair/time-$layout" --vulkan --frames 1 > "$out/$layout.log"
done
cmp -l "$out/matrix.bgra" "$out/compact.bgra"
```

## Native transfers

The [native counters](../../benchmarks/support/gpu/transfers.h) checked every submitted frame on SDL GPU and Vulkan. Selecting the scene still transfers the extracted motion. Optimized compilation joins the body and motion requests and leaves the generated table separate after an 8 B alignment gap. The gap contributes no transfer bytes. Reference compilation emits all three regions. Both layouts keep one 16 B reference per instance.

| Per frame | Matrix 96 | Compact 96 | Matrix 512 | Compact 512 |
|---|---:|---:|---:|---:|
| Body payload | 6,144 | 1,536 | 32,768 | 8,192 |
| Velocities | 768 | 768 | 4,096 | 4,096 |
| Projection in motion header | 8 | 8 | 8 | 8 |
| Generated references | 1,536 | 1,536 | 8,192 | 8,192 |
| Useful and transferred B | 8,456 | 3,848 | 45,064 | 20,488 |
| Optimized compiler peak B, scene | 9,408 | 4,800 | 46,016 | 21,440 |
| Optimized compiler peak B, overlay | 9,972 | 5,364 | 46,580 | 22,004 |

This reduces payload by 75% and transfers by 54.5% at 96. T1 stays at 216 B for two inputs. Optimized T2 stays at 228 B for the scene and 476 B with the overlay. The reported working peak drops by exactly the payload difference. The configured frame capacities and the [reservation and selection metadata](instance-addressing.md#independent-selection-cost) stay fixed.

Mesh setup is separate. The [matrix](../data/vrx-7h4/asteroids/matrix-sdl-0.log) and [compact](../data/vrx-7h4/asteroids/compact-sdl-0.log) vertex buffers are 340 and 476 B. Both upload 102 B of indices padded to 104 B, for 444 and 580 B at startup. Each changed projection costs one synchronous 476 B replacement on the compact path, observed on attempts 113, 127 and 141. Existing frames retain their previous mesh through retirement. This choice suits a small mesh and infrequent aspect changes. A moving camera would need a separate comparison.

## Paired frame cost

The [timing probe](../../benchmarks/vrx/gpu/asteroids/timing.c) runs the paused example offscreen at 1120 × 700 in optimized mode with graph inspection disabled. Each fresh process runs 32 warm-ups, drains the device, renders continuously and drains again. The final image, converted to BGRA for Vulkan, matched the visible matrix control in all 160 processes. The [sample checker](../../benchmarks/vrx/gpu/asteroids/measure.py) verifies the final hash for each window and the work, native upload volume and region count of every frame including warm-ups. Even rounds reverse the whole order including backend, population, root and layout.

| Measurement | Boundary |
|---|---|
| Extract | Flecs query iteration and writing bodies and velocities inside `field_extract` |
| Compile | VRX `compile_ns`, including compiler checks, scheduling, table creation and emission |
| Validate | Wall time in `vrx_validate_commands` at submission, excluding native replay |
| CPU frame | Renderer begin through submission, including slot waits and the three intervals above |
| GPU | [Command-buffer timestamps](../../benchmarks/support/gpu/vrx_gpu_time.c) including copies, rendering and live compute |
| Completed FPS | Measured frames divided by continuous wall time through the final drain, including per-frame statistics and sample storage |
| Process CPU | All process threads over that same window, divided by measured frames |

The table gives matrix → compact. Microseconds are medians of four window medians. FPS values are medians of four completed rates. The last column takes the median of the four within-round percentage changes, so it can differ in sign from the ratio of the two rate medians.

| Backend · bodies · root | Extract µs | Compile µs | Validate µs | CPU frame µs | GPU µs | Completed FPS | Paired Δ |
|---|---:|---:|---:|---:|---:|---:|---:|
| SDL 96 scene | 1.348 → 0.897 | 1.473 → 1.478 | 0.341 → 0.351 | 9.26 → 8.74 | 5.98 → 5.76 | 81,818 → 80,536 | −1.81% |
| SDL 96 overlay | 1.493 → 0.962 | 1.758 → 1.743 | 0.436 → 0.466 | 13.05 → 12.43 | 13.38 → 12.83 | 49,736 → 50,391 | +1.42% |
| Vulkan 96 scene | 1.277 → 0.887 | 1.468 → 1.463 | 0.345 → 0.346 | 8.26 → 7.87 | 6.43 → 6.30 | 75,050 → 74,772 | +0.69% |
| Vulkan 96 overlay | 1.413 → 0.957 | 1.733 → 1.773 | 0.441 → 0.466 | 13.00 → 12.18 | 14.59 → 14.58 | 45,903 → 45,846 | +0.25% |
| SDL 512 scene | 5.220 → 2.715 | 1.684 → 1.714 | 1.047 → 1.072 | 14.05 → 11.59 | 10.75 → 9.50 | 57,613 → 60,336 | +5.42% |
| SDL 512 overlay | 4.899 → 2.866 | 2.003 → 2.018 | 1.152 → 1.177 | 17.60 → 16.66 | 18.53 → 17.47 | 38,373 → 40,515 | +7.58% |
| Vulkan 512 scene | 5.225 → 2.781 | 1.713 → 1.713 | 1.042 → 1.042 | 13.21 → 10.84 | 10.93 → 9.66 | 57,585 → 60,935 | +6.23% |
| Vulkan 512 overlay | 5.666 → 2.826 | 2.044 → 1.969 | 1.157 → 1.162 | 21.05 → 22.52 | 20.85 → 19.60 | 35,761 → 37,778 | +6.15% |

The first six rounds used 501 measured frames. Windows lasted only 5.53–16.58 ms and one SDL 96 overlay pair differed by 73%. At 96 the paired scene / overlay changes were +1.05% / +6.45% on SDL and −3.01% / +1.90% on Vulkan. At 512 they were +11.21% / +5.03% and +6.72% / +6.11%. Retain these [frames](../data/vrx-7h4/asteroids/frames.csv.gz), [windows](../data/vrx-7h4/asteroids/windows.csv) and [percentiles](../data/vrx-7h4/asteroids/summary.csv) separately.

The table uses the longer repeat, 3,001 measured frames per window over 36.49–84.67 ms. The [frames](../data/vrx-7h4/asteroids/long-frames.csv.gz), [windows](../data/vrx-7h4/asteroids/long-windows.csv) and [nearest-rank P50/P95/P99](../data/vrx-7h4/asteroids/long-summary.csv) retain all four rounds. At 512 all 16 pairs improved completed throughput. Median process CPU per frame fell from 15.54–21.03 µs to 13.54–19.51 µs across these cases. CPU tails varied. On SDL 512 scene, median P95/P99 rose from 26.54/38.28 to 34.42/39.78 µs. On Vulkan 512 overlay the median CPU frame increased and P95/P99 changed from 40.73/52.29 to 44.38/51.54 µs despite higher FPS. At 96 even the longer windows showed mixed FPS changes.

These are instrumented results from one device without locked clocks or CPU affinity. CPU and GPU intervals overlap. The windows exclude simulation, events, mesh setup, resizing, presentation and readback. The GPU interval combines the savings in upload and storage reads with extra vertex attributes and shader arithmetic. It cannot isolate bandwidth or predict interactive frame pacing. The [7H.3 lookup investigation](../../TODO.md#81-execution-plans-and-lifetime-analysis) remains a separate workload.

## Graph control for 8.1

The [working graph audit](../../benchmarks/vrx/gpu/graph/current.sh) ran twice. Both runs reproduced the [52 audit rows](../data/vrx-7h4/graph/audit.csv) across 13 workloads, two backends and two modes, including commands, public schedules, full outputs, uploads, retirement and three portable traces. The rows, [shaders](../data/vrx-7h4/graph/shaders.sha256) and all previously recorded [hashes](../data/vrx-7h3/graph/outputs.sha256) matched 7H.3. The [new manifest](../data/vrx-7h4/graph/outputs.sha256) adds individual command and reference hashes. The historical comparison still converts byte offsets to matrix indices for [7H.1](command-validation.md#frozen-graph-control).

Use the unmodified matrix workload for 8.1. The [decoder](../../benchmarks/vrx/gpu/graph/audit.h) follows actual T2 graph work, base pushes and indexed draws. It checks each table range, original input, work ID, sequence, local ID and reserved word. Both backends produced identical files within each mode. The [stream format](../../benchmarks/vrx/gpu/graph/README.md#7h-control-for-81) uses the audit row sizes to delimit scenes.

| Mode | T2 bytes | Generated bytes | Decoded references |
|---|---:|---:|---:|
| 0 optimized | [1,500,212](../data/vrx-7h4/graph/0-commands.t2.gz) | [685,120](../data/vrx-7h4/graph/0-tables.records.gz) | [42,820](../data/vrx-7h4/graph/0-references.csv.gz) |
| 1 reference | [3,531,452](../data/vrx-7h4/graph/1-commands.t2.gz) | [685,120](../data/vrx-7h4/graph/1-tables.records.gz) | [42,820](../data/vrx-7h4/graph/1-references.csv.gz) |

Run on the same ICD and shader toolchain. Compare actual bytes within each mode. Review any changes in reported peak or retained capacities separately.

```bash
set -euo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
out=$(mktemp -d)
base=docs/data/vrx-7h4/graph
bash benchmarks/vrx/gpu/graph/current.sh "$out/graph"
for file in "$base"/*.gz; do
    cmp <(gzip -dc "$file") <(gzip -dc "$out/graph/$(basename "$file")")
done
cmp "$base/outputs.sha256" "$out/graph/outputs.sha256"
cmp "$base/shaders.sha256" "$out/graph/shaders.sha256"
diff -u "$base/audit.csv" "$out/graph/audit.csv"
```

## Shared checks

The [before](../data/vrx-7h4/before.csv), [after](../data/vrx-7h4/after.csv) and [repeat](../data/vrx-7h4/repeat.csv) explicit CPU controls preserved all 32 work, command size, peak and upload rows against the [7H.3 group repeat](../data/vrx-7h3/groups/cpu.csv). The [standard harness](../benchmarks.md#sources-and-measurement-boundaries) uses SDL doubles from begin through compilation, one warm-up and five trials per row or 101 for pairs. Median per-case elapsed ratios were 0.995 / 0.985 against the fresh control, 0.995 / 0.984 against the group repeat and 0.714 / 0.719 across 22 common [M1](../data/vrx-baseline.csv) cases. Setup and upload accounting changed since M1.

On repeat, optimized 100k unique draws on one worker took 13.64 ns to record and 29.47 ns to compile per input. Each draw used 80 B T1 and 68.00124 B T2. The compiler coalesced 100,001 requests to one copy with all 8 MB useful. For identical inputs four workers sped up recording 3.04×.

The [first](../data/vrx-7h4/after.log) and [second](../data/vrx-7h4/repeat.log) standard GPU runs matched all 480,000 pixels. Each of 12 timestamped frames per run transferred 148 B in three regions. Median GPU times were 9.296 / 9.104 µs against [9.040 / 8.976 µs at 7H.3](../data/vrx-7h3/groups/smoke.log) and [10.048 µs at M1](early.md#1-establish-correctness-and-performance-baselines). Four frames exceeded 17 µs in the first run and one in the repeat. CPU medians of 16.27 / 15.98 ms include presentation waits. The [isolated controls](../data/vrx-7h4/controls/percentiles.csv) retain [two runs of 101 samples per case](../data/vrx-7h4/controls/samples.csv.gz). The single 64 MiB upload took 2.135 / 2.111 ms of command-buffer time, about 29.3 / 29.6 GiB/s including fixed costs.

The [15 suites, GPU images and Vulkan recovery](../data/vrx-7h4/gpu.log), both modes at all eight placements on [RTX](../data/vrx-7h4/nvidia.log) and [integrated Radeon](../data/vrx-7h4/radeon.log), 75 Flecs cases and all three examples on both backends passed. Radeon coverage was offscreen placement only. The instance benchmark variants rebuilt at all four validator offsets. Installed headers matched, GCC and Clang 19 checks passed, and all embedded shaders regenerated identically and passed SPIR-V validation. Format, shell syntax, strict mypy, 17 external checks, the placement bucket test and Doxygen passed.

## Reproduction

Linux x86-64, Ryzen 7 7800X3D, RTX 5080 driver 620.73.04, SDL 3.5.0, Vulkan 1.4.357, GCC 15.3.0. Use GNU C11, `-O2 -Wall -Wextra -Werror -pthread`, GNU binutils, Git history including `79c87b0`, Python 3, glslc, glslangValidator, synchronization validation and a Bake debug Flecs installation under `~/bake3`. Standard GPU smoke uses Bake debug. The historical instance build also needs `../flecs` and GNU patch.

From the repository root, leave the X11 or XWayland client visible and untouched. It needs 32-bit BGRA pixels and room for 1280 × 600 and 700 × 900. Use fresh output directories. For the pre-change controls run `bash benchmarks/run.sh` and the original `asteroids/run.sh` at `79c87b0`. The current probe builds both layouts and retains the images used by the timed runs. The first 501-frame run used a fixed loop bound. The runner now selects that bound or 3,001 at launch.

```bash
set -euo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
out=$(mktemp -d)
probe=benchmarks/vrx/gpu/asteroids
data=docs/data/vrx-7h4/asteroids
bash "$probe/run.sh" "$out/asteroids"
sha256sum -c "$data/shaders.sha256"
(cd "$out/asteroids" && sha256sum -c -) < "$data/matrix.sha256"
cmp "$data/paused.csv" "$out/asteroids/paused.csv"
python3 -B "$probe/measure.py" "$out/asteroids" --run > "$out/asteroids/summary.csv"
python3 -B "$probe/measure.py" "$out/asteroids" --long --run > "$out/asteroids/long-summary.csv"
bake rebuild
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash examples/smoke.sh
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json bash vendor/vrx/tests/run.sh --placement
bash benchmarks/external/validation.sh "$out/build" instances > "$out/build.log"
for run in after repeat; do
    bash benchmarks/run.sh --gpu > "$out/$run.out"
    head -33 "$out/$run.out" > "$out/$run.csv"
    grep -E '^(frame|gpu_frame|images|timestamp_device)=' "$out/$run.out" > "$out/$run.log"
done
bash benchmarks/run.sh --gpu-controls "$out/controls"
```

Recheck the archived samples without a GPU. Each frame row refers to its zero-based window row. Pair the summary rows by round, backend, count and overlay before taking the median of `100 × (compact_fps / matrix_fps − 1)`.

```bash
set -euo pipefail
probe=benchmarks/vrx/gpu/asteroids
data=docs/data/vrx-7h4/asteroids
head -6 "$data/paused.csv" | cut -d, -f3- | cmp - "$data/before.csv"
cmp "$data/before.csv" docs/data/vrx-7g/paused.csv
python3 -B "$probe/measure.py" "$data" | cmp - "$data/summary.csv"
python3 -B "$probe/measure.py" "$data" --long | cmp - "$data/long-summary.csv"
```
