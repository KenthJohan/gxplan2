# Establish the bottleneck

Use the unchanged `cc82332` renderer on a single hardware Vulkan device.
Run SDL GPU (Vulkan) and native Vulkan separately. No temporal policy,
presentation, frame pacing, or per-frame idle. Use three frame slots.
Build one reusable plan per process. Execute all updates and all six
readers on every frame. The main view is 2560×1440 or 3840×2160.
Two secondary cameras and the three planar reflections have half the
main width and height. Export each view as a separate image.

The animated scene is a 128×64 grid of columns. Two directional shadow
maps feed tile lighting from a resident material table. Optionally filter
the lit image before projecting it. A persistent per-slot candidate table
feeds the existing frustum and stable scatter shaders. One conservative
frustum serves six views, or each camera and its reflection share one
tighter result. Keep both post settings at both sharing levels. These are
separate workloads. Compare shader costs only within a workload.
Use a smaller 640×360 scene with more moving sources in CPU preparation
as a negative control. No sleeps or artificial wait inside preparation.

## Decision rule

The pilot used 128 and 512 rounds. Freeze **128 and 1,408** for the
matrix so the larger targets exercise multi-millisecond device demand.
The shaders add one extra round for odd column heights. The build checks
that a single 32-bit literal differs in the SPIR-V. Keep the same
executable, uploads, tables, frusta, geometry, intermediate buffers,
logical IDs, passes, physical calls, and all RGBA bytes within a pair.
Check every distinct input on all three slots in untimed replays. Compare
defined device words and pixels with an independent CPU calculation.
Include native calls and transfer counts in timed checks. No timed readback.

For each backend and workload use fresh processes in **AB BA BA AB**
order (A lighter, B heavier). Reverse workload order for the second
half. Use 22 warm and 132 measured frames per process, whole cycles of
11 steps. Compare the median top-to-bottom GPU duration, median and mean
consecutive GPU completion intervals, and wall time per frame through
the final drain. Use the last warm completion as the initial predecessor.
For each metric, take the larger of the two unchanged ranges (max minus
min of four A windows or four B windows). Require **all four** B minus A
differences to exceed that range on all four metrics. Report failures.
This is a descriptive gate specific to the measured device and trace.
Overlapping command buffers can make duration exceed completion spacing.

For the CPU control require a repeatable device response and no repeated
response beyond variation for any of the three completion measures.
In every window median preparation must exceed both median GPU duration
and 75% of wall time per frame. Record process CPU and wall phases separately.
A later change in rendering strategy requires re-establishing the limit.

## Reproduction

Run from the root with full Git history, GNU C11, SDL3 and Vulkan
development files, pkg-config, glslc, spirv-val, GNU ld, taskset and
Python 3.10+. Use one hardware Vulkan driver and a working SDL video
driver. The timing layer requires a timestamp-capable graphics queue.
Keep other benchmarks and builds off the machine. Use one fixed CPU
set and a new output directory. The example uses the measurement host.

```bash
set -euo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
src=benchmarks/vrx/gpu/bottleneck
o=$(mktemp -d)
record_bottleneck_check() {
    local name=$1 status=0
    shift
    "$@" > "$o/$name.log" 2>&1 || status=$?
    echo "$status" > "$o/$name.status"
    return "$status"
}
record_bottleneck_check control bash "$src/build.sh" "$o/control"
for phase in audit time; do
    record_bottleneck_check "$phase" taskset -c 4-7 python3 -B "$src/run.py" "$phase" "$o/control" "$o/matrix"
done
record_bottleneck_check replay python3 -B "$src/replay.py" "$o/matrix"
cat "$o/matrix/decision.csv"
```

[Build](build.sh) exports the renderer, shared headers, visibility shaders,
test helpers and timestamp layer from the control. [Collection](run.py)
uses the same binary and layer hashes for both phases. Each process runs
`probe API HEIGHT READERS POST COST AUDIT [HIERARCHICAL]`. API 0 selects SDL and 1 native.
POST and AUDIT are flags. COST 0 selects A and 1 selects B. Use the runner
to enable the timing layer for measurements and synchronization validation
for audits. Exit status, progress and build hashes belong outside the raw
observation files. The runner compares gzip round trips with the originals.
The [9A.2 comparison](../strategy/README.md) passes `--scans` to interleave
both scans in one build. The default still uses preceding-block sums.
The optional scan has separate versions and dispatches. Use its own
reader for that paired matrix. Use revision `e0cf7b1` for the original
probe without allocation reporting or absolute frame start times.

## Offline verification

```bash
src=benchmarks/vrx/gpu/bottleneck
python3 -B "$src/replay.py" docs/data/vrx-9a/bottleneck
python3 -B "$src/test_replay.py"
```

[Replay](replay.py) checks ordered, complete trials and either creates or
byte-compares the two derived tables. In `windows.csv` columns through
`pair` identify a trial. Times are ns. Host and process CPU are per-frame
window means, drain is the one final wait, and FPS includes that wait.
Other clocks are frame medians except for the indicated interval mean
and nearest-rank percentiles. T2 and peak are bytes. In `decision.csv`
each metric gives the medians of four window values per cost, unchanged
range and smallest paired change. Keep the two archived raw logs, build
hashes, both CSVs and [measurement notes](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/bottleneck.md)
together. Replaying a digest checks agreement among observations. Full
buffer and pixel checks require the separate hardware audit.
