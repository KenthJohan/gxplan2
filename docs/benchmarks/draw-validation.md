# Draw validation

15.1 verified 2027-01-01 on `work-model`, starting from `9af4e82`.
[Reproduction and field guide](../../benchmarks/vrx/gpu/validation/README.md) ·
[Original samples](../data/vrx-15.1/) ·
[Process medians](../data/vrx-15.1/windows.csv) ·
[Host medians](../data/vrx-15.1/host/medians.csv)

**Keep the production validator.** Both historical increases reproduced
inside full validation, including a second walk before driver replay.
Unique geometry spends most of its time on physical commands and binding
changes. Two populated views spend most of theirs traversing records.
Moving the range proof to each contiguous part of an input cut the latter
walk from 21.74 to 6.45 µs. It lost every unique and ungrouped mixed pair
on real mappings. There is no demonstrated completed-frame improvement.

## Unchanged controls

[Original direct comparison](integrated-9.md#disabled-direct-paths) ·
[Original two-view comparison](integrated-9.md#host-validation-and-placement) ·
[Fresh controls](../data/vrx-15.1/controls/)

The unchanged runs came first. Rebuild the pre-9.1 unique control
`537d503` and the pre-9.5 view control `d729bb7` alongside the original
comparison revision `678ff78` and current `9af4e82`. The table gives
submission validation in µs. The last columns use medians of ratios
within pairs. They can differ from ratios of column medians.

| 10k workload | Earlier | 678ff78 | 9af4e82 | 678ff78 / earlier | 9af4e82 / earlier |
|---|---:|---:|---:|---:|---:|
| Unique SDL | 251.98 | 264.36 | 263.29 | 1.049 | 1.045 |
| Unique Vulkan | 241.02 | 265.37 | 264.10 | 1.103 | 1.096 |
| Two views SDL | 20.29 | 21.94 | 21.89 | 1.081 | 1.079 |
| Two views Vulkan | 20.24 | 22.19 | 21.90 | 1.094 | 1.082 |

Validation rose in every pair, eight per API on unique and four per API
on views. The historical Vulkan change was 249.7 → 273.7 µs (+9.4%).
The fresh `678ff78` ratios were 1.103 detailed and 1.100 light. The
direction and scale reproduced. Absolute times and the SDL magnitude
depend on the build. GCC emitted byte-identical validator assembly for
`678ff78` and `9af4e82` in the controlled builds.

The following are separate current stage medians in µs. Compile includes
record generation. Replay includes backend and driver calls. GPU time
uses device timestamps. These clocks overlap or omit other work.

| Workload | Compile SDL / VK | Validate SDL / VK | Replay SDL / VK | GPU SDL / VK |
|---|---:|---:|---:|---:|
| Unique resident | 304.71 / 305.18 | 263.29 / 264.10 | 1027.64 / 593.94 | 214.10 / 201.12 |
| Two views, fresh graph | 7.07 / 7.15 | 21.89 / 21.90 | 5.75 / 4.65 | 73.95 / 69.17 |
| Mixed resident, 2,001 inputs | 71.93 / 70.03 | 67.19 / 65.74 | 193.36 / 120.62 | 75.74 / 73.66 |
| Mixed automatic, 10k inputs | 165.72 / 168.07 | 76.68 / 78.49 | 199.49 / 124.18 | 90.80 / 82.11 |

Unique uses one owner, 10k selections, draws, vertex binds and index
binds, 800,000 T1 bytes and 680,140 T2 bytes. Both mixed producers
emit 2,001 draws and 10k records. Resident groups the final 8k equal
meshes into one selection after 2k singletons. Automatic keeps 10k
singletons and uploads geometry. T1 is 160,080 / 800,000 bytes and T2
136,208 / 136,272. Their difference includes residency. The sealed
experiment below holds geometry fixed.

Two views use two owners, two logical selections, two draws and two
passes at 160 / 416 bytes of T1 / T2. Clamp each view to 8,192
records. Uploads total `1280224 + 16*N` bytes for N visible records.
Separating the four populations within each window gives a direct
record-count test at constant calls and owners. Both APIs pooled, in µs.

| Total records | d729bb7 | 678ff78 | 9af4e82 |
|---:|---:|---:|---:|
| 8,704 | 14.97 | 16.11 | 16.05 |
| 9,729 | 16.61 | 17.95 | 17.87 |
| 12,000 | 20.37 | 22.05 | 21.96 |
| 14,192 | 23.95 | 25.99 | 25.86 |

The increase to `678ff78` grew from 1.14 to 2.04 µs, about 0.13–0.14 ns
per record across the four populations. Two owner resolutions per frame
cannot account for that slope. The [CPU record loop](../../vendor/vrx/src/rendering/backend/validate.c)
has the same source between those revisions. The diff in that file adds
indirect run handling around the draw dispatch. Generated code changed.
The exact instruction or cache effect responsible remains unresolved.

## What a full walk costs

The [sealed host probe](../../benchmarks/vrx/gpu/driven/host.c) runs the
real validator on a frozen SDL test frame with two reservations, 64-byte
payloads and 16-byte records. The hit cases consume only the first
reservation. All rows have 10k records. Times are µs across 32 process
medians per column. `--validation` selects only these walks. The extended
fixture uses the grid's 60-byte triangles with 20-byte vertex stride.
Use the pinned sources for historical fixture replay.

| Selections and commands | 537d503 | 678ff78 | 9af4e82 | Private |
|---|---:|---:|---:|---:|
| One selection, one draw | 17.04 | 17.21 | 17.21 | 6.14 |
| Same with logical IDs | 17.79 | 18.28 | 18.29 | 6.26 |
| 10k singletons, one draw | 17.09 | 18.47 | 18.72 | 30.82 |
| Same, alternating owners | 28.11 | 79.91 | 79.55 | 43.51 |
| 10k singletons, 10k draws of one mesh | 114.46 | 121.89 | 121.78 | 138.04 |
| 10k singletons, 10k unique meshes | 229.33 | 244.93 | 243.84 | 291.28 |
| Mixed, 2,001 inputs and draws | 62.05 | 65.94 | 65.42 | 63.07 |
| Mixed, 10k inputs and 2,001 draws | 62.94 | 68.12 | 68.13 | 85.61 |

Paired differences isolate the following costs. As in the
[earlier command study](command-validation.md), changing the command
mix changes instruction and memory behavior. Do not sum the medians.

- **Records and IDs.** One logical record cost 0.14 µs. The current
  long logical input cost about 1.82 ns per additional record. Logical
  IDs added 1.06 µs over 10k on one long input. Splitting only the mixed
  tail into singletons added 2.20 µs at fixed geometry and calls.
- **Physical draws.** Adding 9,999 draws of the same mesh at fixed
  records, selections and owner cost 97.02 → 102.71 µs from pre-9.1 to
  current, or 10.27 ns per extra draw today. Changing to unique geometry
  at the same draw count added 115.80 → 123.28 µs, or 12.33 ns per
  additional geometry change. These include the command stream, table
  and registry checks. Both increments grew. Neither isolates a single
  added branch.
- **Owner changes.** Alternating owners with one draw added 10.93 →
  60.92 µs. [Owner lookup](../../vendor/vrx/src/rendering/resources/upload.h)
  previously handled a frame request inline. Today a miss resolves a
  frame request or resident table, layout and effective buffer. A hit
  still checks bounds and stride. Vertex and index changes alone do
  not invalidate that payload proof. The unique control stays on one
  owner and uses default IDs.

### Matched owner and ID controls

The [producer experiment](../../benchmarks/vrx/gpu/validation/owners.patch)
holds 10k singleton inputs, resident geometry, draw order, total bytes
and two adjacent 5k reservations fixed. Store matrices consecutively or
pack even and odd matrices separately so successive inputs alternate
owners. The addresses change with the packing. Toggle logical IDs
independently. The grid shader observes the selected matrix. ID
correctness also needs the command checks below.

[Real submission medians](../data/vrx-15.1/owners/) in µs, 16 processes
per cell across APIs, layouts, orders and counter settings. The last
column is the median paired cost of 9,998 additional switches with
default IDs on the first and repeated walk.

| Draws | Two runs | Alternating | Two runs with IDs | Alternating with IDs | Switching, first / sealed |
|---:|---:|---:|---:|---:|---:|
| 1 | 19.04 | 79.15 | 18.89 | 76.69 | +60.22 / +60.43 |
| 2,001 | 67.91 | 127.11 | 68.48 | 125.68 | +58.74 / +58.86 |
| 10,000 | 264.38 | 310.17 | 265.71 | 312.05 | +46.80 / +43.97 |

All 48 default-ID pairs cost more when alternating. Logical mode at two
owner runs changed the first walk by −0.15, +0.81 and +1.50 µs in paired
medians. With alternating owners the direction varied by workload.
Owner locality matters. A fixed price per ID or switch would overstate
what these measurements identify.

## The same mapping before replay

Entry offsets are bytes modulo 4096. Compare `678ff78` with its earlier
control. Each cell gives the paired ratio for the original validation
clock followed by the ratio for a full repeated walk on the exact same
mapping in each process. Each uses eight pairs per API and offset.

| Workload | SDL 16 | SDL 48 | Vulkan 16 | Vulkan 48 |
|---|---:|---:|---:|---:|
| Unique | 1.099 / 1.100 | 1.054 / 1.051 | 1.042 / 1.046 | 1.088 / 1.097 |
| Populated views | 1.079 / 1.083 | 1.078 / 1.083 | 1.079 / 1.085 | 1.080 / 1.082 |

Both first and repeated walks rose in 32/32 pairs per workload. The
same counts hold for `9af4e82` against the earlier controls. Identical
current executables had first-walk median ratios of 0.997–1.005 across
these cells. One view self pair reached 1.174. Use multiple repeats.

The isolated host probe was less consistent. Across offsets 0, 16, 32
and 48 the unique ratios were 1.006, 1.090, 1.127 and 1.004. One long
logical input against `d729bb7` gave 0.995, 1.056, 0.992 and 0.999.
It lacks the second view and real frame metadata. The
[operand experiment](integrated-9.md#host-validation-and-placement)
and a single host layout cannot identify a universal instruction fix.

## A proof per input fragment

The frozen selection determines an arithmetic progression independent
of the writable record table. The current walk checks the mapped
address for range and alignment, then compares it to that progression
for every record. GCC emits integer division for the stride check.
Once the first address is aligned inside its owner and the entire
progression fits, exact equality with every expected address implies
the same range and alignment. The proof must use the active binding.
An owner hit on its own cannot justify accepting another address.

The [private experiment](../../benchmarks/vrx/gpu/validation/fragment.patch)
validates the first byte and checks `count * stride <= owner.end - first`
in wide arithmetic at each input/draw intersection. It checks logical
mode there and compares every offset, sequence, local ID and reserved
word. Default IDs must be zero. A split resumes the local index and
rechecks the proof. Only a new selection resets that index. The
existing table source, exact destination and length, generation, draw
and effect checks, binding invalidation, pinning and retirement stay
in force. The experiment adds no metadata or cached approval.

Private / full sealed P50 on `9af4e82` mappings, eight pairs per cell.
The counts omit the second execution of the identical binary.

| Workload | SDL 16 | SDL 48 | Vulkan 16 | Vulkan 48 | Slower |
|---|---:|---:|---:|---:|---:|
| Unique | 1.023 | 1.137 | 1.030 | 1.163 | 32/32 |
| Populated views | 0.295 | 0.296 | 0.298 | 0.298 | 0/32 |
| Mixed resident, grouped tail | 0.888 | 0.981 | 0.889 | 1.011 | 7/32 |
| Mixed automatic, singleton tail | 1.165 | 1.239 | 1.164 | 1.236 | 32/32 |

Long inputs amortize one proof over thousands of records. A singleton
pays for the fragment bounds and inner loop every time. The sealed
host comparison also lost 30/32 unique and 32/32 singleton mixed
pairs. The grouped tail won all 16 mapped pairs at offset 16 but lost
six of eight Vulkan pairs at 48. A single mixed producer would have
hidden the strongest regression.

**Decision.** Reject this change at the stage comparison. No candidate
authorized a real submission. The extra walks perturb frame times, so
these windows cannot establish completed-frame gains. Reconsider a
long-input proof only if its dispatch preserves the ordinary unique
and both mixed paths across layouts. Require independent command and
lifetime checks and then a gain on completed frames without extra walks.
Keep compiler traversal separate.

## One extra worker and competing simulation

[Unmodified one-worker controls](../data/vrx-15.1/load/) use two
executions of `9af4e82` in both orders and counter settings. Each value
is the median of eight process medians, in µs, idle / busy. Busy runs
add a separate Flecs simulation process on the same affinity mask.
Count only complete ticks within the measurement window.

| 50k unique | Validation | Replay | GPU | Busy tick |
|---|---:|---:|---:|---:|
| SDL resident | 1285 / 1246 | 5815 / 5793 | 1022 / 1013 | 139 |
| SDL dynamic | 1512 / 1504 | 5786 / 5897 | 1123 / 1074 | 139 |
| Vulkan resident | 1278 / 1249 | 2875 / 2904 | 949 / 961 | 138 |
| Vulkan dynamic | 1496 / 1469 | 2899 / 2896 | 1009 / 1047 | 138 |

At 10k resident the one-worker validation controls were 262 / 245 µs
on SDL and 264 / 248 µs on Vulkan. Busy validation had no consistent
penalty relative to idle. At 50k, dynamic geometry added about
218–258 µs at matching load. It changes transfers, bindings and
[coverage checks](../../vendor/vrx/src/rendering/resources/registry.c) for frame
buffers. Replay took roughly twice as long on SDL. These are current
contention controls. They cannot assign a historical whole-frame loss
to the driver, a clock change or the independent simulation.

## Measurement and correctness

Ryzen 7 7800X3D, RTX 5080, NVIDIA 620.85.02, X11, Linux 7.3.0-27,
GCC 15.3, GNU C11 -O3, SDL 3.5.0, Vulkan development files 1.4.357.
CPU 4 for the sealed process and CPUs 4–7 for the rendering processes
and their children. Clocks were not locked. The grid uses the
[pinned external dependencies](../../benchmarks/external/README.md#reproduction).
These results cover one CPU, GPU and compiler.

- Rebuild forward and backward, reversing compilation of the private
  and stock validators. Compare executable bytes across builds. Place
  entry points by padding before the symbol, preserving compiler
  choices, and align the following text. Host trials use four entry
  offsets, ordinary and page-aligned staging, four repeats in opposite
  orders and an identical process control. Each of 22 shapes per
  process uses two warm walks then 31 samples. Capture actual table
  and selection address offsets. The host logs describe the last table.
- Run the instrumented real series in order
  [AB 16](../data/vrx-15.1/ab-16/), [AB 48](../data/vrx-15.1/ab-48/),
  [BA 48](../data/vrx-15.1/ba-48/), [BA 16](../data/vrx-15.1/ba-16/).
  Reverse revision, API and counter order on alternate repeats and move
  the self control between builds. Owners use one order per build.
  Each grid process has five initial frames including cold, views six,
  then 101 continuous and 101 individually drained frames. Use continuous
  P50 per process then median across repetitions. Keep the drained tails
  in the logs. Both counter modes retain the full submitting validator.
- The [observer](../../benchmarks/vrx/gpu/validation/sealed.c) runs after
  the original timer and before unmap. Rotate two stock walks and, on
  current, the private walk. Compare successful outputs including slot,
  list, pins and bindings with the submitting result and discard them.
  There is no intervening compile, allocation, record edit or driver
  replay. The calls share the same records, owners, physical commands
  and data placement. Across processes the entry offset is controlled,
  heap placement and all internal branch addresses can still vary.
- Separate audits compare grid images on frames 1 and 4 against strict
  SDL and compare 12 view images with defined buffer readbacks. Verify
  native counts with detailed counters, transfers and placement on the
  grid, T1/T2 lengths, and record and selection checksums outside timing.
  The earlier direct opcode numbers differ. Compare raw command digests
  within each encoding. [Replay](../../benchmarks/vrx/gpu/validation/replay.py)
  verified 704 host cases across six arms, 760 timing processes and
  120,672 paired mappings including audits.
- [Live rejection tests](../../vendor/vrx/tests/equivalence/faults.c)
  corrupt each mapped record in turn and each draw base and push mode.
  Restore and revalidate after each rejection. The original, extended
  and private builds printed identical [equivalence](../data/vrx-15.1/checks/equivalence.log.gz)
  and [Vulkan command](../data/vrx-15.1/checks/vulkan-commands.log.gz)
  logs. The three configurations accepted 312 / 402 / 456 legal
  streams, rejected 88 expected failures each and detected 216 / 252 /
  252 oracle correctness faults separately from 99 count faults each.
  Those totals exclude the new live mutations. Vulkan rejected 12
  unsupported runs per build before replay and identified 18 redundant
  binds per build as efficiency faults only. Planning and integration
  also passed on both walks, covering splits, failed submissions while
  mapped, corrected retries, skipped work and fence-delayed release.

[Check logs](../data/vrx-15.1/checks/) include [exit statuses](../data/vrx-15.1/checks/status.csv).
Two initial fixture attempts (`test`, `check`) exposed const command
storage and a copy counted as a record. The final `commands` run uses
a writable T2 copy and decoded instance counts. `bake-host` passed
after the sandboxed `bake` could not refresh installed headers.
`checked` supersedes an initial `scripts` type error and includes
strict typing, formatting, visibility tests and byte comparisons.
Only the targeted experiment closes. The production library and its
public interface are unchanged.
