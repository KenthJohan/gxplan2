# Work equivalence in VRX

This comparison applies the [work model](work-model.md) at the boundary between
recording and replay. It asks which commands a backend may receive for **one**
invocation. The compiler tests use direct indexed draws with logical IDs,
frame payloads, one color target and scheduled buffer copies.
[Vulkan command recording](#vulkan-command-recording) also checks a
compute-produced indexed run and the dependencies recorded for these
fixtures. Neither target executes commands on a GPU.

Use the [current test commands](../vendor/vrx/README.md#headless-command-checks)
for the retained cases. Counts below describe the fixtures and builds at
each revision. Compare each current policy with its own [saved report](benchmarks/work-batches.md#matched-outcomes).

## From rendering to work

| Decision | Rendering rule |
|---|---|
| Semantic legality | Preserve the [phase order](../vendor/vrx/README.md#ordering-and-reference-execution), draw occurrences, selected inputs, required effects, cuts, named results and source of every read. For graphs validate even dead reads, follow data backwards from outputs and effects, preserve explicit order through dead groups and keep each surviving group together. |
| Storage | Fix each allocation, generation, offset and extent. A replacement can share a location only after the last overlapping old read. An export holds its source through exit. VRX additionally [requires a proven direction](../vendor/vrx/README.md#dependencies-and-liveness) for overlapping live writers, from dependencies, explicit order, ancestry or terminal ownership. A safe direction found by search alone is insufficient. |
| Execution capabilities | An indexed call shares pipeline, material, full vertex and index bindings, index count, payload binding, layout and ID semantics. Different frame owners can use one binding. Count every instance against the device limit. A copy needs compatible endpoints and forward adjacency to join. |
| Policy | Smallest ready graph ID, stable state grouping of unordered draws, taking the longest compatible prefix and reference mode's individual calls are implementation choices. Compare both modes against the same feasible set. |

### Draw order and boundaries

Within a pass, separate phases and graph groups keep their declared order
where specified. Obtain intervals in **sequence** order before applying
the following rules. A boundary starts a new interval. An effect occupies
its own interval. No move or batch may cross either cut. In a graph,
put a boundary at the start of a group and isolate each side-effect draw
in an observable group. Physical pass continuation preserves group markers
and draw cuts. These CPU ordering rules provide no memory barrier.

An interval boundary differs from a [break on an operation](work-model.md#expanding-a-batch).
It fixes a cut **between sets** even if their first and last members
change. For each legal order, require a cut wherever consecutive draws
belong to different intervals. A step that must execute alone still
requires its own breaks. Apply these rules before comparing minima.

| Phase | Allowed permutation within an interval |
|---|---|
| Strict, including UI | Increasing unique sequence only |
| Front to back | Increasing unsigned depth, then sequence |
| Back to front, including alpha | Decreasing unsigned depth, then increasing sequence across all states |
| Opaque | Increasing pipeline, material, depth and sequence, in that priority |
| Unordered | Any permutation |

After a legal reorder, concatenate consecutive compatible inputs only with
[batching permission](../vendor/vrx/README.md#draw-contract). Cut a divisible
input only between records. Preserve the same logical step and local indices
across fragments. A raw hardware ID observer or an effect requires the original
call. Array draws retain their matrix and execute individually. Indirect and
device-generated commands have additional producer, addressing and count
contracts outside these fixtures.

### Observation boundary

Use one operation per logical draw, one record per instance and one operation
per scheduled copy. Each **actual** draw or scheduled copy counts as a batch,
including singletons and fragments. Entry transfers populate memory before
the program. They do not contribute to this cost. The compiler's
`stats.batches` counts combined draws only.

| Observation | Evidence in the candidate |
|---|---|
| Operation and parameters | Logical sequence from the selected shader record, effective pipeline, material, index count, current group and clear or preserve action from T2. Sequences are globally distinct here. Depth and ordering flags constrain the legal set and are consumed before replay. |
| Geometry | Resolve the complete effective vertex and index slices, strides and formats to immutable mesh regions. The bounded mesh has two triangle ranges and one index range. |
| Input selection | Replay uploads from mapped sources to their encoded destinations. Follow the actual storage binds, base and instance count. Resolve the absolute byte offset to its original owner and element. Check the ID layout, local ID, ordinal, reserved word and payload value. |
| Read and effect | Keep source tags at physical locations across device copies. Each draw produces one observation of its maximum input token. The effect shader also emits a separate event. These deterministic test functions expose the logical draw and effect stream, without modeling a framebuffer. |
| Output | Read the exported buffer from the final tagged storage, including inherited cells. The copy-only graph also exposes its requested versions and access ranges through the public schedule. |
| Boundaries | Track pass begin, group markers, end and every physical command length. Check the original cuts even when another partition gives the same trace. |

The model uses the shader sequence as the operation name, the owner as
a record label and the absolute byte offset as a constant. Each record reads
a vertex range, an index range and one payload element. The two vertex
ranges have tokens 1 and 2, the indices have token 3, and pipeline 3 emits
the extra effect. All draws use `VRX_GCMD_INDEXED_LOGICAL_IDS`. The default
layout zeros the ID words and cannot support this decoder on its own.

T2 does not serialize arbitrary version names, an effect bit or a work ID
on a copy. Use distinguishable operands and shader behavior. Draw inputs
in these cases select directly defined cells, so their source identifies
the requested version. A read of an inherited gap under an arbitrary alias
would need additional evidence. Keep requested output names separate from
the tags found at exit. Never use an expected operation, scheduler order,
frozen draw or expected selection to supply a missing observation.

## Batch counts

The original comparison below was verified 2026-12-30 on `work-model`
following `f208eb2`. The [headless targets](../vendor/vrx/README.md#headless-command-checks)
now run the [shared production scan](benchmarks/work-batches.md) and
private exchange and selection. Use the [pinned comparisons](#work-on-typed-packets)
to reproduce the two earlier prefix variants.

The [draw cases](../vendor/vrx/tests/equivalence/compiler.c) extend the
[compiler controls](../vendor/vrx/tests/compiler.c). The [copy cases](../vendor/vrx/tests/equivalence/graph.c)
combine [graph reuse and order through dead work](../vendor/vrx/tests/graph.c).
The target links the [independent reference](../vendor/vrx/WORK.md)
directly. The two VRX modes share a scheduler, so neither provides the
expected sequence for the other. The [runner](../vendor/vrx/tests/equivalence/main.c)
prints each case, path, layout, mode, order, cut mask, batch count and minimum.
Bit zero marks a cut after the first expanded record. The device allows two
instances per draw. Both modes use the same fixed bindings, split permissions
and compatible batch classes for the [minimum](work-model.md#three-separate-decisions).

**150 legal streams, 60 expected rejections, 120 detected faults.** Every
row below had the same counts with contiguous, interleaved and shuffled
worker assignments. Workers receive reverse declaration order, with two
contiguous ranges, alternating owners or a fixed scatter over three workers.
Some assignments coincide for one or two inputs. The test uses fresh frames
and real worker arenas. It does not exercise thread races.

| Inputs | Path | Optimized | VRX reference | Minimum |
|---|---|---:|---:|---:|
| Strict UI A B A | Explicit and graph | 3 | 3 | 3 |
| Unordered A B A | Explicit and graph | 3 | 3 | 2 |
| Front to back with a depth tie | Explicit and graph | 3 | 4 | 3 |
| Alpha back to front with a depth tie | Explicit and graph | 4 | 4 | 4 |
| Opaque state then depth | Explicit and graph | 3 | 4 | 3 |
| Equal values from two owners | Explicit and graph | 1 | 2 | 1 |
| One instance then three, divisible | Explicit and graph | 2 | 3 | 2 |
| Two instances, indivisible | Explicit and graph | 1 | 1 | 1 |
| Required interval or graph group boundary | Explicit and graph | 2 | 2 | 2 |
| Two ordered effects | Explicit and graph | 2 | 2 | 2 |
| Intervening copy, 9 → 17 | Graph | 3 | 3 | 3 |
| Intervening copy, 9 → 9 | Graph | 3 | 3 | 3 |
| Writer order through an omitted reader | Graph | 4 | 4 | 4 |
| Opposite writer order | Graph | 4 | 4 | 4 |
| All work omitted | Graph | 0 | 0 | 0 |

**Correctness.** Each [decoded stream](../vendor/vrx/tests/equivalence/decode.c)
matched a feasible reference order with its own cuts. For the three depth
cases, sequences 1, 2, 3, 4 have depths 42, 0, UINT32_MAX, 42.
The orders were 2 1 4 3, 3 1 4 2 and 3 4 2 1 respectively. The tie
between 1 and 4 crosses materials. For the divisible inputs, optimized
emitted two calls of two instances. VRX reference emitted one, two and one.
Both preserved local IDs 0, 1, 2 of the second input.

**Missed opportunities.** Six optimized streams and 30 VRX reference
streams exceeded the minimum by one. The only optimized gap was unordered
A B A. [State grouping](../vendor/vrx/src/rendering/compiler/sort.c) kept the sequence
because pipeline and material matched. [Batch formation](../vendor/vrx/src/rendering/compiler/batch.c)
could only join adjacent equal geometry. With capacity two, A A then B
uses two calls and two distinct vertex ranges require at least two. Painter
order forbids that move. The other reference-mode gaps follow its deliberate
individual-call policy. No timings were taken. A geometry comparison in the
ordering pass could itself cost more than a saved call. Keep both A B A
orders as controls for [early grouping](benchmarks/grouping.md#separating-reordering-from-draw-reduction).

### Storage and rejected inputs

The [replay](../vendor/vrx/tests/equivalence/decode.c) uses two four-element
payload reservations in slot zero, each element a 64-byte repeated word.
The first array is observed at exit. In the replacement cases the joined
export selects its patched version. A transfer changes element 1 only.
The old reader must precede that transfer, and the new reader must follow
it. Both logical orders satisfy the read and explicit pairs, but only one
preserves the shared storage. The exported sources are the import at
0, 2 and 3 and the transfer at 1. This is a stricter profile than the
[general replacement example](work-model.md#two-reads-across-a-replacement)
because each reader occupies its own render group.

In the copy-only cases, P and Q install equal words from distinct source
offsets at the same address. Each reader saves its result to a distinct
export. A fifth operation D reads P but has no live output. With P → D → Q
explicit, P must run first even after D disappears. With Q → P explicit,
the opposite order works. The shared binding rules out both writes before
the first read. No pair of these copies has consecutive ranges at both ends.
The public graph's named accesses and inclusive lifetimes matched the
oracle after converting read and write instants to whole steps. Only T2
supplies actual cuts.

Both VRX modes rejected each row below before publishing commands. The
first two rows run on both paths. The others run on graphs. No row has
a minimum under the full VRX constraints.

| Input | Reason | General reference before VRX restrictions |
|---|---|---|
| Duplicate sequence | Invalid identity in one phase | Invalid operation name |
| Three indivisible instances | Device limit two | Safe order, unsupported partition |
| Transfer forced before the old reader | Would destroy the old source | No safe order |
| Required break inside a render group | VRX requires a new group | Minimum two |
| Side effect sharing a group | VRX requires isolation | Minimum two |
| Only D → Q explicit | P → D is now data only. No surviving proof orders the writers. | Two safe directions, minimum four |
| P then Q forced before P's reader | Both versions use one word | No safe order |
| Cycle through unused D | Coverage and cycle checks precede culling | Invalid program |

The ambiguous case is a real difference in admission rules. Adding the
scheduler's chosen order to the general program would hide that difference.
Keep the [proof requirement](../vendor/vrx/README.md#dependencies-and-liveness)
in the renderer mapping. The reference allows one class per batch.
Giving each copy its own class is exact here because no two can join. In general, forward adjacency is directional and
cannot be expressed by equality of classes alone. The comparison makes no
claim about minimum counts for arbitrary copy runs.

### Fault controls and verification

[Mutations](../vendor/vrx/tests/equivalence/faults.c) change copies of
command or mapped bytes **before replay**. The draw tests verify that
the first array's exit values and source tags stay fixed. For each cut
fault, the same decoded trace passed with the original cuts, isolating
the boundary error.

| Change | Checks | Result |
|---|---:|---|
| Change sequence, reset the last local ID, substitute another equal-valued owner, redirect a pushed base or change the vertex slice | 60 | Wrong trace |
| Reverse two effects with identical payloads | 12 | Wrong event order |
| Move the 9 → 9 copy before the first reader | 6 | That reader sees the copy's tag at the same address and value |
| Change a group marker or turn a clear into a load | 12 | Wrong group or attachment action |
| Split an indivisible draw or remove a required break | 18 | Bad cut with identical expanded steps |
| Change only a [public scheduled read's version](../vendor/vrx/tests/equivalence/graph.c) | 12 | Wrong request with unchanged order, physical source, cuts and outputs |

As a positive control, swapping two independent shader records gave a
different legal order in all 12 owner cases. A redirected base across a
marker initially exposed an observer error. Joining fragments by sequence
alone lost the change of group. The decoder now compares effective state
and group identity before joining, and preserves both occurrences.

The warnings-as-errors build used GCC 15.3 and SDL 3.5 on x86-64 Linux.
Address, undefined behavior and leak sanitizers produced the same results.
LeakSanitizer could not inspect the sandboxed process at exit, so the same
instrumented binary ran outside the sandbox. The isolated [C11 suite](../vendor/vrx/WORK.md#verification)
passed all ten groups. The standalone VRX portable and compiler tests passed
without the work test target. No production code, reference logic or
execution contract changed. These results cover finite fixtures with
symbolic mesh inputs and simulated shader observations, without native
submission, reusable plans or a performance comparison.

## Reusable plans

The [specialization comparison](benchmarks/specialization.md#graph-projections)
ran identical fixtures against `3584321` and the shared traversal. Both
produced the same **240 legal streams, 88 expected rejections and 180
detected faults**. The original explicit and fresh graph observations
matched the earlier runner line for line. The extra rows use one plan
per definition across three worker layouts and both modes. Decode the
actual commands against the chosen plan's roots. A fresh join is absent
on this path.

| Additional plan checks | Count | Observations |
|---|---:|---|
| Legal draw and copy streams | 72 + 18 | Same orders, cuts and counts as the corresponding fresh graphs. Of 18 above minimum, three optimized cases were unordered A B A. The remaining 15 used individual reference calls. |
| Rejected definitions | 4 | Premature replacement, ambiguous writers, clobber and a cycle through unused work fail once at setup. The general reference still admits two directions for the ambiguous binding. |
| Rejected frames | 24 | Duplicate sequences, oversized indivisible instances, an interior break and an unisolated effect each fail in all six configurations. |
| Faults | 60 | Repeat draw, effect, group, attachment and cut mutations on plan commands. Version-only mutations still apply to public inspection. |

Across all paths 54 streams exceeded the minimum. The separate cycle
diagnostic check retries a sealed frame in each mode and contributes no
stream to these counts. See the [native checks](benchmarks/specialization.md#renderer-checks)
for the image, buffer and retirement tests.

## Early draw grouping

The input to the oracle is the **original** list of operations, before
worker assignment or grouping. Keep the binding, capacity, phase, group,
export and effect observations above. A producer may factor a shared state
out of several inputs if expanding the result recovers a permitted trace
and partition for that same invocation.

1. Establish unique sequences before grouping. Concatenate worker lists
   only when they cover consecutive ranges in order. Interleaved lists
   need a merge by sequence. Split at boundaries and isolate effects
   before applying the phase rule. A stable material bin preserves an
   equal-depth tie. It cannot move mesh A ahead of B at that tie in
   an opaque phase. Only the unordered comparison grants that freedom.
2. Share a header only across compatible direct draws in the same
   interval, work group and typed source array. Keep a member's original
   sequence, first element and count. The array provides the owner,
   generation, version, base and stride. Check each range separately.
   The bounding interval of two disjoint reads would also read the gap.
3. Keep the selection of every original input through submission. With
   capacity two, expanding one instance then three into two calls gives
   local IDs `0 0 | 1 2`. Neither the header nor a new physical call
   starts the second input again. Check actual uploads, bindings, bases
   and cuts with the independent decoder. A correct image alone cannot
   distinguish the two owners of the value seven.

The [historical producers](benchmarks/external.md#grouping-before-recording)
can give a combined run one new sequence or scatter the matrices into
different slots. These controls have a weaker observation contract. Keep
them separate from a comparison with observable IDs and fixed addresses.

The [private comparison](benchmarks/grouping.md#equivalence-before-measurement)
checked 330 legal streams, 88 expected rejections and 216 detected
faults. The production comparison at that revision retained its original
inputs and counts. In the variant, reference execution emits one call per header
subject to capacity. The oracle still observes every original input.
Only unordered A B A may become A A B in the equal-state fixtures.
The [frame measurements](benchmarks/grouping.md#same-order-same-draws)
separate that change in order from sharing state at fixed order.

## Moving interval boundaries

The [9B review](benchmarks/grouping-review.md#a-moving-interval-exposed-a-false-minimum)
adds two explicit cases. At capacity two, unordered materials
`A1 | B2 A3` permit orders 123 and 132. Both need three calls. Flipping
the second interval cannot join 1 and 3. With equal state and front-to-back
depths `0 | 2 1`, order 132 permits either two or three calls. Draw 2
can now join 3. Attaching the cut to draw 2 gives the wrong answer in
both cases. In these all-live phases, sequence precedence fixes the
expanded record count on each side. The [comparison](../vendor/vrx/tests/equivalence/compiler.c)
requires the corresponding cut in every legal partition.

The [extended run](data/vrx-9b/checks/equivalence.log.gz) passed 252
production streams (57 above minimum) and 342 private streams (48
above minimum), with 88 expected rejections each and 186 / 222 detected
faults. Each build rejects six extra attempts to remove the moving cut.
Earlier rows and production ordering are unchanged.

## Compiler command counts

Run `bash vendor/vrx/tests/run.sh --equivalence` from the repository root.
All builds use the SDL test device at capacity two. The [runner](../vendor/vrx/tests/equivalence/main.c)
checks each result in three stages.

1. **Correctness.** Compare the [decoded T2 and tables](../vendor/vrx/tests/equivalence/decode.c)
   with all feasible orders and partitions of the original inputs. Keep
   the [read sources, IDs, effects and exports](#observation-boundary).
   Both [moving boundaries](#moving-interval-boundaries) now also run
   on fresh graphs and reused plans. A clear followed by a stored color
   load gives two logical groups in one physical pass. The marker
   preserves bindings and requires a draw cut.
2. **Efficiency.** Derive [bounds](../vendor/vrx/tests/equivalence/counts.c)
   from the matching reference order and device profile. Optimized draws
   plus scheduled copies must reach the global minimum. Allow one extra
   call only for the [separated repeats](#selection-on-native-packets)
   when that order itself requires it. The original matrix had just
   [unordered A B A](#batch-counts). Reference mode issues individual
   calls per input packet subject to capacity. The [fixtures](../vendor/vrx/tests/equivalence/compiler.c)
   identify shared private headers independently of the producer.
3. **Accounting.** Compare decoded counts with [compiler statistics](../vendor/vrx/README.md#measurements).
   Count a combined draw once if it spans a T1 packet boundary. Count
   each generated table as a request even when uploads merge. Include
   scheduled copies in total bytes and regions while keeping them separate
   from producer and table bytes. The [copy fixtures](../vendor/vrx/tests/equivalence/graph.c)
   have no pair with adjacent ranges at both ends.

The runner prints binds as pipeline / material / buffer. Each physical
pass or pipeline change requires a material, vertex, index and two storage
bindings. Only the vertex binding varies with the mesh. These materials
have no samplers. Each draw needs a base push and one 16-byte record per
instance. Encoded byte bounds use the sizes of the required T2 commands.

| Strict five-input case | Optimized / reference draws | Binds in either mode | Passes | Optimized / reference upload regions | Bytes |
|---|---:|---:|---:|---:|---:|
| Materials 7 7 7 9 7 on pipeline 0 | 4 / 5 | 1 / 3 / 4 | 1 | 1 / 7 | 512 + 80 |
| Material 7 on pipelines 0 0 0 1 0 | 4 / 5 | 3 / 3 / 12 | 1 | 1 / 7 | 512 + 80 |

The first three inputs share state and need two calls at capacity two. The next
two transitions each require another call. Two adjacent 256-byte
reservations and five records occupy one contiguous transfer in optimized
mode. Reference uploads each reservation and each of five tables separately.

**Verified 2026-12-31** on `work-model` starting at `1c7a9af`. Within
each path and mode, counts agreed across contiguous, interleaved and
shuffled recording.
Strict A B A took three draws in both builds. The private producer reached
two on unordered A B A. All unmodified compiler counters checked here agreed.

| Build | Legal streams | Optimized above minimum | Reference above minimum | Expected rejections | Correctness faults detected | Count faults detected |
|---|---:|---:|---:|---:|---:|---:|
| Production | 312 | 9 unordered A B A | 72 | 88 | 216 | 99 |
| Private grouping | 402 | 0 | 72 | 88 | 252 | 99 |

Both builds accepted [alternate orders and cuts](../vendor/vrx/tests/equivalence/faults.c),
including 2+1 and 1+2 for the first three inputs. In each build, nine extra draw
splits, 36 duplicate material binds and 18 split uploads preserved legal
observations and matched the adjusted counters. Only their command bounds
failed. Another 36 changes to the material counter alone failed accounting.
Merging three instances exceeded capacity in 18 cases. Removing a moving
cut failed correctness even with matching exit values.

Two headless runs produced byte-identical output with GCC 15.3 and SDL
3.5 on x86-64 Linux. Both builds matched under address, undefined behavior
and leak sanitizers. Leak inspection required running the instrumented
binaries outside the sandbox. These tests stop at T2. They establish no
native call counts, GPU results or timing claims.

## Work on typed packets

**Verified 2027-01-01** on `work-model` starting at `deb05ef`. The
[fixed-order rule](../vendor/vrx/src/work/scheduling/prefix.h) transfers directly.
The original decision kept production scheduling in VRX. Neither
tested mapping saved a traversal or allocation, and both increased
compiled code size. [Milestone 22](benchmarks/work-batches.md)
supersedes that decision and retires the patch.

The runner at that revision linked the same renderer, fixtures and
independent reference with three different
batch objects, the original and two private builds from
`1b19876:vendor/vrx/tests/prefix/batch.patch`.
The patch substitutes the Work prefix rule for the native walk and
includes the actual Work header. No Work operations, instance expansion
or new order are needed to plan the batches.

| Work decision | Rendering constraint and result |
|---|---|
| [Exchange adjacent operations](benchmarks/work-scheduling.md#scheduling-comparison) | Leave [phase ordering](#draw-order-and-boundaries) intact. Only unordered intervals generally permit an exchange. Strict and unordered A B A distinguish an illegal move from a missed opportunity. No new ordering policy tested. |
| [Compare bindings](benchmarks/work-scheduling.md#storage-comparison) | Keep the actual storage, generation and [proof of reuse direction](#storage-and-rejected-inputs). The ambiguous writers have two safe general orders. VRX rejected both the fresh graph and plan setup. An old read still precedes an equal-valued overwrite. |
| Class and breaks | Start a new run at each ordered interval boundary, including the edges of an effect. Within a proven single-instance interval the high key word suffices. Otherwise the renderer compares pipeline, material, payload binding, flags and full geometry with the first packet of the open draw. Supply incompatibility as a required break. Copy adjacency is directional and stays separate. |
| Units and capacity | The caller supplies the device limit and N width-one units per divisible packet. Reference mode requires a break before every packet. An isolated draw can use one width-N unit with breaks on both sides (`widths`) or stay entirely in VRX (`divisible`). Width alone would let two fixed one-instance draws join at capacity two. |

**Three checks.** For each build, [decode the actual commands and tables](#observation-boundary)
and test membership in the exhaustive answers. Then apply the independent
[command bounds and accounting](#compiler-command-counts). Finally compare
the complete reports, including order and cut mask for every successful
invocation. The first two checks allow equivalent cuts. Only the last
requires the same policy choice as production. The native span checks
below also specify exact first packet, local offset, length and exclusive end.

Each build passed **312 streams** (276 with draws, 24 copy-only, 12
empty), **88 expected rejections**, 216 correctness faults and 99 count
or accounting faults across explicit frames, fresh graphs and reused
plans. All orders and cuts matched in both modes and all three worker
layouts. Reference mode exceeded the global minimum in 72 cases.

| Capacity two | Optimized result in all three builds |
|---|---|
| Strict / unordered meshes A B A, equal pipeline and material | Both kept A B A with cuts `0x3`. Strict needs three calls. A A then B needs two when unordered. Those nine unordered cases account for all optimized excess. |
| Three compatible instances | `2 + 1`. The [recut control](../vendor/vrx/tests/equivalence/faults.c) accepts `1 + 2` at equal cost. Only one gap exists for two instances, so three is the first tie. |
| One instance then three from a different frame owner | `2 + 2` (mask `0x2`) versus reference `1 + 2 + 1` (`0x5`). The second packet retains local IDs 0, 1, 2 and its own selected byte offsets. Resetting the ID fails. An indivisible three is rejected before grouping. |
| [Moving boundary](#moving-interval-boundaries) | Both examples order the draws 1, 3, 2. Different bindings require three calls. Equal bindings allow 3 and 2 to join after the cut following 1. |

[Vulkan recording](#vulkan-command-recording) also matched. Per build,
12 generated runs passed and 12 unsupported requests failed before
replay. The observer detected 661 argument or binding faults, 456 missing
dependencies and 18 redundant binds that failed only the efficiency check.
It accepted 18 equivalent orders and 18 alternate cuts.

**Traversal and storage.** The [phase fixture](../vendor/vrx/tests/prefix/packets.c)
uses the [earlier class lengths](benchmarks/specialization.md#grouping-a-fixed-order)
of 128 packets and a large single packet. Both mappings use one prefix
call per packet slice here. Wrapped `realloc` counts growth of the native
batch array from empty. All three builds gave these results.

| Packets × instances | Limit | Draws | Packet slices | Allocations | Retained output |
|---|---:|---:|---:|---:|---:|
| 4,096 × 1 | 127 | 64 | 4,096 | 4 | 1,280 B |
| 4,096 × 17 | 127 | 576 | 4,608 | 8 | 20,480 B |
| 1 × 134,217,728 | 67,108,863 | 3 | 3 | 1 | 160 B |

One byte short of the table budget failed in each case. Restoring it
allowed a retry with zero further allocations. The mixed fixture also
checks ID mode, resident identity, fixed draws, arrays and generated
table ownership. These are batch plans only. Actual T2 still needs the
renderer’s frozen selections and 16-byte records for CPU indexed draws.

One forward scan uses the existing entry and scratch spans. Each variant
keeps a 24 B prefix and 32 B run on x86-64, a packet index and local
offset, and one pending native batch. The phase header is still copied
in and published once. Each output gets one 20 B batch as before. There
are no additional packet, order or payload copies.

Only Work chooses a fitting count. The general path checks the packet
tag and divisibility before calling the unchanged compatibility predicate,
which can repeat both checks. It can also compare bindings after a full batch.
For example, after packet 127 of each 128-packet class of 17, the
preceding draw is full. This adds 32 compatibility calls in that case.
Avoiding them by testing remaining capacity would duplicate a cut test.

**Code size.** Linux x86-64, GNU C11 `-O2`, no LTO. Bytes below are
the batch object's `.text` and the compiler's static stack estimate for
`vrx_batch_phase`. GCC also reports a separate 48 B `append` frame in
both variants. Stack estimates include compiler decisions about spills
and inlining. They are separate from retained output.

| Batch object | GCC 15.3 text (change) | Clang 19.1 text (change) | GCC / Clang stack | x86 div sites, GCC / Clang |
|---|---:|---:|---:|---:|
| Production | 1,332 | 1,199 | 208 / 184 | 0 / 0 |
| `widths` | 2,172 (+840) | 2,823 (+1,624) | 288 / 280 | 1 / 4 |
| `divisible` | 2,017 (+685) | 3,445 (+2,246) | 240 / 248 | 0 / 0 |

Keeping indivisible draws local removed division but grew Clang text
relative to `widths`. Instruction sites give no execution frequency.
This comparison initially retained native loops. The later
[production comparison](benchmarks/work-batches.md#batch-cpu-time)
measures the cost of sharing the implementation.

**Reproduce** from the repository root at `1b19876` with GNU binutils
and the [compiler test prerequisites](../vendor/vrx/README.md#headless-command-checks). These runs used SDL 3.5
and, for the last command, Vulkan 1.4.357 headers. The first two
commands also print object, stack and disassembly observations.

```sh
CC=gcc bash vendor/vrx/tests/run.sh --prefix
CC=clang-19 bash vendor/vrx/tests/run.sh --prefix
bash vendor/vrx/tests/run.sh --equivalence
bash vendor/vrx/tests/run.sh --vulkan-commands
```

Compiler reports matched between compilers, both headless targets and
a GCC address and undefined behavior sanitizer build of `--prefix`
(leak detection disabled). The [direct and isolated Work checks](../vendor/vrx/WORK.md#build-and-test)
also agreed with both compilers. No device execution, frame timings or
claims about other grouping predicates.

## Work scheduling on unordered draws

**Decision (18), verified 2027-01-01 on `work-model` starting at `2ffa115`.**
Share the [single adjacent exchange search](../vendor/vrx/src/work/scheduling/exchange.h).
Keep the renderer specialization private. It removed the extra draw in
all nine optimized unordered cases without a draw or bind regression
elsewhere in the matrix. Its repeated scans make a general production
change premature. Further study is justified if it can bound the cost
of scoring the same moves on realistic intervals.

**What transfers.** In 18 each caller supplied mutable entry access and
a scorer. The search swapped and restored each pair and committed the
first lowest-cost exchange. An equal cost kept the original order.
[Milestone 22](benchmarks/scheduling-state.md) keeps enumeration and
ties in the search. Each caller scores a position mapping and applies
only the winner. The swap counts and stack sizes below describe 18.

| Caller | Entry and permission | Score |
|---|---|---|
| [Work](../vendor/vrx/src/work/compiler/batch.c) | Node rank in the first safe order. Reject a reversed semantic edge or a new storage conflict. | Count batches with the [fixed-order prefix](../vendor/vrx/WORK.md#fixed-order-grouping). Restore inclusive lifetimes before emission. |
| [Private VRX build](../vendor/vrx/tests/exchange/trials.c) | Packet pointer and key after [production sorting](../vendor/vrx/src/rendering/compiler/sort.c). Supply each nontrivial optimized unordered interval separately. | Read trial positions with the [packet reader](../vendor/vrx/src/rendering/compiler/batch.h) and count [Work batches](../vendor/vrx/src/work/scheduling/prefix.h) locally. [Emit](../vendor/vrx/src/rendering/compiler/batch.c) once on the chosen phase. |

VRX stores interval ends and the proof for state-only batching in
separate scratch. Those stay in place when an entry moves. Cuts at both
ends make draw counts additive across intervals. Effects are isolated.
No trial crosses a phase, group or copy, changes a binding or reopens a
reuse decision. The same compatibility tests, split permissions, device
limits and table budget apply during scoring and emission. Binding
changes are measured separately and never break a scheduling tie.

**Portable controls.** Three [events](../vendor/vrx/tests/work/compiler.c)
read separate cells with classes A B A. At capacity two the
[independent reference](../vendor/vrx/WORK.md#independent-reference)
admits six orders and ten partitions without precedence. Order 123 needs
three batches. Both `2 | 1 3` (mask `0x1`) and `1 3 | 2` (`0x2`) reach
two. The leftmost exchange selects 213. At capacity one every order
costs three. With explicit 1 → 2 → 3 only 123 with both cuts survives.
Both controls retain 123. Including declaration permutations, the 21
inputs gave seven gains and fourteen ties, 63 stable batches and 56
after exchange, matching the exhaustive minimum.

The [phase controls](../vendor/vrx/tests/exchange/packets.c)
start from reverse recording and run the real sequence and interval sort.

| Input | Production → private result |
|---|---|
| Strict A B A, capacity two | 123 → 123, three draws, mask `0x3` |
| Unordered A B A, capacity two | 123 → 213, three draws → two |
| Unordered A B A, capacity one | 123 → 123, three draws despite the potential bind saving |
| A then a boundary before B A, capacity two | 123 → 123, three draws |
| Two unordered A B A intervals, capacity two | 123456 → 213546, six draws → four |
| One unordered A B A A B A interval, capacity four | 123456 → 213456, five draws → four. A second exchange could produce 213465 in three draws. |

**Emitted commands at capacity two.** For each backend test the
[runner](../vendor/vrx/tests/run.sh) changes only the batch object between
the two links. First check [decoded selections, shader IDs, tagged reads,
effects, exports and cuts](#observation-boundary) against feasible traces.
Then check the [command bounds and counters](#compiler-command-counts)
and [Vulkan calls](#vulkan-command-recording). Finally [compare the two reports](../vendor/vrx/tests/exchange/compare.awk)
including the exact chosen orders and cuts. All nine gains used 213 across
contiguous, interleaved and shuffled workers on explicit frames, fresh
graphs and reused plans. Each changed stream had these costs.

| Observation | Production | Private |
|---|---:|---:|
| Draws and base pushes, each | 3 | 2 |
| T2 pipeline / material / buffer binds | 1 / 1 / 6 | 1 / 1 / 5 |
| T2 bytes, explicit / graph or plan | 280 / 284 | 236 / 240 |
| Entry + table bytes, one upload | 512 + 48 | 512 + 48 |
| Vulkan pipeline / vertex / index / descriptor bind calls | 1 / 3 / 1 / 4 | 1 / 2 / 1 / 3 |

Both builds passed 312 streams, 88 expected rejections, 216 correctness
faults and 99 count or accounting faults. The other 303 reports matched,
including reference mode with 72 results above the global minimum.
All optimized candidate streams reached their minima. [Lifetime checks](../vendor/vrx/tests/equivalence/compiler.c)
verified that geometry and selected payload bytes stayed live through the
one render group, unused bytes had no lifetime and color stayed live
through exit. Rebuilding the public graph from the joined recording
exposes physical reservation offsets. The retained plan schedule uses
separate symbolic slots.
The [copy tests](../vendor/vrx/tests/equivalence/graph.c) retain the
independent replacement, lifetime and rejection checks.

The Vulkan doubles also passed 12 generated runs and rejected 12
unsupported requests per build. They detected 661 argument or binding
faults, 456 missing dependencies and 18 redundant binds each. Changing
the first vertex offset in 213 exposed a diagnostic ambiguity. The
corrupted geometry matched A while the selected record still named B.
The [observer](../vendor/vrx/tests/vulkan_commands/observe.c) now breaks
ties at the same failing command by the number of matching records.
Every accepted order still needs correct bindings, records and barriers.

**Search costs.** In an eligible interval of `n ≥ 2` packets, scoring
visits the original and `n − 1` independent exchanges. Each of these
`n` scans costs O(n + d) for at most `d` draws including capacity splits.
The search costs O(n(n + d)) before one final scan for emission.
Single-instance packets therefore
take quadratic work. A B A at capacity two visits 12 packet slices over
four scans versus three in production. It counts 3, 2 and 2 draws before
emitting two. A 4,096-packet single-instance interval would require
16,781,312 slice visits including emission, by calculation.

Scratch is constant. On x86-64 the input view is 24 B in VRX and 16 B
in Work. Each swap takes one temporary entry, 16 B or one 8 B rank.
Two swaps per trial restore the original, plus one swap for a winner.
For 213 this gives ten 16 B entry stores, excluding temporaries. No
packet or payload copies, expanded instances, new order array or trial
allocations are required for scheduling. Actual emission still builds
the normal tables and frozen selections. Each small phase control used
one output allocation retaining 160 B in both builds. A one-byte-short
budget failed and retry required no further growth. GCC's static stack
estimates were 208 B for production `vrx_batch_phase` and 224 B plus a
separate 112 B `build` frame in the private object.

**Reproduce** at `d0a57db` with its `vendor/vrx/tests/exchange/batch.patch`,
the [direct and isolated Work commands](../vendor/vrx/WORK.md#build-and-test)
and the two commands below. GCC 15.3 and Clang 19.1 gave identical
C11 reports. Headless checks used GCC 15.3, GNU C11 `-O2`, SDL 3.5
and Vulkan 1.4.357 headers on Linux x86-64. The nine cases exercise the
same geometry pattern. Other workloads, GPU results and frame costs
remain untested.

```sh
bash vendor/vrx/tests/run.sh --equivalence
bash vendor/vrx/tests/run.sh --vulkan-commands
```

## Selection on native packets

**Decision (21), verified 2027-01-01 on `work-model` starting at `85b9b43`.**
Share the [closed-interval decision and stable merge](../vendor/vrx/tests/work/classes.h)
and [one exchange](#work-scheduling-on-unordered-draws) in tests. VRX
can prove the preconditions on its own packets. No caller estimate is
needed for draw count. Keep both production policies unchanged.
The [22 comparison](benchmarks/scheduling-state.md) preserves these
orders and commands with read-only trial views and separate phase accounting.

The [runner](../vendor/vrx/tests/run.sh) links each of three batch objects
with the same fixtures, independent C11 reference and renderer. Each starts
from production order. The [private selector](../vendor/vrx/tests/exchange/select.h)
compares native 16-byte entries directly. Work
compares ranks through its class table. Neither builds another program,
expands instances for search or allocates a class index.

| Decision | Proof and scope |
|---|---|
| Permit movement | [VRX ordering](../vendor/vrx/src/rendering/compiler/sort.c) first establishes unique sequence, interval membership and phase order. Visit only optimized unordered intervals. Effects occupy singletons. The exclusive end stays in scratch when the marked packet moves. No move crosses a group, copy or dependency. Storage, reads and reuse directions stay fixed. |
| Certify a class | After [validation](../vendor/vrx/src/rendering/compiler/validate.c), require direct indexed packets, one instance each and individual batching permission. Read pipeline and material from the packet. Compare flags including ID mode, [payload binding](../vendor/vrx/src/rendering/resources/upload.h) and all [geometry fields](../vendor/vrx/src/rendering/resources/geometry.h). Different frame owners bind one buffer. Resident owners must match exactly. The [native comparison](../vendor/vrx/src/rendering/compiler/class.h) defines both equality and order on these units. The proof expires with the ordered interval and snapshot. |
| Choose a search | Keep capacity one and already state-grouped intervals with a state-only proof. On certified units, two entries or nondecreasing classes already attain the [class bound](benchmarks/work-selection.md#scalable-work-scheduling). For an inversion score the original with the production Work scan. Stop at the capacity bound or stably merge by class and score with the shared unit prefix. Commit only fewer draws. Without certification try one exchange on the original movable interval. |
| Emit and verify | Run the shared batch scan over the chosen phase with its actual table budget and device limit. Exhaustion aborts. Generate and freeze selections once. Check [decoded observations](#observation-boundary), cuts, effects, tagged reads, exports, lifetimes, bindings and shader IDs before [counts](#compiler-command-counts) and [paired reports](../vendor/vrx/tests/exchange/compare.awk). Binding changes never break a draw tie. |

### Orders and commands

At capacity two the repeated A in A B A and A B C A uses distinct input IDs and frame
reservations. A B C A shares a pipeline, material and index binding.
Three vertex slices distinguish the geometries. Each packet contributes
one batchable instance. The [oracle](../vendor/vrx/tests/equivalence/compiler.c)
found 24 safe orders and 36 feasible partitions including their orders.
It checked the original and each of the three adjacent swaps separately.
All four need four calls. This is the smallest free unit distinction.
With at most three units a separated pair can meet in one swap.

Each cell gives the input order and **draws / T2 buffer binds**. The
same results held for contiguous, interleaved and shuffled recording on
explicit frames, fresh graphs and reused plans. A vertical bar is a
required cut.

| Optimized input | Production | One exchange | Selection |
|---|---|---|---|
| Strict A B A | 123 · 3 / 6 | 123 · 3 / 6 | 123 · 3 / 6 |
| Free A B A | 123 · 3 / 6 | 213 · 2 / 5 | 132 · 2 / 5 |
| Strict A B C A | 1234 · 4 / 7 | 1234 · 4 / 7 | 1234 · 4 / 7 |
| Free A B C A | 1234 · 4 / 7 | 1234 · 4 / 7 | 1423 · 3 / 6 |
| A \| B A B | 1\|234 · 4 / 7 | 1\|324 · 3 / 5 | 1\|324 · 3 / 5 |
| Free A B(3 instances) A | 123 · 4 / 6 | 213 · 3 / 5 | 213 · 3 / 5 |

In A | B A B the moving B leaves two adjacent As on opposite sides of the cut.
They share a vertex bind and require two draws. The split B rules out
unit grouping. Both searches then use exchange and emit B in pieces of
two and one, preserving local IDs 0, 1, 2. For A B C A, selection
changes the cut mask from `0x7` to `0x6`. Explicit T2 shrinks from
324 to 280 B and graph or plan T2 from 328 to 284 B. One upload still
contains 512 B of entry data and 64 B of records. Pipeline and material
remain at one bind each. Vulkan vertex / index / descriptor binds go
from 4 / 1 / 5 to 3 / 1 / 4.

Across **384 streams per build per target**, exchange saved 27 draws
and 36 T2 buffer binds. Selection saved 36 and 45, reaching every
optimized minimum in this matrix. Vulkan saved the corresponding 36
and 45 vertex binds, and 27 and 36 descriptor binds. All other reports
matched production, including 99 reference streams above minimum.
Each build checked 88 expected rejections, 234 correctness faults and
99 count faults. Vulkan also checked 12 generated runs, 12 unsupported
requests, 805 argument or binding faults, 528 dependency faults and
18 redundant binds.

### Native costs and limits

Count work **after production sorting through batch planning**. Reading
the phase permission and each saved interval end costs constant work.
For `n` unit packets, production visits `n` slices. Exchange visits
`n(n + 1)` including emission. Selection checks at most `n` packets and
`n − 1` adjacent pairs for inversion. A full merge path also scans the
original, scores the candidate and emits once, each linear. The merge
copies `n ceil(log2 n)` entries with at most that many class comparisons,
then commits `n` entries on a win. Each comparison inspects at most
the state word, flags, payload identity and nine geometry fields.

| Derived work for one free interval | A B A | A B C A |
|---|---:|---:|
| Production / exchange slice visits | 3 / 12 | 4 / 20 |
| Selection visits across four linear scans | 12 | 16 |
| Inversion / merge / prefix class comparisons at 21 | 2 / 3 / 2 | 3 / 5 / 3 |
| Same comparisons with [production Work scheduling](benchmarks/work-batches.md) | 2 / 3 / 1 | 3 / 5 / 2 |
| Merge copies / committed entries | 6 / 3 | 8 / 4 |
| Measured extra requests / peak requested heap B | 1 / 96 | 1 / 128 |

The current scan skips the class comparison immediately after the
two A units fill a batch. For A A B it compares only A with A.
For A A B C it also compares B with C.

The two existing entry spans cost 32 B per packet before scheduling.
Production and exchange need no extra heap. Each merge requests another
32 B per packet in two temporary runs, freed before emission. The sum
of each worker's largest request bounds concurrent extra heap.
The [22 phase controls](../vendor/vrx/tests/exchange/packets.c)
used one 160 B retained output allocation each. Two free triples required
two scratch requests peaking at 96 B. Even the tied B A C paid 96 B.
Allocation failure and a one-byte-short table budget failed cleanly
and retry reused the output. These isolated controls vary one field
at a time after the validation boundary, including every geometry field,
state, ID flags and resident identity. They exercise planning only.
A non-unit interval can still cost
O(n(n + d)) for up to `d` draws per trial, plus admission. No general
subquadratic bound follows.

| Matched GCC 15.3 links, GNU C11 `-O2` | Production | Exchange | Selection |
|---|---:|---:|---:|
| SDL test executable `.text` B | 193,582 | 194,126 | 195,902 |
| Vulkan test executable `.text` B | 219,118 | 219,662 | 221,438 |
| Static `vrx_batch_phase` frame B | 208 | 224 | 352 |

Both private links also have a 112 B batch builder frame. Selection
has separate 64 B scoring and 8 B comparison frames. These are compiler
estimates. Relative to `85b9b43`, all files under `vendor/vrx/src` stayed
at 13,382 lines / 511,329 B. Tests grew from 25,370 lines / 1,057,941 B
to 25,700 / 1,069,604 B including scripts and patches. Standalone C11
test text grew from 86,672 to 86,736 B. Consumer text matched byte
for byte at 14,032 B.

**Architectural limits.** Two identical units with batching disabled
still need two calls. Strict A B A permits batching but forbids movement.
In A X A an unbatchable X can move, letting the As join. A common
state key alone even merges two different meshes incorrectly. In 21
the comparator repeated the batcher's field list and read the sort key.
[Milestone 22](benchmarks/native-batches.md) removed this dependency
and the exchange patch while retaining the field controls.
Work's [mixed case](benchmarks/work-selection.md#selection-comparison) can move a break owner
and must compare candidates from the same safe order. VRX cuts separate
sets permanently. Sharing that boundary rule would give an illegal join
in A \| B A. Preserve native authority over these proofs, costs and
emission. A reduction in calls alone cannot justify production adoption.

**Reproduce** at `7f46578` with its exchange patch, the [Work checks](../vendor/vrx/WORK.md#build-and-test)
and both commands [above](#work-scheduling-on-unordered-draws).
[SDL report](data/vrx-21/native-equivalence.log.gz) ·
[Vulkan report](data/vrx-21/native-vulkan.log.gz) ·
[Build, sizes and sanitizer commands](data/vrx-21/native.txt).
Direct, isolated and archive results matched the [saved Work controls](data/vrx-21/work.log).
The compact fixture initially allocated two meshes against the new
three-mesh declaration. Both targets passed after correcting the allocation.
These are deterministic host checks without device execution or timings.

## Vulkan command recording

Use [`--vulkan-commands`](../vendor/vrx/README.md#headless-command-checks)
with Vulkan headers. The runner repeats the compiler fixtures for each
production and private build before comparing native calls.

For each successful [compiler fixture](#compiler-command-counts), the
[test device](../vendor/vrx/tests/vulkan_commands/device.c) provides
slot zero, mapped staging and uniform memory, and named buffers. The
[shared validator](../vendor/vrx/src/rendering/backend/validate.c) checks the
compiled list before descriptor preparation and [native replay](../vendor/vrx/src/rendering/backend/vulkan/replay.c).
[Vulkan doubles](../vendor/vrx/tests/vulkan_commands/calls.c) capture
the calls, including descriptor writes and dynamic offsets. Buffer names
and byte offsets identify operands independently of registry handles.

1. The [observer](../vendor/vrx/tests/vulkan_commands/observe.c) tries the
   feasible orders from the **original inputs**. It checks clear and store
   boundaries, offscreen transitions, viewport and scissor, effective
   pipeline, geometry and descriptors, indexed arguments and the uploaded
   IDs at the bound base. It checks both ends of each transfer, including
   equal-valued overwrites. Each physical draw must respect the matching
   order's legal cuts. Reference calls must stay within one input packet.
2. With the accesses fixed, check [overlapping ranges](../vendor/vrx/tests/vulkan_commands/dependencies.c).
   A covering barrier must occur between producer and consumer. A previous
   write requires the applicable stage and memory scopes for a read or
   replacement. An earlier reader needs an execution dependency before
   replacement. Check transfer, compute, indirect fetch and vertex shader
   accesses separately. Counting barriers cannot prove these dependencies.
3. Only a legal recording is eligible for the [command bounds](#compiler-command-counts).
   Two storage bindings use one graphics descriptor set. A dynamic uniform
   supplies the base. These sampler-free materials need no Vulkan bind.
   The observer accepts reordered independent binds, either order of the
   two independent owners and both 2+1 and 1+2 cuts of three matching draws.

The separate [prefix plan](../vendor/vrx/tests/vulkan_commands/fixtures.c)
has four candidates and three command slots. One dispatch writes the
argument buffer, overflow flags and guarded records. The test checks its
bound ranges and the dependencies for subsequent fetches. Every supported
case emits **one T2 run**, including on devices whose maximum exceeds three.
Offsets below are bytes relative to the argument buffer. The stride is 20 B.

| Requested mode | Vulkan calls | Argument offsets | Count address | Capacity per call |
|---|---|---|---|---|
| Individual | 3 × `vkCmdDrawIndexedIndirect` | 40, 60, 80 | — | 1 |
| Fixed | 1 × `vkCmdDrawIndexedIndirect` | 40 | — | 3 |
| Counted | 1 × `vkCmdDrawIndexedIndirectCount` | 40 | 32 in the same buffer | 3 |

Both compile modes use four profiles. One lacks first-instance support.
The others enable it with widths 1, 3 and 8, with device counts enabled
only at width 8. Per build, 12 supported runs passed and 12 unsupported
requests failed validation before replay.

**Verified 2026-12-31** on `work-model` starting at `4ed00d0`.
The [fault controls](../vendor/vrx/tests/vulkan_commands/checks.c) change
copies of the native recording. The last three columns count detected
faults across the compiler fixtures and the separate runs.

| Build | Compiler streams replayed | Wrong arguments or bindings | Missing dependencies | Redundant binds failing only efficiency |
|---|---:|---:|---:|---:|
| Production | 312 | 661 | 456 | 18 |
| Private grouping | 402 | 841 | 546 | 18 |

Each build accepted 18 swapped owner orders and 18 alternate cuts.
Nine changes crossing a reference packet boundary failed at the same
draw count. Removing dependencies after a patch or dispatch failed even
with all preceding barriers intact. Changing just the count address to
the adjacent record count failed with the correct argument address.

Two headless runs of each target matched byte for byte with GCC 15.3,
SDL 3.5 and Vulkan 1.4.357 headers on x86-64 Linux. The compiler output
also matched across devices. The portable and equivalence builds passed
with Vulkan headers blocked. The native recordings matched under address
and undefined behavior sanitizers with leak detection disabled.
Coverage is limited to these single-queue calls, global buffer
dependencies and one offscreen target. The doubles stop before submission.
Keep [device execution tests](../vendor/vrx/README.md#tests) for shader
outputs, generated counts, images, execution hazards and retirement.
No timings or renderer changes.

## Contiguity and view edits

These experiments end at plan inspection and ordered draw selections.
They make no change to the recording or scheduling contract.

- Use the live pairs with **all** reasons, including order through
  omitted work and overlapping storage hazards. Keep IDs fixed. Compare
  the lexicographically first legal order with the published schedule
  and check any proposed block order against the original pairs. Count
  legal pass continuations separately. Recompute use bounds for a changed
  order. Neither a block nor an order edge supplies synchronization.
- For a fixed view, take the visible occurrences of each live occupant
  within the declared groups and ordering intervals. Keep effects isolated.
  Within an unordered interval choose stable pipeline and material order
  for this comparison. All other intervals use their required phase order.
  Compare maximal consecutive runs of common state and typed array,
  including their ordered members, with a new derivation after **each**
  edit. A run is a candidate for sharing state, without a claim about
  physical calls or capacity.
- Retain the entity and slot generation separately from the draw's
  sequence, selected version, array owner, allocation generation, byte
  range and local instance numbering. An update to material preserves
  the occupant. Removing and reinserting at one destination creates a
  new source even if the description and all payload values match.
  A retained reader still observes the original source. Switching to
  another array with equal values must change the selected owner, version
  and addresses. A change to view visibility or depth alone can invalidate
  an ordered list even when the element table has no changes.

See the [three-way graph comparison](benchmarks/contraction.md#three-independent-checks),
[renderer cases](benchmarks/contraction.md#renderer-counterexamples) and
[edit results](benchmarks/contraction.md#ordered-views-after-edits).

## Isolated compact recording

Verified 2026-12-31 from `4a9059d`. At `cba5df1` both command targets linked the
[private run compiler](../vendor/vrx/tests/compact/) beside production.
The runner executes the extended fixtures twice in that binary. Only
optimized indexed inputs switch to runs. Both executions use the same
ordinary reference path. Each must pass the independent observation
checks, then command bounds and accounting, before the runner compares
the complete text reports for the same order, cuts, calls and bytes.

The [producer](../vendor/vrx/tests/compact/producer.h) shares only within
the same binding, slice, depth and interval after the [worker merge](../vendor/vrx/tests/grouping/merge.h).
At capacity two the extra cases exercise repeated reads, a split inside
a member, a split spanning two owners, nonadjacent selections, a boundary
immediately after a run, an eight-instance run and a stable distribution
of opaque materials. The gap case reads only cells 0 and 3. Fresh graph
expansion exposes exactly those two reads and the plan rejects a read
in the gap. Distribution changes the header rank and preserves the
original IDs. Mesh A B A keeps its original order, including the known
unordered excess.

The private checks exhaust the payload budget, corrupt the run length,
a hidden sequence or member range, introduce an effect, and break the
distribution proof with strict order, depth or a cut. Failed compilation
leaves no commands and corrected retries succeed. Changing any address,
sequence, local ID or reserved word in the generated table must fail
ordinary submission validation independently of T2 accounting.

| Extended fixture reports | Result per execution |
|---|---|
| [Compiler](data/vrx-compact/checks/final-equivalence.log.gz) | 456 legal streams including 210 optimized streams with draws, 88 expected rejections, 252 correctness faults and 99 efficiency or accounting faults detected. Nine optimized unordered cases and 126 reference cases exceeded the global minimum. |
| [Vulkan](data/vrx-compact/checks/final-vulkan-commands.log.gz) | 456 replays, 949 argument or binding faults and 600 dependency faults detected. Eighteen redundant binds failed only efficiency. The separate 12 indexed runs and 12 unsupported requests were unchanged. |

The [sanitized builds](data/vrx-compact/checks/sanitize.log.gz) matched
the extended reports with address and undefined behavior checks and leak
detection disabled. The additional private assertions above are outside
the shared fault totals. See the [separate device comparison](benchmarks/compact-recording.md#fixed-physical-work)
for image, storage, command digest and performance checks.

## Whole-frame recording choice

Verified 2026-12-31 from `cba5df1`. Use `9af4e82` for these counts.
The [private format](benchmarks/frame-recording.md#frame-contract) fixes
one API across all workers, including later arrivals. A failed begin
cannot replace it. Sealing and retries retain it. Reusable plans select
their implementation once per plan. Only adjacent compatible selections
can share state. Effects and indivisible draws keep separate headers.
Check sequence spans across workers, cuts and ordered groups. See the
[placement controls](benchmarks/frame-recording.md#isolate-code-placement)
for the unresolved ordinary-packet cost.

Run
`bash vendor/vrx/tests/run.sh --equivalence` and
`bash vendor/vrx/tests/run.sh --vulkan-commands`. Both targets repeat the
[extended fixtures](#isolated-compact-recording) in one private build
with the format fixed at begin. Reference compilation uses ordinary packets.
The [producer](../vendor/vrx/tests/compact/producer.h) attempts incompatible
writes on each worker. The [reuse checks](../vendor/vrx/tests/compact/choice.h)
alternate four generations on each explicit, fresh graph and plan path.
They reject invalid formats, forged run flags, changing the choice during
recording, stale encoders, writing after sealing and compiling after
cancellation. A run frame rejects reference and parallel compilation
before dispatch, including
a one-worker executor. A failed recompile clears a previously valid list
and revision. A serial retry and recompilation validate with increasing
revisions. A missing run marker also fails before decoding.

Six additional explicit recordings use three concurrent writers. Each
worker in turn tries the wrong representation in each direction. Only
that worker fails, consumes no bytes or packet slots and can retry after
the join. All three original IDs and addresses survive the split into
two draws. These assertions are separate from the fault counts below.

| Private result per execution | Legality | Optimization and accounting |
|---|---|---|
| [Compiler](data/vrx-14.2/checks/final-equivalence.log.gz) | 456 legal streams, 88 expected rejections and 252 detected correctness faults | 99 count faults detected. Nine known unordered and 126 reference cases above minimum remain allowed. |
| [Vulkan](data/vrx-14.2/checks/final-vulkan-commands.log.gz) | 456 fixture replays, 12 supported and 12 unsupported indexed cases, 949 argument or binding and 600 dependency faults detected | 18 redundant binds failed only efficiency. Eighteen alternate orders and 18 alternate cuts passed. |

Each execution checks observations before bounds. Only then does the
runner require the two reports to match. Both targets and both formats
also [matched under ASan and UBSan](data/vrx-14.2/checks/sanitize.log.gz)
with leak detection disabled. See the [device measurements](benchmarks/frame-recording.md)
for the separate fixed-work comparisons.
