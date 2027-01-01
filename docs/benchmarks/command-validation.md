# Command validation history

7H.1 on `25474ed`, 2026-12-22. [Benchmark index](../benchmarks.md) ·
[7F.2 observation](execution.md#graph-free-history) · [Paired results](../data/vrx-7h1/history/pairs.csv)

**The slowdown reproduced in all eight pairs per backend.** On 10k
resident unique draws the median paired 7G increase over 6L was
21.4 µs on SDL GPU and 20.3 µs on native Vulkan, about 2 ns per draw.
Most of the difference was present at 7E. The production library,
command format and replay are unchanged.

## Matched work

[Builds and shaders](../data/vrx-7h1/build.log) · [Samples](../data/vrx-7h1/history/samples.log.gz) ·
[Percentiles and windows](../data/vrx-7h1/history/summary.csv.gz)

The [builder](../../benchmarks/external/validation.sh) uses each
revision's own harness, headers, library and assets. The
[benchmark patch](../../benchmarks/external/validation.patch) selects
the two VRX paths and attaches the measurements. All use the 7G
timestamp layers and Flecs `fa6554710`. One producer, inline optimized
compilation, slice bindings, no temporal scheduling. Linux x86-64,
Ryzen 7 7800X3D, RTX 5080, NVIDIA 620.73.04, SDL 3.5.0, Vulkan 1.4.357,
GCC 15.3.0, GNU C11, `-O3 -DNDEBUG -DFLECS_NDEBUG -pthread`.
No affinity or clock lock.

Separate four-frame audits matched the complete 800 × 600 targets on
frames 1 and 4 against strict 7G SDL. The [probe](../../benchmarks/external/validation.c)
walks the validated stream while mapped, replacing each numeric opcode
with its terminated name for CRC32 and including all remaining operand
bytes. The explicit operand layouts agree across these builds. A second
CRC covers generated records in reservation order. Compare both across
revisions and both backends per frame. Also check raw T2 within each
numbering (6L and 7C, 7D, 7E and 7G). Digests have collision risk.
The [checker](../../benchmarks/external/integrated.py) verifies native
addresses and binding counts, including 10,000 vertex and index binds
each, one pipeline and 40,000 SDL or 10,002 Vulkan descriptor binds.

Every resident case has 10,000 draws and instances, 660,000 B resident
geometry, 800,000 B T1, 680,140 B T2 and one 800,000 B transfer
(640,000 B matrices and 160,000 B records). All audited transfers
used source flags 14 and destination 1. Timed runs count copies and
retain timestamps. Light turns off only the native draw counter.

## Uninstrumented comparison

Fresh process per trial. One cold frame, four warm-ups, 101 continuous
and 101 individually drained frames. Reverse build, backend and timing
phase order on rounds 2 and 4. The table gives medians of eight
continuous P50s per backend in µs, with stage probes disabled.
Differences pair runs by backend, round and counter setting before
taking the median. Each cell gives SDL GPU / Vulkan.

| Revision | Validation | Change from prior | Change from 6L | Replay |
|---|---:|---:|---:|---:|
| 6L `c505bb3` | 216.9 / 218.8 | — | — | 964.9 / 579.2 |
| 7C `c820dd9` | 225.2 / 225.9 | +8.3 / +5.8 | +8.3 / +5.8 | 961.5 / 584.6 |
| 7D `2dc7314` | 220.2 / 232.2 | −5.0 / +6.5 | +3.5 / +12.8 | 967.3 / 590.3 |
| 7E `3f5605b` | 236.4 / 238.2 | +16.0 / +6.0 | +20.3 / +20.2 | 962.2 / 585.1 |
| 7G `6372011` | 237.9 / 240.0 | +1.4 / −0.9 | +21.4 / +20.3 | 959.1 / 587.4 |

Both 6L → 7C and 7D → 7E increased in every pair. The intervening
7D change had opposite median signs on the two paths. 7E and 7G share
validator source. The validation clock surrounds `vrx_validate_commands`
before unmap. Replay has its own clock. Renderer wall spans the end of
preparation through submission including slot waits. GPU timestamps
cover uploads and rendering. Aggregate process CPU divides the continuous
window by 101. Completed FPS includes gaps. The summary retains setup,
memory, preparation and P50/P95/P99 including drained latency. Treat
the second slowest observation as a short-series P99.

| Backend | Counter | 7G / 6L validation | Wall µs | CPU µs | GPU µs | FPS |
|---|---|---:|---:|---:|---:|---:|
| SDL | On | 1.099 | 1593 → 1608 | 1682 → 1703 | 214.6 → 214.4 | 595 → 588 |
| SDL | Light | 1.105 | 1579 → 1603 | 1676 → 1689 | 214.6 → 214.6 | 597 → 593 |
| Vulkan | On | 1.096 | 1218 → 1238 | 1308 → 1333 | 201.2 → 201.4 | 765 → 751 |
| Vulkan | Light | 1.092 | 1193 → 1220 | 1288 → 1309 | 201.4 → 201.3 | 777 → 765 |

## Attribution

The [stage runs](../../benchmarks/external/validation.py) repeat the
same comparisons with five extra walks after successful validation,
rotating the first walk every frame. Only the original result reaches
replay. Decode follows the serial opcode, size, bounds and cursor
dependency. The other walks repeat full validation or omit one part.
Registry removes the 20,000 vertex and index binding lookups including
layout and coverage checks. Draw removes count, generated table range,
record and ownership checks, keeping state transitions. Mask removes
the per-binding accumulation of submitted buffer slots introduced by
7C. This tracks which recording pins transfer to the fence. All omitted
work is confined to disposable diagnostic copies.

Each delta subtracts a modified walk P50 from the repeated full P50
in the same process, then takes the median across eight processes.
Times in µs, SDL GPU / Vulkan. The walks share cached data. Removing
a check can also change instruction selection, placement and overlap.
These marginal costs cannot be added to reconstruct validation.

| Build | Decode | Repeat full | Registry Δ | Draw Δ | Mask Δ |
|---|---:|---:|---:|---:|---:|
| 6L | 82.7 / 82.9 | 214.8 / 220.4 | 51.9 / 55.5 | 34.1 / 36.7 | −13.1 / −8.3 |
| 7C | 82.5 / 82.4 | 225.1 / 227.0 | 57.7 / 57.0 | 47.2 / 47.8 | 12.7 / 17.9 |
| 7D | 82.5 / 82.3 | 221.4 / 232.1 | 41.0 / 52.8 | 28.9 / 40.7 | 2.7 / 12.0 |
| 7E | 82.4 / 82.5 | 235.4 / 238.3 | 44.6 / 46.6 | 43.2 / 52.7 | 5.0 / 3.0 |
| 7G | 82.8 / 82.2 | 236.8 / 240.0 | 46.5 / 48.7 | 45.0 / 56.5 | 7.1 / 3.4 |

The five extra walks took 937.0 / 937.5 µs on 7G. Renderer wall
increased 944.0 / 937.4 µs. The original validation interval inside
those runs shifted −1.1 / −0.4 µs against paired controls. Use the
ordinary runs for budgeting. Decode remained near 83 µs throughout.
The 6L mask comparison has identical source on both sides because 6L
had no mask. The apparent negative cost prompted a placement control.

### Code placement

[Linked symbols](../data/vrx-7h1/layout/build.log) · [Raw samples](../data/vrx-7h1/layout/samples.log.gz) ·
[Per-process results](../data/vrx-7h1/layout/summary.csv.gz) · [Offset medians](../data/vrx-7h1/layout/offsets.csv)

Link each of the four validator objects at entry offsets 0, 16, 32 and
48 modulo 64, keeping the submitting validator fixed within a revision.
Check all four addresses at runtime. Use the same audits and timing
protocol, one forward and one reverse round per counter setting.
Each cell gives the median repeated full walk in µs over four trials,
SDL GPU / Vulkan. A preliminary link resolved calls before wrapping.
The checker rejected its first audit for missing timings. The saved
build wraps at the relocatable link step.

| Build | 0 | 16 | 32 | 48 |
|---|---:|---:|---:|---:|
| 6L | 214.5 / 219.1 | 217.4 / 220.8 | 216.7 / 221.8 | 230.9 / 230.8 |
| 7C | 224.7 / 223.4 | 217.3 / 214.0 | 218.2 / 215.8 | 225.2 / 225.0 |
| 7D | 230.2 / 230.8 | 218.0 / 219.9 | 219.7 / 221.5 | 218.7 / 231.6 |
| 7E | 232.8 / 231.3 | 239.2 / 232.6 | 237.4 / 242.2 | 225.6 / 227.2 |
| 7G | 232.5 / 230.2 | 238.5 / 234.3 | 238.1 / 243.1 | 226.1 / 228.6 |

Pair by offset, run, counter and backend (16 pairs per backend).
The identical 6L mask control now differs by −0.2 / −0.7 µs.
At 48 the full 6L walk is slower than 7G on both paths. Across all
offsets 7G is slower in 12 of 16 pairs on each path. The endpoint
gap is sensitive to binary layout even with unchanged inputs.

| Change in repeated walk, µs | Full | Omit registry | Omit draw checks | Omit mask |
|---|---:|---:|---:|---:|
| 6L → 7C | +0.4 / −5.7 | +3.9 / +4.8 | −1.2 / −3.3 | −6.3 / −14.6 |
| 7C → 7D | +2.0 / +5.6 | +14.3 / +14.9 | +11.7 / +1.3 | −1.9 / +11.0 |
| 7D → 7E | +11.3 / +9.1 | +3.4 / +1.3 | +3.7 / +2.6 | +17.9 / +11.3 |
| 7E → 7G | −0.1 / +0.8 | −0.2 / +2.0 | −2.0 / +1.1 | −1.1 / −1.0 |
| 6L → 7G | +18.6 / +12.5 | +22.6 / +23.2 | +9.1 / +2.1 | +11.8 / +7.6 |

**7D → 7E showed the strongest common increase in this placement sweep.**
The full walk grew in 16 SDL and 10 Vulkan placement pairs. Removing
either binding lookups or draw checks narrowed that step. Across the
entire 6L → 7G interval, removing lookups still left every pair slower.
Removing draw checks reduced the median gap by about 9–10 µs. Mask
accounting costs time on several builds but removing it also leaves
a gap. The early 7C increase in the ordinary binaries did not hold
across placements.

The [validator](../../vendor/vrx/src/rendering/backend/validate.c) gained
dispatch handling and a larger validated result at 7E. These frames
execute zero dispatches. The draw count and record checks are shared
with the older implementation. In these GCC builds the full validator
grew from 5,326 B at 7D to 5,599 B at 7E. Source changes can affect
the surrounding hot loop even on explicit frames. Matching entry
alignment does not fix internal branch locations, register allocation
or other function addresses. The experiments isolate affected work
and the revision interval, without assigning a unique instruction cost
or establishing a portable alignment preference. Keep all checks and
repeat whole validation alongside any future design comparison.

## Independent repeat

[Builds and shaders](../data/vrx-7h1/evaluation/build.log) ·
[Samples](../data/vrx-7h1/evaluation/samples.log.gz) ·
[Percentiles and windows](../data/vrx-7h1/evaluation/summary.csv.gz) ·
[Pairs](../data/vrx-7h1/evaluation/pairs.csv)

On 2026-12-22, a fresh build at `781a1ad` repeated the `validation`
group on the same Ryzen and RTX system with the [original build flags
and workload](#matched-work). The timing libraries had different hashes
because they embed temporary source paths and build IDs. Their executable
`.text` sections matched byte for byte. All 11 audits matched the original
work and images. The 160 timed processes used the [same frame windows and
order reversals](#uninstrumented-comparison). The repeat uses the median
paired change in continuous validation P50 with stage probes off.

| Change | SDL µs | Slower pairs | Vulkan µs | Slower pairs |
|---|---:|---:|---:|---:|
| 6L → 7C | +5.2 | 8/8 | +2.0 | 6/8 |
| 7C → 7D | −4.3 | 3/8 | +12.1 | 8/8 |
| 7D → 7E | +13.5 | 8/8 | +2.5 | 5/8 |
| 7E → 7G | +2.9 | 7/8 | +1.8 | 5/8 |
| **6L → 7G** | **+20.8** | **8/8** | **+20.1** | **8/8** |

Both runs place the 6L → 7G increase near 2 ns per draw. SDL showed
its largest increase at 7D → 7E in both runs. Vulkan showed a larger
7C → 7D increase on repeat, and only five of eight 7D → 7E pairs
slowed. The five diagnostic walks added 938.5 / 937.4 µs on 7G.
The [placement sweep](#code-placement) was rechecked from its original
samples. Use whole validation timings at each design change and vary
code placement before attributing a small difference to one check.

## Two-view substitution

[Joined views](../../vendor/vrx/tests/integration.c) generate matrix
indices 0, 1, 2, 1, 3. With the writer mapping still live, change just
the first index from 0 to 3, preserving its sequence 10 and local ID 0.
The shared submission validator accepts it in reference, optimized and
parallel optimized output. It rejects 4 and accepts the restored 0.
The test restores the record before submission and retains stale-list,
swapped-group, upload and lifetime failures.

Both 0 and 3 belong to the same four-matrix reservation. A valid slot
and a matching table range establish ownership but cannot identify which
matrix the first group selected. There is no independent frozen index
to compare. [7H.3](../../TODO-DONE.md#7h3-instance-addressing-and-independent-validation)
added rejection before unmap. This control records the earlier behavior.

## Frozen graph control

[Audits](../data/vrx-7h1/graph/audit.csv) · [Output hashes](../data/vrx-7h1/graph/outputs.sha256) ·
[Shader headers](../data/vrx-7h1/graph/shaders.sha256)

The [graph builder](../../benchmarks/vrx/gpu/graph/build.sh) now takes
the 7F.2 runner, fixtures, test headers, patches and shaders from
`74f110c`. Both 7E and the selected compact publication arm reproduce
the [7F.2 controls](execution.md#work-and-storage). All 104 audit rows
(13 scenes × two builds × two backends × two modes), portable traces,
images and binary schedule, T2 and generated record hashes matched.
VRX sources and headers agree between 7F.2 and 7G. Use the retained
build directory for binary comparisons across future migrations.

| 10k inputs sharing one mesh | Matrix B | Record B | Draws | Regions | T2 B |
|---|---:|---:|---:|---:|---:|
| Optimized graph | 640,000 | 160,000 | 1 | 1 | 196 |
| Optimized explicit | 640,000 | 160,000 | 1 | 1 | 192 |
| Reference graph | 640,000 | 160,000 | 10,000 | 10,001 | 520,176 |
| Reference explicit | 640,000 | 160,000 | 10,000 | 10,001 | 520,172 |

These are correctness captures with 64-byte matrices and 16-byte
records. The regression workload uses 10,000 different meshes.
Keep the [original graph timing boundaries](execution.md#boundaries)
separate from the external renderer comparison.

## Shared checks

[Before](../data/vrx-7h1/before.csv) · [After](../data/vrx-7h1/after.csv) · [Repeat](../data/vrx-7h1/repeat.csv) ·
[7G](../data/vrx-7g/repeat.csv) · [M1](../data/vrx-baseline.csv)

All 32 CPU cases agreed on work, command size, peak storage and
transfers with the fresh control and 7G. Median per-case elapsed ratios
were 0.997 / 0.990 against the fresh control and 1.004 / 1.001 against
7G. The 22 shared M1 rows gave 0.660 / 0.647 with different setup and
upload accounting. These SDL doubles time frame begin through compile.
They exclude submission validation. On repeat, 100k unique optimized
inputs took 1.312 ms to record and 2.850 ms to compile with one worker.

[First](../data/vrx-7h1/after.log) and [repeat](../data/vrx-7h1/repeat.log)
matched 480,000 pixels. Twelve timestamped demo frames per run transferred
148 B in three regions. GPU medians were 8.768 / 9.088 µs against 9.232
at [7G](asteroids.md#shared-controls) and 10.048 at
[M1](early.md#1-establish-correctness-and-performance-baselines).
CPU medians with presentation waits were 16.57 / 11.87 ms.
These short paced runs cannot rank validators.

The [full suite](../data/vrx-7h1/gpu.log) including Vulkan lifetime and recovery
passed. Eight placements passed in both modes on [RTX](../data/vrx-7h1/placement.log)
and [Radeon](../data/vrx-7h1/radeon.log) offscreen. Bake rebuilt the recursive
projects, Flecs benchmark and all three examples. Each example ran 12
frames on both backends on RTX. Formatting, shell syntax, Doxygen,
strict mypy, checker tests and the placement bucket test passed.

## Reproduction

Run from the root with the archived commits, [Flecs pin](../../benchmarks/external/README.md#reproduction),
GNU binutils, GNU patch, glslangValidator and the
[graph prerequisites](../../benchmarks/vrx/gpu/graph/README.md).
The VRX-only build needs no bgfx checkout. Use fresh paths and run
the timing groups serially.

```bash
set -eo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
out=$(mktemp -d)
bash benchmarks/run.sh > "$out/before.csv"
bash benchmarks/vrx/gpu/graph/run.sh "$out/graph" "$out/graph-build" control
for group in validation layout; do
    bash benchmarks/external/history.sh "$out/$group-build" "$group"
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" "$out/$group-build"
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" > "$out/$group.csv"
    gzip -dc "$out/$group/summary.csv.gz" | cmp - "$out/$group.csv"
done
python3 -B benchmarks/external/validation.py "$out/validation/summary.csv.gz"
python3 -B benchmarks/external/validation.py --layout "$out/layout/summary.csv.gz"
python3 -B benchmarks/external/test_samples.py
```

The saved `history` and `evaluation` folders both correspond to
`validation`. To recheck the repeat, use `docs/data/vrx-7h1/evaluation` as
the input directory for the summary and pair commands. Follow the
[shared commands](asteroids.md#reproduction) from the full VRX suite
through both demo runs. Run the [placement bucket test](../../benchmarks/external/test_placement.c)
with GCC, GNU C11, `-O3 -Wall -Wextra -Werror`.
