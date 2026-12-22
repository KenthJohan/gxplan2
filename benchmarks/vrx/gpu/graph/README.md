# Integrated graph execution

Run from the root with the archived 7E revision, GCC, GNU patch, glslc,
SDL3 and Vulkan with synchronization validation available.

```sh
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
out=$(mktemp -d)
bash benchmarks/run.sh --execution "$out/frames"
python3 -B benchmarks/vrx/gpu/graph/check.py "$out/frames"
```

All arms use the same physical workload per scene. Compare insertion
against 7E, split fields against insertion, exact sizing against 7E,
and schedule-only publication against each of 7E and insertion. The
compiler needs the live work indices and a cut after each copy with a live
outgoing order edge. Public dependency pairs keep every reason. The
independent ordering experiment retains varying state bits by declaration
index through the live permutation. Sequence matching still covers dead
work. No application may mutate descriptions after the join.

Run audits separately from timing. Check public schedules, T2 and instance
bytes per compile mode, full render targets, produced bytes and slot
retirement. Timed frames use the optimized compiler. Compare process CPU
and elapsed time through the final drain as well as individual begin
through submission intervals. Keep publication time separate from the
whole scheduling stage. Track peak simultaneous graph allocations, live
compiler bytes and reusable capacities separately.

## Outputs and scope

The [builder](build.sh) compiles isolated 7E archives with the
[7F.1 probes](../../cpu/graph/probes.patch). The graph, compiler integration,
compute and copy suites run for each build. Private schedule builds
[compare](equivalence.c) public and internal results at every graph call in
the portable graph suite. A [compiler trace](compile_trace.c) compares the
other suites' T2 bytes or rejection text in call order against 7E.
The allocation audit uses the [7F.1 accounting
rules](../../../../docs/benchmarks/graph.md#measurement-boundary). All
timed graph fixtures use whole versions and observable groups, so no
inherited fragments or terminal-root allocations are omitted.

| Build | Change | Control |
|---|---|---|
| `7e` | Full publication, indexed adjacency, heap | 7E |
| `live` | [Private schedule](live.patch) | `7e` |
| `pair` | [Combined reasons](../../cpu/graph/pair.patch) | `7e` |
| `pairlive` | Private schedule with combined reasons | `pair` and `live` |
| `split` | [Column storage](../../cpu/graph/split.patch) | `pair` |
| `exact` | [Exact capacity](../../cpu/graph/exact.patch) | `7e` |
| `reuse` | [Save varying state bits](reuse.patch) | `7e` |

- `audit.csv` records the [independent checks](audit.h) per scene and mode.
  Mode 0 is optimized, mode 1 reference. `outputs.sha256` identifies full
  portable traces, RGBA8 images and the concatenation of public order, dependency pairs,
  T2 and generated tables for each case. Each binary is compared before
  discarding it. `graph_capacity_B` covers the work index, graph pass and
  phase arrays, operation vector and optional varying bits. `span_capacity_B`
  covers both compiler spans and offsets. These capacities can remain
  allocated across builds. `total_reserved` is the peak inside logical
  expansion and analysis, including publication. The counts exclude
  application declarations, probes, driver storage and libc internals.
- `frames.csv.gz` has 101 samples after five warm-ups per scene. One
  process runs all scenes on the same renderer per build, backend and
  order. Reverse both build and device order on even rounds. Readbacks
  follow the drain. Window totals repeat on each row. The [checker](check.py)
  divides them by 101 and reports nearest-rank percentiles separately.
- `cpu.csv.gz` replays the [construction fixtures](../../cpu/graph/run.c)
  once in each order. The `published` column is the verified public pair
  count. For private publication the full public check runs after the
  stop clock. Ordering reuse has no construction change and uses 7E as
  its CPU control.

Use 64-bit Linux, SDL3 with SPIR-V, the Khronos validation layer and a
display for the hidden SDL window. Set the ICD to one device. The native
frame comparison uses one queue and the ordinary staging paths. It has no
per-command GPU timestamps. Run the permanent suite separately for device
intervals, placement and support limits.

## Frozen matrix control

Run `bash benchmarks/vrx/gpu/graph/run.sh OUT BUILD control` with two fresh
directories. The builder pins the runner, CPU probes, portable suites,
support files and shader inputs to 7F.2 (`74f110c`). The 7E control and
compact publication build must reproduce the archived traces and all
scene hashes in both modes. Keep BUILD for full images and binary
schedules, commands and generated tables. The ordinary full sweep uses
the same frozen inputs.

## Working tree verification

Run `bash benchmarks/vrx/gpu/graph/current.sh OUT` with a fresh directory
to compare the current library and fixtures with the [frozen control](../../../../docs/benchmarks/command-validation.md#frozen-graph-control).
This checks portable traces, shader hashes, both backends in both modes,
upload counters, command and output hashes and retirement. The audit
reports compiler peak separately from equivalence checks. Historical
builder allocation probes stay in the archived builds.

For [7H.3](../../../../docs/benchmarks/instance-addressing.md#correctness),
`current.sh` also compares raw `.records` files between backends and saves
their hashes. The historical `.bin` comparison requires 64-byte alignment
and converts only the first word of each generated record into a matrix
index. It verifies the old shader hashes after undoing that conversion
in the indexed vertex shader. The actual shaders have separate hashes.

## 7H control for 8.1

The [7H.4 archive](../../../../docs/vrx-7h4/graph/) keeps the actual T2,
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
