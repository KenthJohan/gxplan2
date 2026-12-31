# Draw validation experiment

[15.1 results and limits](../../../../docs/benchmarks/draw-validation.md) ·
[Retained runs](../../../../docs/data/vrx-15.1/) ·
[Submission contract](../../../../vendor/vrx/README.md#tests)

## Replay without a GPU

Run from the repository root with Python 3.10 or later. These commands
validate the raw logs and reproduce the two readable tables byte for byte.

```sh
set -eo pipefail
v=benchmarks/vrx/gpu/validation
export PYTHONPATH=benchmarks/external:benchmarks/vrx/gpu/driven
d=docs/data/vrx-15.1
python3 -B "$v/replay.py" "$d" --host | cmp - "$d/host/medians.csv"
python3 -B "$v/replay.py" "$d" | cmp - "$d/windows.csv"
```

[Replay](replay.py) checks every process against its expected cases.
It uses the [grid checker](../../../external/integrated.py) and the
[view checker](../driven/visibility.py) for the corresponding CPU and
device windows. It checks cross-run image identities, T2 sizes, grid
digests within each opcode encoding, selection and record checksums,
owners, table lengths and walk timing boundaries. Image bytes, mapped
pointers and resource pins are compared during collection.

| Table | Reading a row |
|---|---|
| `host/medians.csv` | One shape and repeat. Columns after `alternate` give the process medians in ns. Shapes 0–3 are merged, separate draws of one mesh, unique meshes and mixed. Page 1 requests 4096-byte staging alignment. |
| `windows.csv` | One timing process. API 0 is SDL GPU and 6 is VRX Vulkan. Counter `time` uses detailed native counters and `light` disables the draw counters. Times are ns. CPU is the window total divided by 101. Latency99 uses the drained frames. Other times are medians, including simulation ticks when busy. |
| Grid `summary.csv` | Original per-process statistics, including placement, memory, CPU stage distributions, device intervals and tails. |

Grid suffixes 0, 1 and 2 mean strict dynamic, resident and automatic
dynamic. The suffix for `owners` is the scene instead, with 0 repeated,
5 mixed and 1 unique. `n` is the grid size or the per-view population
before visibility. Use `view_N` for the validation median at N records
across both views. Pair on run, workload, API, counter and repeat. Divide
within a pair before taking the median. Compare `fragment_ns` with
`sealed_ns` on the same row for the private walk. `self_ns` repeats the
stock function in that process. The name `self` denotes another process
running the current binary. Zero private time means the revision has no
private walk. Missing columns indicate an uninstrumented arm or a field
that does not apply.

## Reproduce from pinned sources

Use a fresh scratch directory and a fresh results directory. Follow the
[external build instructions](../../../external/README.md#reproduction)
through the pinned bgfx, bx, bimg, Flecs and shaderc builds. Export
absolute BGFX_DIR and FLECS_DIR paths. Also install glslc, the Vulkan
validation layers, GNU binutils, patch and taskset. The device checks
target the RTX 5080 with X11. The two command targets use test devices.
The benchmark assumes x86-64 GCC assembly and a 4096-byte page.

```sh
set -euo pipefail
v=benchmarks/vrx/gpu/validation
o=$(mktemp -d)
d=$(mktemp -d)
export PYTHONPATH=benchmarks/external:benchmarks/vrx/gpu/driven
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
bash "$v/controls.sh" "$o" > "$o/before.log" 2>&1
taskset -c 4-7 python3 -B "$v/run.py" controls "$o" "$d/controls"
ln -s 9af4e82 "$o/self"
taskset -c 4-7 python3 -B benchmarks/external/disabled.py "$o" "$d/load" 9af4e82 self

bash "$v/test.sh" "$o/commands"
bash "$v/lifetime.sh" "$o/commands"
bash "$v/build.sh" "$o" "$o/placed" > "$o/build.log" 2>&1
cmp "$o/placed/ab/678ff78/full.s" "$o/placed/ab/9af4e82/full.s"
taskset -c 4 python3 -B "$v/run.py" host "$o/placed" "$d/host"
for spec in ab-16 ab-48 ba-48 ba-16; do
    taskset -c 4-7 python3 -B "$v/run.py" "${spec%-*}" "$o/placed" "$d/$spec" "${spec#*-}"
done
bash "$v/build.sh" "$o" "$o/factors" owners > "$o/factors.log" 2>&1
taskset -c 4-7 python3 -B "$v/run.py" owners "$o/factors" "$d/owners"
python3 -B "$v/replay.py" "$d" --host > "$d/host/medians.csv"
python3 -B "$v/replay.py" "$d" > "$d/windows.csv"
```

[Controls](controls.sh) exports `537d503`, `d729bb7`, `678ff78` and
`9af4e82`. It builds the unchanged renderers and required timing layers.
[The instrumented builds](build.sh) use new copies and reuse those
layers and shaders. Only the current revision gets a second validator
from [fragment.patch](fragment.patch). [owners.patch](owners.patch)
changes just the grid producer for the separate owner experiment.
The build log records entry addresses and executable hashes. Each
reverse build must match its forward executable byte for byte.
[The runner](run.py) reverses process orders within each series.

[The command checks](test.sh) apply the candidate to a private copy
for the two deterministic targets and compare logs. Run the
[planning and integration checks](lifetime.sh) on that same copy.
The [mapped observer](sealed.c) never selects which commands reach the
device. Both stock walks and the private walk run after the submitting
validator succeeds. Only the original result flows into driver replay.
Keep these processes separate from ordinary frame measurements.
