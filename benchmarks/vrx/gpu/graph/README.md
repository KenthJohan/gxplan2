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
builder allocation probes stay in the archived builds.

## Plan reuse

Use the [8.1.3 commands](../../../../docs/benchmarks/reuse.md#reproduction)
to collect or recheck the full comparison and compact repeat. Build with
`paired.sh OUT reuse`. Use `paired.py OUT --reuse --memory` before
`paired.py OUT --reuse --run`. Omit `--run` for saved frames. Keep
`--compact-repeat` on all three steps for the eight-round compact repeat.
Pipe checked summary rows to `recovery.py OUT` for paired recovery estimates.
`mixed.sh OUT` uses that build's extracted sources and shaders.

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

`current.sh` checks successful command bytes and mode order in the portable
traces against hashed 7H.4 controls. Rejected cases include diagnostics
and two invalid buffer registrations now fail before compile. The suites
check those failures. [traces.py](traces.py) validates rejection counts
and work or version IDs. GPU audit runs also check the uncompressed
command, table and reference bytes against the files below.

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
