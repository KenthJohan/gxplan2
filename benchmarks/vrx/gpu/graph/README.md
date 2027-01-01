# Integrated graph execution

Use 64-bit Linux, GCC, GNU patch, glslc, SDL3 with SPIR-V, Vulkan with the
Khronos validation layer and a display for the hidden SDL window. Select one
device for both backends. Run from the repository root with full Git history.

```sh
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
out=$(mktemp -d)
bash benchmarks/vrx/gpu/graph/current.sh "$out/current"
bash benchmarks/vrx/gpu/graph/run.sh "$out/control" "$out/build" control
```

## Working tree verification

Run `bash benchmarks/vrx/gpu/graph/current.sh OUT` with a fresh directory
to compare the current library and fixtures with the [frozen control](../../../../docs/benchmarks/command-validation.md#frozen-graph-control).
This checks portable traces, shader hashes, both backends in both modes,
upload counters, command and output hashes and retirement. The audit
reports compiler peak separately from equivalence checks. Historical
builder allocation probes stay in the archived builds. The portable
byte comparison uses `VRX_SEPARATE_PASSES` to reproduce the original
pass boundaries. The original 13 GPU scenes use the default compiler.
The three additional chains run with both policies and check work order,
group markers, indexed selections, images, buffers and slot retirement.
Compare `chains.csv` and `chains.sha256` with the
[8.2.2 archive](../../../../docs/data/vrx-822/graph/).

## Joined payloads

The [8D.3 comparison](../../../../docs/benchmarks/payloads.md) builds
the [same workload](payloads.c) against `ed0a0e5` and the working tree.
Use x86-64 Linux, a single ICD, and a fresh directory. Leave other
benchmarks idle during the sweep.

```bash
set -euo pipefail
graph=benchmarks/vrx/gpu/graph
out=$(mktemp -d)
bash "$graph/payloads.sh" "$out/groups"
python3 -B "$graph/payloads.py" "$out/groups" --run > "$out/groups/summary.csv"
```

Each process uses two encoders. Split a 16 KiB copy into shuffled pieces
that still emit one transfer. Check the copied bytes, render output and
command stream outside the frame windows. The separate traversal probe
reads the active member of each joined slot repeatedly. Compare the
empty graph and fully culled cases by CPU cost, since neither submits.

The [checker](payloads.py) verifies work, image and T2 checksums, active
bytes and retained high water marks. Reproduce the summary offline with
the following commands.

```bash
set -euo pipefail
data=docs/data/vrx-8d/payloads/groups
python3 -B benchmarks/vrx/gpu/graph/payloads.py "$data" | cmp - <(gzip -dc "$data/summary.csv.gz")
```

## Scheduled uploads

The [quota experiment](../../../../docs/benchmarks/upload-budgets.md#scheduled-quotas)
compares shared, fixed and adaptive layouts on one plan. Select an ICD
and a compatible SDL display for each run. Each output directory must be
new. Run both backends and both orders without other GPU workloads.

```bash
out=$(mktemp -d)
for driver in nvidia radeon; do
    export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/${driver}_icd.json
    if [[ $driver == nvidia ]]; then export SDL_VIDEO_DRIVER=x11; else unset SDL_VIDEO_DRIVER; fi
    bash benchmarks/vrx/gpu/graph/quotas.sh "$out/$driver"
done
python3 -B benchmarks/tools/upload_budgets.py quotas "$out" > "$out/summary.csv"
```

Each audit checks all pixels and occupied buffer ranges with validation.
Timed runs include a failed compile and complete retry when the fixed
partition cannot hold the scheduled tables. The checker reconstructs
occupancy, copy counts and slot rotation including fully culled frames.

## Physical render passes

The [8.2.2 comparison](../../../../docs/benchmarks/passes.md) starts with
the [7F.2](../../../../docs/benchmarks/execution.md#live-work-and-entry-uploads)
scene sequence. Use a fresh directory, a single device and no competing
GPU jobs. The pilot records both warm-up lengths and 32 more frames.
Inspect the warm-up and measured intervals in `pilot.csv.gz` for repeated
submission spikes and drift. Negative frame numbers denote warm-ups.

```bash
set -eo pipefail
out=$(mktemp -d)
graph=benchmarks/vrx/gpu/graph
bash "$graph/views.sh" "$out/history"
python3 -B "$graph/views.py" "$out/history" --pilot --run > "$out/history/pilot-summary.csv"
bash "$graph/views.sh" "$out/confirm"
python3 -B "$graph/views.py" "$out/confirm" --pilot --run > "$out/confirm/pilot-summary.csv"
```

Once the pilot is stable, repeat with 101 frames. Compare the 5 + 101
cadence separately from the four 32 + 101 rounds. Then build the
8.2.1 library at `a65949f` and the working tree with and without merging.
The [paired runner](passes.py) reverses the order on even rounds and
checks native pass counts, work, transfers and images.

```bash
python3 -B "$graph/views.py" "$out/history" --run > "$out/history/summary.csv"
bash "$graph/paired.sh" "$out/paired" passes
python3 -B "$graph/passes.py" "$out/paired" --run > "$out/paired/summary.csv"
mkdir "$out/repeat-paired"
cp "$out/paired"/{resident-*,vrx_timing.json,timing.so} "$out/repeat-paired/"
python3 -B "$graph/passes.py" "$out/repeat-paired" --run > "$out/repeat-paired/summary.csv"
```

Recheck saved samples without a GPU. The two collectors compare each
compressed frame file with its original bytes.

```bash
set -eo pipefail
graph=benchmarks/vrx/gpu/graph
data=docs/data/vrx-822
for pilot in history confirm overlap; do
    python3 -B "$graph/views.py" "$data/$pilot" --pilot | cmp - "$data/$pilot/pilot-summary.csv"
done
python3 -B "$graph/views.py" "$data/history" | cmp - "$data/history/summary.csv"
for sweep in paired repeat-paired; do
    python3 -B "$graph/passes.py" "$data/$sweep" | cmp - "$data/$sweep/summary.csv"
done
```

## Plan reuse

Use the [8.1.3 commands](../../../../docs/benchmarks/reuse.md#reproduction)
to collect or recheck the full comparison and compact repeat. Build with
`paired.sh OUT reuse`. Use `paired.py OUT --reuse --memory` before
`paired.py OUT --reuse --run`. Omit `--run` for saved frames. Keep
`--compact-repeat` on all three steps for the eight-round compact repeat.
Pipe checked summary rows to `recovery.py OUT` for paired recovery estimates.
`mixed.sh OUT` uses that build's extracted sources and shaders.

The [fresh recording patch](fresh.patch) changes only the 7I application's
frame boundary when linking with the working library. The 7I control
builds its original sources with its own library.

Compare fresh graph frames and retained schedules with the same draws,
outputs and slot order. Keep explicit frames as a separate control.
Setup time covers the first definition compilation in a new process. Charge
one dependency build and one schedule per allowed root set. Frame samples
separate preparation, recording, resolution, access expansion, scheduling,
binding checks, packet validation, ordering, batching, table creation,
emission and submission validation. Setup lifetime analysis is nested in
projection. Use a separate allocation audit for concurrent requested bytes
and for the storage that survives setup. Keep the peaks separate.

`current.sh` runs the full matrix twice per backend and mode. It compares
fresh recording with [stable per-input bounds](definition.h) and checks
both against the 7H and 7F.2 controls. The audit reserves frame generations
before allocating plan revisions so commands can be compared byte for byte.
Timing builds use ordinary generation order.

For [7H.3](../../../../docs/benchmarks/instance-addressing.md#correctness),
`current.sh` also compares raw `.records` files between backends and saves
their hashes. The historical `.bin` comparison requires 64-byte alignment
and converts only the first word of each generated record into a matrix
index. It verifies the old shader hashes after undoing that conversion
in the indexed vertex shader. The actual shaders have separate hashes.

## Array transform validation

The [8.2.1 comparison](../../../../docs/benchmarks/transforms.md) measures
the whole submit call and the validation inside it. Use the same device
for both backends. The builder extracts the 8.1.3 control at `5c2454f`
and compiles the working tree with the same timing code.

```bash
set -eo pipefail
out=$(mktemp -d)
graph=benchmarks/vrx/gpu/graph
bash "$graph/paired.sh" "$out/paired" transforms
python3 -B "$graph/transforms.py" "$out/paired" --run > "$out/paired/summary.csv"
```

The runner reverses the full order on even rounds and verifies the last
image and generated vertices outside timing. To recheck the archived
windows, work counts, memory deltas and image hashes without a GPU, run

```bash
set -eo pipefail
data=docs/data/vrx-821/paired
python3 -B benchmarks/vrx/gpu/graph/transforms.py "$data" | cmp - "$data/summary.csv"
```

## Recording comparison

[7I](../../../../docs/benchmarks/recording.md#reproduction) compares the
compact example, resident graph and explicit path at `92c15e2` and
`11be242`. Build with `paired.sh OUT` and run `python3 -B
benchmarks/vrx/gpu/graph/paired.py OUT --run`. Omit `--run` to check saved
frames and regenerate per-window statistics without a GPU. The two builds
use the same timing probes. Neither runs public graph inspection. Pass
`--vulkan-repeat` to collect or recheck the additional eight pairs of the
96-body overlay and 512-body scene.

`current.sh OUT [VRX_DIRECTORY]` needs Git history. Use the same driver
and an exported `vendor/vrx` directory to compare revisions. The portable
integration fixture from `56a0bcb` preserves the input to the hashed 7H.4
control. Each recorder and compile hook uses its library's public API.
For the working library the fixture passes a null executor and finalizes
its lists. The expanded fixture also runs and produces `indirect.trace.gz`.
Two invalid buffer registrations fail before compile. The suites check
those failures. [traces.py](traces.py) checks mode order, rejection
counts and work or version IDs.

The [historical serializer](historical.c) handles the private opcode
renumbering in `76a9887` for the frozen direct streams. It walks checked
command boundaries, writes the 7H numbers for indexed draw, array draw
and next group, and preserves every operand byte. An indirect command
has no representation in that control and fails the comparison. The
historical hashes also cover the original matrix units described above.
All saved T2 and trace files retain their actual bytes. Compare those
files and the entire output manifests directly between two builds of
the same format. See [12.4](../../../../docs/benchmarks/specialization.md#renderer-checks).

## 7H control for 8.1

The [7H.4 archive](../../../../docs/data/vrx-7h4/graph/) keeps the actual T2,
generated tables and decoded references before historical normalization.
`current.sh` compares each scene across backends and saves one stream
per mode (0 optimized, 1 reference). Read the SDL rows of `audit.csv` in
file order for that mode. Consume `t2_B` and `records_B` bytes per scene
from the decompressed command and table files respectively.

Each reference row names the scene, graph work ID (0 for explicit),
zero-based indexed draw in the scene, absolute table record, payload
byte offset, matrix index in the frame, sequence and local ID. The
[audit](audit.h) decodes the base and count from T2 and checks the
selected records against the upload requests and scene inputs.
See the [comparison commands](../../../../docs/benchmarks/compact-asteroids.md#graph-control-for-81).

## Frozen matrix control

Run `bash benchmarks/vrx/gpu/graph/run.sh OUT BUILD control` with two fresh
directories. The builder pins the runner, CPU probes, portable suites,
support files and shader inputs to 7F.2 (`74f110c`). The 7E control and
compact publication build must reproduce the archived traces and all
scene hashes in both modes. Keep BUILD for full images and binary
schedules, commands and generated tables. The ordinary full sweep uses
the same frozen inputs.

## Outputs and scope

Reproduce the full [historical matrix](../../../../docs/benchmarks/execution.md)
with `bash benchmarks/run.sh --execution DIR`. [build.sh](build.sh) extracts
the 7F.2 experiments, probes and fixtures from `74f110c` and applies them
to 7E in temporary trees. See the [original variant definitions](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/gpu/graph/README.md#outputs-and-scope).
The current [graph suite](../../../../vendor/vrx/tests/graph.c) checks
public and compiler schedules independently of those experiments.

Recheck saved results without a GPU.

```sh
python3 -B benchmarks/vrx/gpu/graph/check.py docs/data/vrx-7f2/frames
python3 -B benchmarks/vrx/gpu/graph/test_check.py
```

- `audit.csv` covers both modes, public schedules, T2, tables, copies,
  images, retirement and [allocation peaks](../../../../docs/benchmarks/graph.md#measurement-boundary).
- `frames.csv.gz` records 101 optimized frames after five warm-ups. Reverse
  build and backend order on even rounds. Window totals include the drain.
  Use the [external controls](../../../external/README.md#integrated-controls)
  for device intervals and placement.
- `cpu.csv.gz` replays construction in both orders. Private publication
  checks the public pair count outside timing.

## Integrated verification

The [8.5 comparison](../../../../docs/benchmarks/integration-8.md) uses
the shipped 7F.2, 7H and 7I recorders with their own libraries and shaders.
Build on Linux with full history. Select one Vulkan device and the same
display for all trials. Use the repository root and a new output directory.

```bash
set -euo pipefail
out=$(mktemp -d)
graph=benchmarks/vrx/gpu/graph
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
bash "$graph/integrated.sh" "$out/matrix"
python3 -B "$graph/integration.py" "$out/matrix" --run > "$out/matrix/summary.csv"
python3 -B "$graph/integration.py" "$out/matrix" | cmp - "$out/matrix/summary.csv"
```

Compare equal inputs in both orders. Keep validation and readback outside
the timed windows. Measure the same two copies and four indexed groups
with a reused plan, rebuilding the identical plan per frame, separate
passes, independent storage or adaptive upload partitions. Only one
setting changes per contrast. Keep normal shared staging as the baseline.
Repeat with only the observable group and its producer live, then without
effects or roots. An empty compile has no GPU sample or submitted FPS.
Check collected evidence again by omitting `--run`. Run the
[external controls](../../../external/README.md#integrated-controls)
and [working tree verification](#working-tree-verification) separately.

## Binding controls

The [8B comparison](../../../../docs/benchmarks/elements.md#binding)
keeps the pass policy and allocator fixed. Use the same environment as
[integrated verification](#integrated-verification), a full checkout
including `5a119db`, a Bake Flecs build and fresh directories.

```bash
set -euo pipefail
out=$(mktemp -d)
graph=benchmarks/vrx/gpu/graph
bash "$graph/paired.sh" "$out/binding" binding
python3 -B "$graph/paired.py" "$out/binding" --reuse --binding --memory
python3 -B "$graph/paired.py" "$out/binding" --reuse --binding --run > "$out/binding/summary.csv"
python3 -B "$graph/binding.py" "$out/binding" --run > "$out/binding/profiles.csv"
bash "$graph/paired.sh" "$out/compact" reuse
python3 -B "$graph/paired.py" "$out/compact" --reuse --compact-repeat --memory
python3 -B "$graph/paired.py" "$out/compact" --reuse --compact-repeat --run > "$out/compact/summary.csv"
bash "$graph/integrated.sh" "$out/effect"
python3 -B "$graph/integration.py" "$out/effect" --effects --run > "$out/effect/effects.csv"
```

[Variants](variants.py) use copies of the compiler sources in the build
directory. `old` restores both original scans. `pairs` uses representatives
and tests all pairs per backing. `slots` uses representatives and an
offset scan. `reads` changes only permission checks. `plan` (also named
`current` in the probes) combines the offset scan with indexed reads.
Run [material cases](../../../external/README.md#persistent-elements)
with these same changes. Use `binding.py` for separate diagnostic counters
and the 100k allocator windows. The latter run with the process defaults
or with glibc mmap and trim thresholds scoped to the child process.

The `--effects` audit uses the dedicated query layer. Every live first
pass must draw exactly one indexed triangle and produce samples. A paired
negative control suppresses just that draw. Fully culled frames must emit
no passes or draws. Omit `--run` to replay the recorded checks. Omit both
`--run` and the separate `--memory` command to recheck paired samples.
