# GPU-driven rendering

## Resident tables

Against `537d503`, the [resident contract](../../vendor/vrx/README.md#resident-gpu-tables)
separates the typed payload allocation from the generated index records.
No temporal choices or persistent CPU descriptions participate.

[Tests](../../vendor/vrx/tests/support/table_images.h) compare every pixel
and the selected models against frame allocations on SDL GPU and Vulkan.
Both compile modes cover combining two inputs, changing payload allocation
at fixed state, separating an observable draw, replacement and cancellation.
A stale generation fails even on retry. Substituting another pinned table
with identical contents fails before unmap. Release while sealed preserves
the binding for resubmission. Two earlier submitted slots still retain
their references. Injecting a wait failure preserves the pending slot.
The [window test](../../vendor/vrx/tests/support/compute_window.h) checks a
resident destination after a skipped graph and after the next actual copy.
No claim about concurrent hardware execution follows from pending fences.

### Full uploads and unchanged records

The [scene](../../benchmarks/vrx/gpu/driven/main.c) uses 100,000 64-byte
transforms, a resident triangle, one sampled material and a strict order.
Each instance shades a separate pixel on a 512 × 512 RGBA8 target.
The shader verifies sequence plus local ID against the transform's object
index. Both APIs matched all six full images per [audit](../data/vrx-9/tables/audit.txt)
and all 6.4 MB of selected matrix bytes each time. Timing omits inspection.
Each new process warms six frames, then runs 101 continuously and 101
individually drained. Repeat in reverse order. A table per slot retains
19.2 MB on device and 1.2 MB of generation words on CPU in addition to
the frame arenas, allocation metadata and driver storage. Initial upload
and registration of all three took 4.21–4.28 ms on SDL and 5.43–5.80 ms
on Vulkan. Base setup includes device, target, arena, shader and scene setup.

[Completed FPS](../data/vrx-9/tables/summary.csv) in forward / reverse order
on an RTX 5080, driver 620.73.04, Ryzen 7 7800X3D, Linux x86-64.
The one-draw case uses one input. The other issues 1,000 draws of 100
instances each. Geometry, visibility, shader and ordering are fixed.

| Payload | Transfer MB | SDL one | Vulkan one | SDL 1,000 | Vulkan 1,000 |
|---|---:|---:|---:|---:|---:|
| Repack | 8 | 1606 / 1597 | 1584 / 1611 | 1224 / 1211 | 1247 / 1251 |
| Full table copy | 14.4 | 1368 / 1370 | 1368 / 1370 | 1054 / 1047 | 1065 / 1078 |
| Static resident | 1.6 | 2647 / 2616 | 2600 / 2615 | 1380 / 1690 | 1766 / 1768 |

Repacking transfers matrices and generated records together. Full table
uploads add a scheduled device copy of the entire matrix range. Static
residency saves the matrix transfer on every frame. In the first SDL
one-draw run it reduced GPU P50 from 343 to 117 µs and drained P99 from
804 to 570 µs despite submission rising from 209 to 274 µs. Full copies
increased GPU P50 to 357 µs. The SDL static 1,000-draw continuous result
varied much more than its drained median (711 / 718 µs). Retain static
residency as an option for stable data. Keep full repacking as the dynamic
control. Do not select full table copies by default.

### Measurement boundaries

[Raw samples](../data/vrx-9/tables/samples.log.gz) preserve both orders.
In the summary API 0 is SDL and 1 Vulkan. Strategy 0 repacks, 1 copies the
whole table, 2 uses unchanged data. Span is instances per input.
Times are ns. Setup excludes warm-up. Wall covers begin through submission
including slot acquisition, recording includes begin, instance generation
is nested in compilation. FPS and process CPU include the final drain.
Device timestamps cover the command buffer. The extra pre-render timestamp
includes copies and barriers and can affect scheduling. Native draw counts
are instrumented. Two SDL setup clears precede warm-up. Latency columns
use separate drained trials and nearest ranks. Short windows limit tail
comparisons. Peak is compiler-reported occupied memory. Retained counts
only the added resource payloads and generation arrays. Never add separate
percentiles or overlapping CPU and GPU intervals.

### Shared checks

[Unmodified baseline](../data/vrx-9/baseline.log) and [verification log](../data/vrx-9/tables/checks.log.gz).
All 32 CPU cases preserved inputs, emitted draws, T1, T2, transfer and
peak bytes. Median per-case elapsed ratio was 1.024 versus the baseline
and 0.780 across 22 common [M1](../data/vrx-baseline.csv) rows. M1 differs
in setup, validation and transfer policy. Single five-trial medians cannot
establish small regressions. Both GPU smoke images matched 480,000 pixels.
The standard commands below passed, including Vulkan lifetime and recovery,
both pass policies, both devices for placement and all examples.

The [five-path core](../data/vrx-9/tables/core/) used the pinned
[build and runner](../../benchmarks/external/README.md#integrated-controls)
with `--vulkan --controls` and group `core`. All 142 timing windows
matched placement. Median FPS ratios against the [window series](../data/vrx-windows/core/)
were 0.977 / 0.982 for VRX SDL / Vulkan, 0.987 / 0.990 for direct SDL /
Vulkan and 1.004 for bgfx. Median validation P50 ratios rose to
1.101 / 1.104. These historical comparisons include run variation.

## Reproduction

Use the [shared check commands](windows.md#reproduction) and pinned
external sources. All commands start at the repository root. The
[builder](../../benchmarks/vrx/gpu/driven/build.sh) uses GCC with
`-O3 -Wall -Wextra -Werror`, glslc and the existing Vulkan timestamp layer.

```sh
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
out=$(mktemp -d)
src=benchmarks/vrx/gpu/driven
bash "$src/build.sh" "$out/build"
python3 -B "$src/run.py" "$out/build" "$out/tables"
saved=docs/data/vrx-9/tables
python3 -B "$src/run.py" "$saved/samples.log.gz" "$out/recalc.csv"
cmp "$out/recalc.csv" "$saved/summary.csv"
```
