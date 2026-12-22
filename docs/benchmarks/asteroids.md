# Flecs render graph example

Milestone 7G, 2026-12-20, `b0fd12c` plus this change.
[Example and controls](../../examples/flecs_render_graph/) · [Graph contract](../../vendor/vrx/README.md#graph-compilation) · [Benchmark index](../benchmarks.md)

## Paused scene and root selection

The [probe](../../benchmarks/vrx/gpu/asteroids/controls.c) ran 18 steps of
seven frame attempts on each backend. It paused before the first tick,
switched the presentation root, changed the population while arrows were
hidden, toggled inspection, resumed and paused again. It injected a missing
image on attempt four. Both backends reported a skip and submitted the next
frame successfully. The [SDL GPU](../data/vrx-7g/sdl.log) and
[native Vulkan](../data/vrx-7g/vulkan.log) title changes matched.

Both draws were recorded on every frame. Each inspected overlay schedule
put the scene and dispatch before the overlay with two producer dependencies
and no explicit edges. Selecting the scene culled the overlay and dispatch.
The velocity slice still transferred at entry. A skipped frame retained
its plan counters and executed none of the work.

| 96 asteroids | Declared | Live | Emitted draws | Dispatches | Planned transfer |
|---|---:|---:|---:|---:|---:|
| [Scene](../data/vrx-7g/scene.png) | 3 | 1 | 1 | 0 | 8,456 B |
| [Overlay](../data/vrx-7g/overlay.png) | 3 | 3 | 2 | 1 | 8,456 B |

The [image check](../../benchmarks/vrx/gpu/asteroids/compare.py) compared
all 784,000 pixels in each of 16 paused pairs. All matched. Returning from
512 to 96 asteroids restored the original images exactly. At 16, 80, 96,
112 and 512 asteroids the check projected every initial orbit and velocity
independently. It found an asteroid at each center and arrow pixels at the
tail, two shaft positions and tip. Every changed pixel had an arrow color.
The [image digests](../data/vrx-7g/paused.csv) cover the raw 32-bit client images.
The captures sample the end of each step. After resuming, elapsed times
vary between processes, so the last two images check movement and pausing
within each backend only.

## Public API observations for 8.1

The [frame code](../../examples/flecs_render_graph/src/graph.c) supplies
geometry, counts and handles to both the draw packet and logical draw.
It reuses the recorded values to keep the declarations consistent. The
managed compile counters expose emitted work. Getting a live group count
requires building and freeing a second public schedule while the producer
versions are valid. Keep that analysis optional. A live count from the
compiler's final schedule could serve the title without publishing pairs.
This example measures no inspection timing.

The application owns the full 512-arrow allocation. Only its active prefix
is produced and consumed. At 96 asteroids that prefix is 17,280 B of a
92,160 B allocation. Selecting the scene removes the graph uses of the
prefix. The allocation remains registered and the 776 B motion input still
transfers. Keep these costs distinct in lifetime analysis.

## Shared controls

The [unchanged control](../data/vrx-7g/before.csv), [first run](../data/vrx-7g/after.csv)
and [repeat](../data/vrx-7g/repeat.csv) matched [7F.2](../data/vrx-7f2/repeat.csv)
on every work and storage field across 32 rows. The example changes no VRX
compiler or backend code. These are standard CPU control times in ms for
100k optimized inputs with one worker. The [M1 baseline](../data/vrx-baseline.csv)
shares 22 cases, with different [setup and transfer accounting](../benchmarks.md#sources-and-measurement-boundaries).

| Scene | M1 | 7F.2 | Before | First | Repeat |
|---|---:|---:|---:|---:|---:|
| Identical | 3.243 | 2.127 | 2.211 | 2.216 | 2.119 |
| Unique | 7.354 | 4.038 | 4.181 | 4.198 | 4.135 |
| Materials | 3.996 | 2.268 | 2.373 | 2.340 | 2.258 |

The [first](../data/vrx-7g/after.log) and [second](../data/vrx-7g/repeat.log)
standard smoke comparisons each matched 480,000 pixels. Twelve timestamped
command buffers per run transferred 148 B in three regions each. Both GPU
medians were 9.232 µs compared with 9.296 µs in the
[7F.2 repeat](execution.md#shared-checks) and 10.048 µs at
[M1](early.md#1-establish-correctness-and-performance-baselines).
CPU frame medians including waits were 13.30 and 16.61 ms. These
short runs time the standard demo and cannot quantify asteroid performance.

## Reproduction

Use `6372011` for the original probe and shader hashes below. For the
matrix and compact layouts on the same renderer, use the
[7H.4 instructions](compact-asteroids.md#reproduction).

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0, SDL 3.5.0, RTX 5080 driver
620.73.04. CPU controls use `-O2` and SDL doubles from frame begin through
compilation, one warm-up and five trials per row or 101 for pairs. GPU
smoke uses Bake debug and command-buffer timestamps including uploads.
The asteroid probe uses the default Bake debug installation under
`~/bake3`, Flecs, GNU ld, Python 3, X11 or XWayland with 32-bit client
pixels and Khronos validation. Leave the 1120 × 700 window visible and
untouched. Each run needs a fresh output directory for captures and logs.

```bash
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
out=$(mktemp -d)
bash benchmarks/vrx/gpu/asteroids/run.sh "$out/asteroids"
python3 -B benchmarks/vrx/gpu/asteroids/compare.py "$out/asteroids"
sha256sum -c docs/data/vrx-7g/shaders.sha256
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json bash vendor/vrx/tests/run.sh --placement
bake rebuild
bake rebuild -r
bake rebuild benchmarks/flecs
bash examples/smoke.sh
for run in after repeat; do
    bash benchmarks/run.sh --gpu > "$out/$run.out"
    head -33 "$out/$run.out" > "$out/$run.csv"
    grep -E '^(frame|gpu_frame|images)=' "$out/$run.out" > "$out/$run.log"
done
```

The [full suite](../data/vrx-7g/gpu.log) and all eight placements on
[RTX](../data/vrx-7g/nvidia.log) and [integrated Radeon](../data/vrx-7g/radeon.log)
passed. Radeon coverage was offscreen only. All three examples ran 12
frames on each backend on RTX. Installed-header compilation with GCC and
Clang 19, shader regeneration and SPIR-V validation, formatting, shell
syntax, strict mypy, external checker tests, placement bucket checks and
Doxygen passed.
