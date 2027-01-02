# First-index replay and frame delivery

**Keep slice binding in production.** On 2027-01-02, the private replay at
`a75f9ef` improved replay, renderer wall time and completed FPS in all 16
pairs with 10,000 unique resident meshes. The result depended on reusing
the native index binding. With alternating index widths, renderer wall time
rose in 11 of 16 pairs. A direct → indirect → direct sequence on one nonzero slice
also costs two extra binds. The evidence supports the packed direct case
and leaves a general switch unjustified.

[Reproduction](../../benchmarks/external/README.md#first-index-replay) ·
[Individual frames](../data/first-index-a75f9ef/samples.log.gz) ·
[Run statistics](../data/first-index-a75f9ef/summary.csv.gz) ·
[Paired comparisons](../data/first-index-a75f9ef/paired.csv)

## Controls and checks

The [build](../../benchmarks/external/build.sh) links the production replay
and two extra objects built from the same SDL GPU and Vulkan sources with
`VRX_TEST_FIRST_INDEX`. The [probe](../../benchmarks/external/probes.c)
selects the replay function once per process. Both use the same executable,
explicit producer, optimized compile, full submission validation, staging
policy, shader binaries and three slots. This controls for unrelated code
layout changes in the [earlier experiment](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/backends.md#addressing-and-t2).
No patch or T2 format change enters the comparison.

- All 22 four-frame runs passed Khronos synchronization validation through
  slot reuse. The separate 22 full audits ran for 207 frames each. Across
  both sets, 178 offscreen readbacks passed per-instance color checks and
  full BGRA comparisons against strict SDL GPU reference images. Validation
  sampled frames 1 and 4. Audits sampled 1, 106 and 207, plus 49, 50, 99
  and 100 around the asteroid wrap.
- For each workload the [SDL slice audit](../../benchmarks/external/addressing.c)
  saved all T2 bytes and each used upload including generated records.
  The three other audits matched them byte for byte before unmap. The
  logs retain frame digests, counts and sizes. Timed runs use the same
  deterministic inputs with the file comparisons, digests and readbacks off.
- The [Vulkan layer](../../benchmarks/support/gpu/external_audit.h) checked
  11,592,000 direct draws across both backends. It followed the actual
  uploaded buffers, widths, vertex and index offsets, first index, zero
  base vertex and zero first instance. Repeated local triangles contain
  the same indices, so matching pixels alone could miss a bad index address.
  Every audited copy matched the cached host to device-local control
  (memory flags 14 → 1). The checker also matched passes, descriptors,
  vertex binds, draw and instance counts, bytes and regions.
- The [headless comparison](../../TODO-DONE.md#verify-addressing-before-timing)
  at the starting revision covers both widths, corrupt commands, shader IDs
  and indirect arguments, including indexed runs. The device timings here
  cover direct draws only.

## Unique resident meshes

Each frame had 10,000 vertex binds and 10,000 indexed draws. Native index
binds fell from 10,000 to one on both backends. The trial binds offset
zero and draws at element `3 × mesh`. Both paths select vertex byte
`60 × mesh` and index byte `6 × mesh`.

Medians across four runs per row, slice → first. Times are µs. CPU is
aggregate process CPU per continuous frame including preparation. P99
measures individually drained latency. FPS counts completed frames.

| Backend | Draw counter | Replay | Renderer wall | GPU | CPU | FPS | P99 |
|---|---|---:|---:|---:|---:|---:|---:|
| SDL GPU | on | 996.1 → 812.6 | 1701.4 → 1517.4 | 213.9 → 201.5 | 1794.1 → 1625.0 | 558.2 → 615.5 | 2228 → 1916 |
| SDL GPU | off | 990.8 → 834.7 | 1697.0 → 1554.1 | 214.1 → 201.4 | 1791.8 → 1630.0 | 558.6 → 614.1 | 2109 → 2072 |
| Vulkan | on | 586.3 → 510.8 | 1292.2 → 1207.1 | 201.1 → 186.8 | 1385.4 → 1302.3 | 722.9 → 768.7 | 1831 → 1644 |
| Vulkan | off | 566.7 → 499.0 | 1264.7 → 1216.7 | 201.2 → 186.7 | 1374.1 → 1300.9 | 728.5 → 769.5 | 1638 → 1620 |

The median paired replay savings with counting on / off were 184 / 164 µs
on SDL GPU and 72 / 71 µs on Vulkan. The direction held in both orders.
Drained P99 improved in 11 of 16 pairs, only four of eight without counting.

## Isolating asteroid wall time

Each frame projects 50,000 live Flecs instances and scatters matrices
into the same 1,000 mesh bins. Opaque ordering visits ten materials
with 100 draws each. Record offsets follow mesh order. The fixed case
uses one resident U16 buffer. The handle control alternates two such
buffers in actual draw order. The width control alternates U16 and U32
in 12-byte slots in one buffer. The dynamic case uploads geometry into
the selected slot with vertex and index strides of 60,160 and 6,144 B
between slots. These changes apply equally to each side of a pair.

**Native index binds fell from 1,000 to one for fixed and dynamic bins.**
Both alternating controls kept 1,000 binds. Vertex binds stayed at 1,000.
The table reports median paired differences, first minus slice, in µs
except FPS and win counts. The remaining time is renderer wall minus replay on
each frame. Preparation is outside renderer wall. Each statistic is
computed separately, so medians need not add. Wins count lower replay,
lower wall and higher FPS out of four pairs, in that order.

| Bins | Backend | Counter | Replay | Wall less replay | Wall | Prepare | FPS | Drained P99 | Wins |
|---|---|---|---:|---:|---:|---:|---:|---:|---|
| Fixed | SDL GPU | on | -18.1 | -8.9 | -31.4 | -10.2 | +9.4 | +89.4 | 4 / 3 / 3 |
| Fixed | SDL GPU | off | -20.2 | -25.1 | -44.0 | -45.2 | +20.7 | -148.2 | 4 / 3 / 3 |
| Fixed | Vulkan | on | -9.5 | -7.2 | -17.5 | +1.7 | +2.3 | +107.8 | 4 / 4 / 2 |
| Fixed | Vulkan | off | -11.0 | +3.9 | -6.5 | -5.5 | +0.5 | -1.0 | 4 / 4 / 2 |
| Dynamic | SDL GPU | on | -23.0 | -9.0 | -37.3 | -31.8 | +21.9 | +23.5 | 4 / 3 / 2 |
| Dynamic | SDL GPU | off | -23.8 | +4.4 | -17.7 | +15.8 | +5.6 | +17.4 | 4 / 3 / 3 |
| Dynamic | Vulkan | on | -12.1 | -19.0 | -33.4 | -21.3 | +11.3 | -49.4 | 4 / 4 / 3 |
| Dynamic | Vulkan | off | -13.1 | -14.1 | -28.7 | -24.4 | +9.5 | -66.2 | 4 / 3 / 3 |
| Handles | SDL GPU | on | -6.2 | -8.9 | -14.1 | -23.8 | +3.5 | -61.4 | 3 / 2 / 2 |
| Handles | SDL GPU | off | +1.5 | +5.4 | +8.6 | -8.3 | -6.2 | -215.2 | 1 / 2 / 2 |
| Handles | Vulkan | on | +0.5 | -7.0 | -5.6 | -4.0 | +14.8 | +2.9 | 2 / 3 / 3 |
| Handles | Vulkan | off | +5.9 | +13.2 | +19.5 | +33.8 | -10.2 | -13.4 | 1 / 1 / 2 |
| Widths | SDL GPU | on | +10.7 | +17.3 | +24.0 | +25.2 | -16.5 | +63.5 | 0 / 1 / 1 |
| Widths | SDL GPU | off | -7.8 | +12.6 | +1.2 | +5.7 | -0.3 | -37.4 | 3 / 1 / 2 |
| Widths | Vulkan | on | +5.2 | +15.9 | +19.7 | +7.7 | -16.2 | -2.5 | 1 / 1 / 1 |
| Widths | Vulkan | off | +7.6 | +11.9 | +17.5 | +9.3 | -8.8 | +6.7 | 1 / 2 / 2 |

**Removing binds helped replay in all 32 fixed and dynamic pairs.** Wall
improved in 27, FPS in 21 and drained P99 in 16. In the five pairs with
longer wall time, replay still saved 9–13 µs. The rest of the renderer
took 13–53 µs longer, including increases
of 4–16 µs in packing and 3–26 µs in validation. Preparation rose by 37–84 µs.
For example, SDL fixed run 3 with counting saved 12.8 µs in replay but
lost 32.4 µs in wall and 27.8 FPS. Packing rose 15.6 µs, validation 23.6 µs
and preparation 46.1 µs. The median slot wait moved by less than 0.1 µs.
The loss also appeared in the reverse order without counting in run 4.

**No reliable saving survived alternating bindings.** With alternating
handles, first index improved wall time in 8/16 pairs. With alternating
widths, it improved replay and wall time in 5/16 each, and FPS in 6/16.
Of the eleven pairs where wall time rose, nine included slower replay
and ten included increases elsewhere in the renderer. The SDL
replay ranking reversed with counting off. The paired measurements
separate these costs but cannot attribute changes in packing, preparation
or validation to the index instruction. Median asteroid preparation alone
took 1.32–1.45 ms, much longer than the replay differences.

## Binding cost and decision

For a single inherited T2 bind at a nonzero offset, direct → indirect →
direct requires native offsets zero → slice → zero under the trial.
[Both command targets](../../vendor/vrx/README.md#index-addressing-at-replay)
observed three binds instead of one. Indirect arguments and run offsets
must remain relative to the selected slice. The two extra binds are
measured command counts. Their elapsed cost and frequency in applications
remain unknown. Applying the unique-mesh savings per bind to this sequence
would assume identical driver work.

Retain the production slice binding and the explicit T2 operands. At the
four-pair limit, the width losses and variable delivery outweigh the case
for a general change. Reconsider if representative streams show sustained
direct binding reuse and a matched trial improves completed FPS in both
orders and counter settings without recurring wall or tail losses. Include
actual mixed transitions in that trial. To isolate residual host variation,
alternate replay on the same captured asteroid input in one process before
attributing small wall changes to the backend.

## Work and storage

All values are bytes per frame except the last column, which gives retained
Vulkan allocation bytes across the process after drain, SDL GPU / native.
They were identical across replays for each backend. Peak is the compiler's
reported working set. Every pair had equal useful and transferred payloads.

| Input | T1 | T2 | Peak | Uploaded / regions | Retained Vulkan bytes |
|---|---:|---:|---:|---:|---:|
| Unique | 800,000 | 680,140 | 3,120,284 | 800,000 / 1 | 105,645,856 / 11,482,144 |
| Fixed | 80,000 | 68,356 | 4,232,500 | 4,000,000 / 1 | 114,651,856 / 28,360,144 |
| Handles or widths | 80,000 | 68,356 | 4,232,500 | 4,000,000 / 1 | 114,657,856 / 28,366,144 |
| Dynamic | 80,000 | 68,420 | 4,298,688 | 4,066,000 / 3 | 114,783,232 / 28,688,896 |

Each input packet occupied 80 B. T2 used 68.014 B per unique draw and
68.356–68.420 B per asteroid draw. The producer supplied one packet per
draw, representing one or 50 instances on average. The handle and width
controls each added 6,000 B of resident indices. RSS after drain ranged
from 154.1–154.3 MB for unique SDL GPU and 120.1–124.5 MB for unique
Vulkan, and 178.0–182.6 / 146.1–146.8 MB for asteroids. RSS includes the
driver and host data. No renderer storage or allocation policy changed.

## Measurement boundaries

Ryzen 7 7800X3D, Linux 7.3.0-27, GCC 15.3, SDL 3.5.0, Vulkan headers
1.4.357, RTX 5080, driver 620.85.02, NVIDIA ICD. The GNU C11 build
used `-O3 -DNDEBUG -DFLECS_NDEBUG -pthread` for the main program,
`-O3 -DNDEBUG` for the two private replay objects and `-O3` with
assertions enabled for the timing layer.
Flecs came from `fa6554710d0ddf8b87282aadcad574202493f580`.
[Shader header hashes](../data/first-index-a75f9ef/shaders.sha256)
cover both stages. The desktop shared the GPU, with [5% utilization
before](../data/first-index-a75f9ef/pairs-before.csv) and [3% after](../data/first-index-a75f9ef/pairs-after.csv).
No fixed clocks or thread pinning. This is one device, offscreen at
800 × 600, one renderer thread, without presentation.

The [runner](../../benchmarks/external/integrated.py) checked 204 processes
and 37,762 CPU/GPU frame pairs. After validation and audits it timed 80
adjacent pairs across five workloads, two backends and two counter settings.
Rounds 1 and 3 ran slice first. Rounds 2 and 4 reversed the order.
Only the per-draw counter changes between timing layers. Each process
had one cold and four more warm frames, then 101 continuous and 101
individually drained frames. All runs count, including losses.

- Replay is CPU time in the selected native replay function. Renderer wall
  covers entry through submission, including slot wait, packing, recording,
  compile and validation. Process CPU uses the continuous host window
  through drain divided by 101. Renderer-only CPU is also in the samples.
- GPU is top-to-bottom command-buffer duration including uploads. Completed
  FPS is 101 divided by the sum in seconds of consecutive GPU end intervals,
  including idle gaps. Preparation affects throughput. Drained latency
  covers renderer entry through device idle. CPU and GPU overlap.
- The run CSV retains nearest-rank P50/P95/P99, setup, waits, CPU stages,
  completion intervals, allocation peaks and command sizes. Drained P99 is
  the second slowest of 101 frames. Four short repeats cannot establish
  stable tail behavior. The [paired summary](../../benchmarks/external/addressing.py)
  takes medians across run statistics and separately across within-pair
  differences, without pooling frames.

## Verify the samples

From the repository root with Bash and Python 3, replay the raw samples
and compare both summaries. The test also rejects altered replay modes,
stream coverage, addresses, bind counts, transfers, T2 digests and order.

```bash
set -euo pipefail
data=docs/data/first-index-a75f9ef
(cd "$data" && sha256sum -c SHA256SUMS)
sha256sum -c "$data/shaders.sha256"
python3 -B benchmarks/external/integrated.py addressing "$data" | cmp - <(gzip -dc "$data/summary.csv.gz")
python3 -B benchmarks/external/addressing.py "$data" | cmp - "$data/paired.csv"
python3 -B -m unittest discover -s benchmarks/external
```
