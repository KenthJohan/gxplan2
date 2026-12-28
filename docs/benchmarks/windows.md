# Recording across windows

Verified on 2026-12-28 in the working tree following `1e695ee`. See the
[API](../../vendor/vrx/README.md#recording-across-windows), [ownership diagram](../architecture.md#current-renderer-ownership)
and [verification log](../data/vrx-windows/checks.log).

## Order and lifetime

An explicit pass owns the destination, initial contents and final store.
Putting another handle on each draw would allow the draw and pass to name
different windows and leave clear-only passes without a destination. The
existing pass ID already selects a phase sequence. Changing worker order or
window registration order therefore requires no change to the sort key.

The [fixture](../../vendor/vrx/tests/windows.c) declares A before B with
IDs 241 and 3. It records B30, A20, B10, A10 and B20 in one frame, both on
one worker and split across two. The [shader](../../vendor/vrx/tests/windows.glsl)
uses the logical sequence to draw progressively smaller squares. The test
compares every client pixel with an independent color calculation and with
a sorted single-window rendering of A10 → A20 or B10 → B20 → B30. The
original extents are 160 × 128 and 128 × 96. B grows to 192 × 144.
Changing the background detects stale frames even when the draws repeat.

The test minimizes, restores, resizes, releases and recreates B. It checks
A between removal and replacement, and B alone after A closes. A second
pass loading A after B still acquires A only once. The validator rejects
cross-window loads without a store, swaps of entire draw bodies and changes
to a different live destination before unmapping. Failed release leaves the
handle live. Slot reuse rejects the old generation. Acquisition failures
distinguish unavailable images from hard errors while allowing the other
view to present. The [Vulkan lifetime test](../../vendor/vrx/tests/vulkan.c)
also fails the first present, retries after a failed submit with two acquired
images and verifies that a failed idle wait cannot consume those signals twice.

## Cost and limits

A managed renderer reserves the factory window and 15 additional slots,
matching the SDL GPU 3.5.0 presentation array limit on this build. All
windows use one device, compatible swapchain formats and a single submission.
Target release drains the device. Native swapchain replacement waits for
earlier presentations on the queue. These operations can delay other windows.
Graphs and reusable plans keep one frame color. The X11 checks measure
correctness only. They do not measure throughput under independent refresh
rates, compositor latency or the cost of frequent window churn.

On x86-64, `sizeof` against the base gives the following host sizes in
bytes. Exclude allocations referenced through pointers and native objects.

| Type | Base | Shared windows |
|---|---:|---:|
| Public pass declaration | 48 | 56 |
| T1 packet header | 16 | 16 |
| T2 pass start | 32 | 32 |
| Recording | 9,912 | 704 |
| Upload plan | 368 | 11,640 |
| Managed renderer | 21,048 | 21,184 |
| SDL backend state | 12,696 | 12,816 |
| Vulkan backend state | 14,776 | 16,096 |

The copied pass array moved to the submission plan. Adding one recording,
one plan, one renderer and one backend gives an increase of 2,320 B for
SDL GPU or 3,520 B for Vulkan. Explicit schedules naming an additional
window also retain 56 B per emitted draw and 64 B per array transform
for validation. Those arrays grow to peak demand. The original destination
alone incurs no new per-draw snapshot.

[All eight combinations](../data/vrx-windows/windows.log) passed on the RTX
desktop and lavapipe, each with SDL GPU and native Vulkan in reference
and optimized modes. The [SDL test device](../../vendor/vrx/tests/renderer.c)
also filled all 16 slots, rejected overflow and confirmed that destroying
a borrowed renderer released only its additional claims.

## Single-target controls

Compare [before](../data/vrx-windows/before.csv) and
[after](../data/vrx-windows/after.csv) with
[8D.4](../data/vrx-8d/refcount/standard/live-standard.csv) and
[M1](../data/vrx-baseline.csv). The standard `-O2` CPU series reports
the median trial of five after one warm-up, or 101 trials for pairs.
It covers begin through compilation with a test device. All 32 cases
matched both recent controls for results, inputs, emitted work, transfer
bytes, occupied peak and T1/T2 sizes. Median per-case elapsed ratios
were 0.989 against the base and 1.001 against 8D.4.

| One worker, optimized | M1 | 8D.4 | Base | Shared windows |
|---|---:|---:|---:|---:|
| Empty CPU, ns | 160 | 642 | 541 | 642 |
| Sorted 100k CPU, ms | 3.228 | 2.291 | 2.402 | 2.295 |
| Sorted 100k occupied peak, B | 15,725,164 | 20,800,372 | 20,800,372 | 20,800,372 |
| Sorted 100k transferred, B | 24,000,000 | 8,000,000 | 8,000,000 | 8,000,000 |

The median elapsed ratio across 22 M1 keys was 0.721. M1 omitted backend
setup and used a different upload contract. The sorted case still emits
one draw but uses one copy instead of three. Empty frames remain more
expensive. See the [timing boundaries](../benchmarks.md#sources-and-measurement-boundaries).
The RTX [base](../data/vrx-windows/before.log) and [candidate](../data/vrx-windows/after.log)
each matched 480,000 pixels. Median GPU time over twelve swapchain command
buffers including copies was 8,992 and 7,984 ns respectively, compared
with [7,872 ns on 8D.4](../data/vrx-8d/refcount/standard/live-standard.log).
The series is too short to establish a timing change.

## External controls

The [five paths](../../benchmarks/external/README.md#integrated-controls)
use offscreen images, temporal scheduling disabled and fresh processes in
forward and reverse order. Separate probes compare full images, bindings
and transfers. One cold and four warm-up frames precede 101 continuous
completion intervals and 101 individually drained frames for latency.
Summaries retain process CPU, setup, memory, P50/P95/P99 stage, GPU and
latency counters. Treat tails cautiously. Development, light builds,
software display tests and one Flecs check overlapped portions of the
comparison. These are regression controls for existing workloads.

| Samples and summaries | Timed runs | Matched placement | Median FPS ratio to 8C, VRX SDL / native |
|---|---:|---:|---:|
| [Core](../data/vrx-windows/core/) | 142 | 142 | 1.009 / 1.019 |
| [Threads](../data/vrx-windows/threads/) | 88 | 88 | 1.027 / 1.027 |
| [Scale](../data/vrx-windows/scale/) | 114 | 112 | 0.996 / 0.994 |
| [Recording paths](../data/vrx-windows/graphs/) | 226 | 226 | 1.002 / 1.001 |
| [Binned repeat](../data/vrx-windows/graph-repeat/) | 30 | 30 | 1.054 / 1.032 |

All 600 rows reproduced from raw samples. Draw counts, regions, bytes,
placement classifications and T1/T2 medians matched the corresponding
[8C controls](../data/vrx-8c/). Fresh and reused graph peaks were 96 B
smaller, consistent with the [8D layout change](payloads.md). Explicit
peaks matched. bgfx exceeded 65,535 draws at 100k and 1M unique inputs
and 1M mixed inputs. Exclude its two changed-placement runs at 1M repeated
inputs. At 1M unique, VRX SDL and native Vulkan averaged 1.47 and 6.44 FPS.

Mean completed FPS in the two recording-path orders follows. Each VRX
cell gives SDL GPU / native Vulkan. The 10k cases upload 800,000 B, the
50k asteroid case 4 MB. Sequential bgfx uses resident groups for both
material rows and ordered slices for binned asteroids.

| Workload | Draws | Explicit | Fresh graph | Reused plan | bgfx |
|---|---:|---:|---:|---:|---:|
| Unique resident | 10,000 | 575 / 725 | 405 / 474 | 416 / 488 | 730 |
| Materials resident | 256 | 2,268 / 2,509 | 693 / 865 | 730 / 955 | 4,129 |
| Materials binned | 256 | 4,462 / 5,595 | 3,866 / 4,548 | 3,975 / 4,677 | 4,129 |
| Asteroids binned | 1,000 | 532 / 543 | 499 / 523 | 533 / 522 | 572 |

For unique resident inputs, mean cold plan construction took 14.9 / 30.0 µs
outside steady timing. The two-run means of per-frame compile medians were
284 / 282 µs explicit, 938 / 934 µs fresh and 861 / 855 µs with a plan.

### Checking slow runs

One order reached only 0.847 of the historical FPS for 1k repeated inputs
on Vulkan, 0.562 and 0.670 for SDL material plans and fresh graphs and
0.875 for the Vulkan UI plan. Both SDL 100k repeated runs were slower
than 8C. Six alternating pairs against the actual [base](../data/vrx-windows/paired/old/)
and [candidate](../data/vrx-windows/paired/build/) matched image checksums,
command sizes, work, occupied peaks and placement. These checks used the
same workloads and timing boundaries with no other simultaneous test runs.

| Resident case | Base median FPS | Candidate median FPS | Median of paired ratios |
|---|---:|---:|---:|
| 1k repeated, Vulkan | 51,731 | 52,455 | 1.016 |
| 100k repeated, SDL | 781 | 780 | 0.995 |
| 10k materials, SDL fresh | 835 | 834 | 0.991 |
| 10k materials, SDL plan | 934 | 931 | 1.001 |
| 10k UI, Vulkan plan | 457 | 461 | 1.009 |

The large drops did not persist. All five cases varied in direction
between pairs. This comparison does not isolate a sub-percent change.

## Reproduction

Linux 7.3.0-23-generic x86-64, Ryzen 7 7800X3D, GCC 15.3.0, SDL 3.5.0,
Vulkan 1.4.357, RTX 5080 with NVIDIA 620.73.04 on X11. Both [RTX placement](../data/vrx-windows/placement-nvidia.log) and
[integrated Radeon placement](../data/vrx-windows/placement-radv.log)
passed all eight placements in both modes. Forcing X11 on RADV 26.2.4
failed in SDL swapchain creation before VRX setup. The successful Radeon
run used the default SDL driver and tested offscreen placement only. For virtual window tests
use Xvfb with a running JWM window manager and the lavapipe ICD. The
library tests use `-O2` and Vulkan synchronization validation.

```sh
export SDL_VIDEO_DRIVER=x11
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
bake rebuild
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash vendor/vrx/tests/run.sh --windows
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
env -u SDL_VIDEO_DRIVER VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json bash vendor/vrx/tests/run.sh --placement
bash examples/smoke.sh
bash benchmarks/run.sh --gpu
```

For the five paths use the [pinned dependencies](../../benchmarks/external/README.md#reproduction),
including the sibling Flecs checkout or `FLECS_DIR`. Export `BGFX_DIR`.
Verify the [shader headers](../data/vrx-windows/shaders.sha256). The external
build uses `-O3` and the selected direct Vulkan controls.

```sh
out=$(mktemp -d)
bash benchmarks/external/build.sh "$out/build" --vulkan --controls
(cd "$out/build" && sha256sum -c -) < docs/data/vrx-windows/shaders.sha256
for group in core threads scale graphs graph-repeat; do
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" "$out/build"
done
```

Omit the build argument and pass a saved group directory to regenerate
the summary on stdout from the compressed samples.

### Paired scale and graph checks

Keep the same absolute dependency paths and current build. Archive the
baseline in a separate directory and alternate which build goes first in
six pairs per workload. The probe for each size writes the reference
before the resident run.

```sh
export FLECS_DIR=$(realpath "${FLECS_DIR:-../flecs}")
mkdir "$out/base"
git archive 1e695ee vendor/vrx benchmarks/external benchmarks/flecs/src benchmarks/support support/rendering | tar -xf - -C "$out/base"
(cd "$out/base" && bash benchmarks/external/build.sh "$out/old" --vulkan --controls)
PYTHONPATH=benchmarks/external python3 -B - "$out" <<'PY'
from pathlib import Path
import sys, gzip, tempfile
from integrated import Trial, VRX, NATIVE, MATCHED, collect, report, save

out = Path(sys.argv[1]).resolve()
builds = ["old", "build"]
tests = [Trial(0, 1000, NATIVE), Trial(0, 100000, VRX),
         Trial(2, 10000, VRX, variant="fresh"), Trial(2, 10000, VRX, variant="plan"),
         Trial(4, 10000, NATIVE, variant="plan")]
probes = dict.fromkeys(c for t in tests for c in (Trial(t.scene, t.inputs, VRX, MATCHED), t))
cases = [("probe", 0, c) for c in probes]
cases += [("time", i, t) for i in range(1, 7) for t in tests]
samples = {name: bytearray() for name in builds}
with tempfile.TemporaryDirectory() as tmp:
    for phase, repeat, trial in cases:
        for name in builds if repeat % 2 else builds[::-1]:
            data = collect(out / name, Path(tmp), phase, trial)
            samples[name] += f"case={phase}-{repeat}-{trial.name()}\n".encode() + data
for name in builds:
    root = out / "paired" / name
    root.mkdir(parents=True)
    save(root / "samples.log.gz", bytes(samples[name]))
    data = gzip.decompress((root / "samples.log.gz").read_bytes())
    (root / "summary.csv").write_bytes(report("scale", data, iter(cases)))
PY
```
