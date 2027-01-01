# Work compiler

[vrx_work.h](include/vrx/vrx_work.h) compiles one finite [work program](../../docs/work-model.md#program)
in standard C11. Work is the portable component of VRX. It depends only
on the C standard library. It plans a deterministic execution for one fixed
binding. The caller supplies the domain, storage and executor. The compiler
never calls the operations, mutates entry values or emits events.

## Build and test

The [VRX project](project.json) builds one static library. Include
`<vrx/vrx_work.h>` and link `libvrx.a` directly, as in the
[standalone consumer](tests/work/consumer.c). A Work-only program needs
only the C runtime. The linker selects the compiler objects without
pulling in rendering. The umbrella header `<vrx.h>` also exposes Work.

From the repository root, run the [C11 tests](tests/work/run.sh) directly
or [export just the module](tests/work/isolate.sh) into a clean directory.
Neither command needs Bake, rendering sources, graphics SDKs or a GPU.

```sh
sh vendor/vrx/tests/work/run.sh
sh vendor/vrx/tests/work/isolate.sh
```

The [archive check](tests/archive.sh) builds VRX in a fresh Bake environment.
Building the complete library needs the rendering SDK headers. The check
then links the consumer with only the installed headers and `libvrx.a`,
checks the symbols and compares the same tests against the isolated build.
The reference and partition checks are test-only.

```sh
bake rebuild vendor/vrx
sh vendor/vrx/tests/archive.sh
```

## Input and ownership

Pass a program, binding and execution profile to `work_compile` and provide
fresh storage for the resulting `work_plan`. On success keep the program
and everything it references immutable until `work_free`. The plan owns
its arrays, borrows the actual declarations and retains no callback context.
Read the plan as immutable. Failure publishes an empty plan. Diagnostics
use static messages. Each invocation has private scratch.

- Use positive, unique names in each namespace. Zero means no parent,
  an entry writer or an unassigned allocation. Array counts are element
  counts. Supply readable arrays for positive counts. Extents and indices
  are in cells. A region lists distinct indices in increasing order.
  Empty sets are valid. Every produced version needs a write declaration.
- Each operation has a domain function descriptor, including parameters,
  at least one record with zero-based ordinals, simultaneous writes and
  an ordered event list. The record payload carries any labels, local
  indices and constants. `split_after` marks an internal gap only.
  `valid` checks domain function, argument, payload, event and result
  contracts, including for omitted operations. Imports supply their
  domain values through `entry`. The domain promises deterministic
  functions, valid opaque data and complete access declarations.
- `locate` maps each required defining cell to an allocation and offset.
  Bind all live possible writes and used imports. Inherited cells have
  no separate location. No copies, restores or placement changes are implied.
- `binding_supported` and `classify` describe executor support for the
  fixed binding and each live operation. A batch supports one equality
  class and up to `capacity` records. Only `carry_snapshot` permits
  use of a declared internal cut. Callbacks must be deterministic and
  free of side effects. Provide `valid` for operations, `locate` for
  required storage and `classify` for live work.

## Plan and rejection

Each step points to its original operation. Read its operands from
`sources` in record, slot and increasing cell order. Snapshot before
writing. Use one destination per possible cell in declaration order,
including unguaranteed clobbers. Only guaranteed results can be read.
Commit once and emit the listed events once, in order, at the end of
the step. Read the exit operands by output name after the last step.
Every source carries its actual defining version, writer, location and
[inclusive lifetime](../../docs/work-model.md#storage-and-lifetimes).

Batches are nonempty consecutive slices of the concatenated step records.
A cut can occur inside a step. Continue the same step, preserving ordinals,
payloads and the snapshot. Observe all step boundaries even inside a batch.
Dependencies report direct producer pairs and explicit pairs bridged across
omitted work, with combined reason bits. Their transitive consequences hold.
The concrete order also resolves storage choices. Reordering it requires
checking storage and rebuilding batches and lifetimes.

| Status | Meaning |
|---|---|
| `WORK_INVALID` | Invalid declaration, coverage, parent link, domain function or callback contract |
| `WORK_CYCLE` | Invalid data or explicit order cycle, even in omitted work. The diagnostic names an edge on the cycle and its reasons. |
| `WORK_UNSAFE` | Missing location, simultaneous collision or no safe order for this binding |
| `WORK_UNSUPPORTED` | Safe execution exists but binding, live operation or required record span exceeds executor support |
| `WORK_EXHAUSTED` | Array, count or allocation limit. Feasibility is undecided. |
| `WORK_OK` | One feasible plan, including the empty plan when appropriate |

## How a plan is chosen

1. [Resolve declarations](src/work/compile.c) by name and cell before culling.
   Index every possible write, even if it supplies no value. Follow parents
   only across untouched cells. A read may select multiple producers.
2. [Order the full graph](src/work/graph.c) with a ready heap keyed by operation
   name. On failure follow unresolved predecessors to a repeat to identify
   a cycle edge. Walk the full order backwards from outputs and events,
   following data reasons. For each survivor follow explicit predecessors
   through omitted nodes to the nearest survivors. Keep both reason bits
   when a pair serves both purposes.
3. [Check storage](src/work/storage.c) on a fresh live order. Compute first and
   last use of every defining cell. For the first inclusive overlap at a
   location, try ordering one installation and all its readers before the
   other installation. A reader in the replacing step already reads first.
   Entry must be first and exit claims must be last. Simultaneous claims
   cannot share. For two possible directions try the lower version and
   cell first, save the other direction and retry it if the constraints
   cycle. Recompute the order and lifetimes after every decision.
4. [Check executor support](src/work/batch.c) while scoring the first safe order.
   Classify each live operation once. Divide each step into indivisible
   spans at its permitted gaps if the executor can carry a snapshot.
   A span larger than capacity cannot fit in any order. Otherwise each
   span could run alone, so feasibility under this profile is independent
   of the chosen safe order.
5. Also score each [single adjacent exchange](#scheduling-comparison)
   that respects semantic dependencies and passes a fresh storage check.
   For each order join as many consecutive spans as fit in one class,
   stopping at required breaks. Choose the fewest batches, preferring
   the original order and then the leftmost exchange on ties. Restore
   lifetimes for the chosen order and emit its batches with the same rule.
   The binding and public dependencies stay fixed.

Each storage branch excludes its witnessed overlap for all descendants.
Every safe order belongs to one of the two branches. This makes the search
complete for one fixed binding, subject to available memory. It can take
exponential time in the number of conflicting pairs. Regions and lifetimes
use individual cells. Lookup scans definitions. The implementation is for
testing the algorithms independently of renderer size and timing.

For a **fixed order**, taking the longest executable prefix minimizes batch
count. It covers at least as many records as any first batch. Removing that
prefix from another partition leaves a feasible suffix with at least one
fewer batch. Repeat for the suffix. This proof assumes equality classes,
a count limit and allowed gaps. It gives no global ordering optimum.

### Choosing one exchange

The private [C11 search](src/work/exchange.h) operates on dense positions
in a caller-owned order. Supply the domain type, the native type of each
order entry, a typed accessor and a scorer. Position zero as a score
request denotes the original order, including empty work. A positive
position denotes the right member of an already exchanged pair. The
scorer can rule out a trial or report a failure. A failure aborts the
search. It cannot count as a rejected move.

The search restores each pair before considering the next. It keeps
only the first strict improvement at each new lowest count and applies
at most one exchange. Scoring must leave the order and its extent intact.
The caller rebuilds any derived state for the winner before publishing.
Work swaps node indices. The [private renderer test](README.md#tests)
swaps native entries within an interval. Neither domain lends permission
to reorder work in the other.

### Fixed-order grouping

The private [prefix rule](src/work/prefix.h) consumes one ordered run
at a time. Its caller supplies an equality class, required breaks at
the two ends and a positive number of equal-width indivisible units.
Widths are positive record counts. The total record count must fit
`size_t`. Every gap between units admits a cut. The caller has already
resolved snapshot support and supplies only legal gaps.

Start with zero state. Each call consumes the longest slice of the
current run that fits, opening a batch if needed. A zero return rejects
an oversized unit, including any work at zero capacity. Discard any
partial result on failure. Otherwise the updated batch number and
consumed length identify the slice. Continue until the run is exhausted.
A required break at either outer end never creates an empty batch.
The caller retains operation boundaries, payloads and offsets even
when a batch crosses runs. No step can move during this scan.

Work presents one unit per interval between usable gaps. It reuses
the scheduler's operation order and emits flat [batch slices](#plan-and-rejection).
The [compact test](#grouping-comparison) keeps runs and emits offsets.
Neither caller chooses a cut. With `r` slots left and unit width `w`,
the rule takes up to `r / w` units together. Their intermediate gaps
have the same class and no required break. Taking them one at a time
would therefore stop at the same gap. This reduces both layouts to
the [fixed-order proof](#how-a-plan-is-chosen).

## Compiler verification

**Stable-order baseline.** Verified 2026-12-30 on `work-model` following
`a3e5500`. See the [scheduling comparison](#scheduling-comparison) for
the current policy. The [comparison](tests/work/compiler.c)
translates declarations into the public types and matches each verdict
at the same binding, class assignments, support, capacity and carry setting.
The [executor](tests/work/replay.c) takes only the returned plan. It walks actual
batch slices, reads tagged locations, computes results, invalidates possible
clobbers and recovers the ordered events and exit observations. It submits
the trace and actual cut mask to `ref_check`. For every accepted plan the
tests also check class labels, every location and lifetime against the
matching order, and graph ancestry against pairs common to **all logical**
orders, including unsafe ones.

| Compiler comparisons | Count |
|---|---:|
| Feasible plans, including 341 operation declaration permutations | 2,145 |
| Invalid declarations or cycles | 2,792 |
| Valid programs without a safe order | 1,662 |
| Safe programs without executor support | 412 |
| Total | 7,011 |

These are deterministic test runs, including repeated inputs. They cover
the [eleven hand counts](../../docs/work-model.md#checks-for-an-independent-reference)
and `regions`, all 1,728 combinations of three-cell coverage, selection,
offset sharing and roots in `coverage`, 768 two-step batch profiles and
4,096 three-writer variants. The largest reference case has 120 orders
with 128 feasible masks each. The [separate large case](tests/work/large.c)
checks 257 steps, a 73-record input, a sparse extent of `SIZE_MAX` cells
and a long explicit path with just two surviving ends. It has no oracle
comparison.

**Storage choices.** On shared storage both P A Q B and Q B P A pass.
Forcing either direction leaves one answer. Adding a reader D of P with
explicit P → D → Q leaves only P first. Removing just P → D restores both
choices. The tests force each by ordering one writer before the other's
live reader. Adding Q → P directly in this last case instead creates a
[cycle before culling](../../docs/work-model.md#two-writers-sharing-one-location).
The test rejects it. A separate case requires backing out of the first
direction, and another makes both directions cyclic.

**Missed batching.** All 154 plans above the global minimum used one extra
batch. Each was minimal for the order chosen. Counts include permutations.

| Inputs | Plans above minimum | Chosen / global minimum |
|---|---:|---:|
| Separate replacement, old reader first | 7 | 3 / 2 |
| Shared partial replacement, update between readers | 122 | 4 / 3 |
| Unordered A B A | 1 | 3 / 2 |
| Two-step profiles where reversing the steps helps | 24 | 2 / 1 in 16, 3 / 2 in 7, 4 / 3 in 1 |

**Fault controls.** All 16 faults were detected. They cover a missing
bridged pair, reversed effects, an early equal-valued overwrite, a wrong
inherited request or equal-valued exit source, changed lifetime or offset,
lost or mislabelled records, a repeated event, a wrong batch class,
mixed classes, excess capacity, a forbidden split and a missing break.
A different legal effect order with adjusted lifetimes passed.

Before integration, GCC 15.3, Clang 19.1 and the standalone Bake archive gave identical results
on x86-64 Linux. The archive contained only the four compiler objects.
The comparison linked only the C runtime. The export ran with a fresh
home, no display variables or GPU device, and no renderer, Flecs, SDL,
Vulkan or shader inputs. Address, undefined behavior and leak sanitizers
passed the compiler comparison. Leak inspection required running the same
instrumented binary outside the sandbox.

### Scheduling comparison

**Retain one adjacent exchange (16.1).** The control stops at the first
safe order. Each trial starts there, so exchanges never accumulate.
Swapping adjacent steps reverses only their mutual order. A longer
dependency path would need an intervening step. Check the direct semantic
edge, including bridged order, then recompute inclusive lifetimes and
reject any overlap. The temporary arcs from storage search describe one
way to obtain a safe order. They do not determine the legality of a swap.
Scoring the control as well guarantees that a feasible result cannot cost
more batches. This says nothing about compilation time.

**Matched replay.** Verified 2027-01-01 on `work-model` after `dc12914`.
The private stable control reproduced that revision's status, operation
IDs, batch slices and classes on all 7,011 original inputs. The
[comparison](tests/work/compiler.c) runs the control and public
`work_compile` on identical declarations, entry values, bindings and
executor profiles. Both use the same partition rule. The [independent
reference](#independent-reference) still enumerates every logical order
and cut mask within its bounds. The test checks the winning order and
tie break against those answers, then compares costs across orders.
Each [replay](tests/work/replay.c) must match an allowed trace, actual
cuts, source lifetimes, locations, classes and semantic dependencies.

Each batch column sums **per-input minima**. Both policies attained the
minimum for their own order on every feasible input. The last column
allows every safe, supported order at the same binding. Gains, ties and
losses count feasible inputs, including repeated declarations.

| Original family | Gains | Ties | Losses | Stable | Exchange | Global |
|---|---:|---:|---:|---:|---:|---:|
| Replacement | 7 | 9 | 0 | 45 | 38 | 38 |
| Ordered effects | 0 | 17 | 0 | 33 | 33 | 33 |
| Partial replacement | 122 | 121 | 0 | 730 | 608 | 608 |
| Possible write | 0 | 6 | 0 | 12 | 12 | 12 |
| Two writers | 0 | 58 | 0 | 182 | 182 | 182 |
| Repeated input | 0 | 6 | 0 | 11 | 11 | 11 |
| Regions | 0 | 25 | 0 | 50 | 50 | 50 |
| Coverage | 0 | 542 | 0 | 947 | 947 | 947 |
| A B A and required gap | 1 | 2 | 0 | 8 | 7 | 7 |
| Two-step profiles and bounds | 24 | 338 | 0 | 807 | 783 | 783 |
| Storage controls | 0 | 3 | 0 | 1 | 1 | 1 |
| Three writers | 0 | 864 | 0 | 3,187 | 3,187 | 3,187 |
| **Original total** | **154** | **1,991** | **0** | **6,013** | **5,859** | **5,859** |

Both policies matched all 4,866 rejections above, including the invalid-only
family, and detected all 16 plan faults. The 341 original declaration
permutations preserved each policy's order and cuts. In [two reads across
a replacement](../../docs/work-model.md#two-reads-across-a-replacement),
separate storage admits `[B] [A1 A2]`. With sharing, B is ready but
would destroy A1's input. Both policies keep `[A1] [B] [A2]`, even
when the old and new values are equal. In shared partial replacement
the order changed from `1 4 3 5` to `1 4 5 3`, joining the two readers.

**New controls.** Counts of orders, partitions and batches below are for
one declaration order. The comparison also runs every permutation with
the same names, giving 85 inputs including 80 permutations. The five
rows gave 35 gains, 50 ties and no losses, totaling 227 / 192 / 185
batches respectively for stable, exchange and global.

| New input | Safe orders | Supported partitions | Stable | Exchange | Global |
|---|---:|---:|---:|---:|---:|
| Sizes 1, 1, 2, 2 in any order | 24 | 100 | 3 | 2 | 2 |
| Required order, indivisible | 1 | 3 | 3 | 3 | 3 |
| Required order, internal cuts and snapshot carry | 1 | 24 | 2 | 2 | 2 |
| Break before 2 | 2 | 3 | 2 | 1 | 1 |
| Break after 1 and before 3 | 6 | 13 | 3 | 2 | 1 |

In the [capacity example](../../docs/research.md#scheduling-with-batch-limits)
all four operations write distinct named outputs in one class. At capacity
three, each batch in `[1 2] [3] [4]` leaves a slot unused. Exchanging 2 and 3 gives
`[1 3] [2 4]`. A required chain forbids that swap. Allowing internal
cuts with snapshot carry gives `[1 2 3a] [3b 4]` in the same chain.

**Smallest gain and limit.** Give two independent one-record events
one class, capacity two and a break before 2. Changing `[1] [2]` to
`[2 1]` moves the break to the start. With fewer steps there is no
ordering choice. With three such events, capacity three, a break after
1 and another before 3, the control needs `[1] [2] [3]`. Both swaps
cost two. The leftmost wins with `[2 1] [3]`, while `[3 2 1]` costs
one. This is a smallest miss by step count because one exchange covers
both orders of two steps.

**Search and scratch.** After the existing storage search, at most
`n − 1` exchanges are tried for `n` live steps in nonempty work.
The [Work scorer](src/work/batch.c) scans each outgoing arc at most once
across the trials. Each trial visits at most all live records, operand
indices, exit requests and sources, plus all source pairs sharing a
location. That last count can be quadratic in sources. Trials reuse
the order and lifetime arrays and the ready heap's slots for class IDs.
Additional scratch is constant. Only the winning batch array is allocated.
The initial storage search can still take exponential time.

The [C11 commands](#build-and-test) and isolated builds with `CC=gcc`
and `CC=clang-19` gave identical output under GCC 15.3 and Clang 19.1.
Address and undefined behavior checks passed the paired compiler tests.
These are deterministic batch counts on bounded programs. No rendering
or timing measurements enter the decision.

### Storage comparison

**Storage decision (16.2).** Keep the binding caller-supplied. With
two writers, one additional location saves two batches. For partial
replacement it enables a saving of one batch, which the retained
policy can miss.

The [test comparison](tests/work/compiler.c) uses the [two writers](../../docs/work-model.md#two-writers-sharing-one-location)
and [partial replacement](../../docs/work-model.md#partial-replacement-and-disjoint-reads)
with one record per operation, one class per batch, capacity two,
snapshot carry and full executor support. Each invocation still takes
one fixed binding. First compare the replayed policy plan with the
independent minimum over all orders and cuts **at that binding**.
Only then compare feasible results across the supplied bindings for
the same input.

The [budget](../../docs/work-model.md#three-separate-decisions) counts
distinct `(allocation, offset)` pairs for live defining cells. Inherited
reads use the source's location. Dead writes cost nothing. This measures
cell locations, independent of allocation sizes, padding and timing.
An unsafe binding has no batch count and supplies no witness.

**Within each binding.** The letters give operation names in increasing
ID order. Each digit gives an offset in one allocation, in the order
`p, q` or `x[0], x[1], y[1], y[2]`. Number offsets by first occurrence.
This covers all ways of sharing these locations up to renaming.
`PQRLU` is a separate control with U named last. IDs stay fixed across
all bindings of each input.

| Input | Offsets | Locations | Retained batches | Reference minimum | Witness for the minimum |
|---|---|---:|---:|---:|---|
| Two writers PQAB | `00` | 1 | 4 | 4 | `[P] [A] [Q] [B]` |
| Two writers PQAB | `01` | 2 | 2 | 2 | `[P Q] [A B]` |
| Partial PQURL | `0112` | 3 | 3 | 3 | `[P] [R L] [U]` |
| Partial PQURL | `0121` | 3 | 3 | 3 | `[P] [R L] [U]` |
| Partial PQURL | `0123` | 4 | 2 | 2 | `[P U] [R L]` |
| Partial PQRLU | `0112` | 3 | 3 | 3 | `[P] [R L] [U]` |
| Partial PQRLU | `0121` | 3 | 3 | 3 | `[P] [R L] [U]` |
| Partial PQRLU | `0123` | 4 | 3 | 2 | `[P U] [R L]` |

For each partial input, 12 of 15 bindings were unsafe. Exit needs
`x[0], y[1], y[2]` simultaneously for `(4,8,9)`. P also writes
`x[0]` and `x[1]` simultaneously. This rules out the one assignment
using one location, all seven using two and four of six using three.
Q's write to `x[2]` is dead and L reads `y[0]` from `x[0]`.

**Minimum at each budget.** Take the lowest reference count among
bindings using at most the budget, separately for each input.

- **Two writers.** One location forces four batches. The first writer's
  reader must finish before the next write. Otherwise in `P Q A B`,
  A would read 2 instead of 1. Two locations let one batch contain
  both writes and the next contain both reads. Both witnesses emit
  1 then 2.
- **Partial replacement.** One or two locations admit no plan. At
  three, sharing `x[1]` with either U destination forces P → R → U.
  The class sequence W, A, W requires at least three batches. In the
  original shared case the retained exchange moves L before U, reducing
  `[P] [R] [U] [L]` from four batches to three without changing storage.
  At four locations, separating `x[1]` allows U before R and attains
  the two-class lower bound. Both witnesses emit `old(5)` then `left(4)`.

**Why policy counts alone can mislead.** With U named last the policy
keeps `[P] [R L] [U]` even at four locations. Exchanging P and R
violates a read, exchanging R and L ties and exchanging L and U costs
four. Moving U ahead of both readers saves a batch at the same binding.
The [reference](#independent-reference) rejects that two-batch order
on both three-location bindings. R would read 8 on `0112` or 9 on
`0121` instead of 5, despite a correct exit. In both programs, the
shared witness remains legal but becomes nonminimal on separate storage.

Verified 2027-01-01 on `work-model` starting at `125b8c6`. The
[C11 checks](#build-and-test) and isolated runs with `CC=gcc` and
`CC=clang-19` agreed under GCC 15.3 and Clang 19.1. The compiler
comparison passed address and undefined behavior checks. These bounds
apply to the stated bindings and executor. They imply no general
scheduling optimum or speedup.

### Grouping comparison

Verified 2027-01-01 on `work-model` starting at `570700d`. Keep the
[count function](src/work/prefix.h) and traverse each native input
directly. The function owns every cut, including splits inside a run.
It needs no input pointers, accessor template, link or order array.
The [Work caller](src/work/batch.c) also scores the initial order during
classification, saving one scan of its permitted gaps. The exchange
policy, storage checks and classification order are unchanged.

**Matched inputs.** The [comparison](tests/work/grouping.c) fixes two
four-record maxima in order 2 → 1 with separate locations. Each reads
cells 0, 0, 1, 1 of the same import, writes a named result and emits
one event. Cross both sets of eight split masks, four combinations of
the two breaks at the join, equal or different classes, snapshot carry
on or off and capacities 0–8. Required breaks also bracket the sequence.

All four traversals below accepted **5,720** profiles and rejected
**3,496** with no fitting partition. The [independent reference](#independent-reference)
enumerated every mask. Among its minima, prefer no cut at the first
differing gap. This checks exact cuts without using the prefix rule to
derive expected positions. The [compiler comparison](tests/work/compiler.c)
also checks that tie rule on each previously tested order.

The [plan executor](tests/work/replay.c) reads the actual flat batches.
The compact decoder uses only emitted runs, offsets, counts and batch
numbers. It recovers the original ordinals, labels, constants, selections,
sources and values, commits each maximum once and checks ordered effects
and exits. Only the bounded comparison expands the observations. At
capacity one, restarting the second slice at ordinal zero kept the same
cell, maximum, effects and cuts. The reference rejected its trace.

**Small controls.** Three records are the smallest input with unequal
internal gap permissions. At capacity two with snapshot carry, allowing
only the first gap requires `1 + 2`. A single flag for all gaps would
choose `2 + 1` or reject the operation. Supply widths 1 then 2 instead.
In the required chain A → B → A the [block check](#contiguous-blocks-in-tests)
finds one order and no contiguous A block. All four scans keep three
batches at capacity three. Empty work costs zero at capacity zero.

**Traversal costs.** One successful partition pass on eight records
in one class, all gaps usable, no break between operations and capacity
three. All chose lengths `3 + 3 + 2` (mask 36). The equally cheap
`2 + 3 + 3` (mask 18) would fail the cut comparison. Bytes count
additional order metadata on x86-64 Linux. Allocations exclude input,
output and the scheduler's existing order and class storage.

| Traversal | Setup | Visits during grouping | Prefix calls | Bytes | Allocations |
|---|---|---|---:|---:|---:|
| Work records, direct | None | 2 operations, 6 internal gaps | 8 | 0 | 0 |
| Records, indexed | Sum lengths, inspect 6 gaps, write 8 ends | 2 operations, 8 end indices | 8 | 64 | 1 |
| Compact, direct | None | 2 runs | 4 | 0 | 0 |
| Compact, indexed | Write 2 indices | 2 indices and 2 runs | 4 | 16 | 1 |

The direct record counts follow from [the loop](src/work/batch.c).
With carry, it checks each internal gap once per pass. Without carry,
it visits one span per operation. The other rows use test counters.
The record index reserves one `size_t` per record and writes one
exclusive end per span. It could save gap checks over repeated scans
of the same order, but a change of order invalidates those flat ends.
The compact index selects runs stored in reverse physical order. The
test constructs both physical layouts before the comparison. Reuse an
existing order if one is needed to avoid moving inputs.

The prefix state is three `size_t` values (24 B). The current run
descriptor is 32 B. Local cursors use constant space. Work allocates
the winning batch array once. The compact test stores one slice per
run crossing a batch, with no array of instance records. Outside the
oracle, a single run of `SIZE_MAX / 2` width-two units at capacity
`SIZE_MAX / 2` took one visit and three slices in both traversals.
The last slice contains two records. No expansion or replay for this case.

No operation splices a span or rebuilds an order during grouping.
Embedded links in compiler-owned records would need initialization
without eliminating a copy. This ruled out a link prototype here.
Compare links with an external next-index array if an actual relinking
operation arises.

**Reproduction.** The [direct and isolated C11 checks](#build-and-test)
with `CC=gcc` and `CC=clang-19` agreed, including the original results.
The compiler comparison also passed address and undefined behavior
checks. Compiling `vendor/vrx/src/work/batch.c` with
`-std=c11 -O2 -Ivendor/vrx/include -c` and reading `.text` with
`size -A` gave 1,677 → 1,709 B under GCC 15.3 and 1,794 → 1,659 B
under Clang 19.1 from the starting revision. Neither object divides
for single units. These are object sizes and traversal counts. Timing,
arbitrary compatibility predicates and renderer applicability remain
outside this result.

### Rendering specialization

The [graph algorithms](src/work/graph.h) are a private C11 specialization
header. Include it once in the graph implementation after supplying the
graph, arc and index types and the ready key. The owner constructs one-based
adjacency and counts incoming constraints for the selected nodes. The
traversal consumes those counts and writes dense indices to caller scratch.
The first pass covers every declaration. Only after success may the caller
seed or use roots, close over data edges, bridge explicit paths and add
storage constraints. A bridge can grow the arc array. No pointer into that
array survives an insertion. Reuse the queue only between walks.

The [standalone compiler](src/work/graph.c) ranks by sorted name and combines
reasons before traversal. Its storage search rebuilds links from an active
prefix. [The renderer](src/graph/graph.c) ranks declaration indices by work ID,
keeps parallel edges and rolls back only the arcs specific to a root choice.
The same walk follows unresolved predecessors in each owner's adjacency order.
The two implementations assign different bit values to the same semantic reasons.

| Work model rule | What stays with the renderer |
|---|---|
| [Full graph validation, deterministic ready order, producer liveness and explicit bridges](src/graph/graph.c) | Pass and phase edges, group membership, diagnostics for renderer labels and decisions about copy boundaries |
| [Disjoint coverage and gap inheritance](src/graph/dependencies.c), [last use by source](src/graph/lifetimes.c) | Byte and image range representations, guarded prefixes, generation checks, rounding to steps and physical passes, fence ownership |
| Reader protection after a reuse direction is established | [The renderer requires prior proof](../../docs/work-equivalence.md#storage-and-rejected-inputs) for overlapping writers. Accepting a direction found by search would widen its contract. |
| [Single adjacent exchange](#choosing-one-exchange) in a private build | VRX supplies one optimized unordered interval after sorting and scores it with the original packet batching rules. Group membership, boundaries and reuse proofs stay fixed. |
| [Fixed-order grouping](#fixed-order-grouping) on [typed packets in tests](README.md#tests) | The renderer establishes order, interval boundaries, geometry, payload and shader compatibility, device limits and split permission. Directional copy adjacency needs a different compatibility test. |

For fixed-order grouping the renderer supplies the existing ordered entries.
One divisible indexed packet of N instances supplies N width-one units.
An indivisible draw requires isolation. The [packet comparison](../../docs/work-equivalence.md#work-on-typed-packets)
verified both passing one width-N unit with breaks at each end and
emitting that validated draw directly.
Reference mode also isolates each packet but retains permitted internal
splits. The returned lengths advance a packet-local offset. Only the
renderer encodes the resulting packet spans and instance tables. Both
test builds reproduced the exact cuts. Keep [production batching](src/compiler/batch.c)
local given the larger objects and unchanged allocation counts.

**Scheduling on unordered draws (18).** The [portable controls](tests/work/compiler.c)
use three events reading separate cells, with classes A B A. At capacity
two, the [independent reference](#independent-reference) admits six
orders and ten partitions without precedence. Order 123 needs three
batches. Both 213 with a cut after one and 132 with a cut after two
reach the minimum. The shared search picks 213. At capacity one all six
orders require three batches. With explicit 1 → 2 → 3 at capacity two,
only the original order and both cuts survive. Work retains 123 in both
controls. Including all declaration permutations, the stable and exchange
policies gave 63 and 56 batches for 21 inputs, with seven gains and
fourteen ties. The exhaustive minimum totaled 56.

Work scores each trial after swapping two ranks. Check the original
predecessor on the right, reject required edges before recomputing
lifetimes and check the fixed binding before counting. Even a forbidden
pair now incurs the temporary rank swap and restoration. Only the
[private renderer build](../../docs/work-equivalence.md#work-scheduling-on-unordered-draws)
treats every pair in its supplied range as movable. Equal state cannot
grant that permission or supply alternative [bindings](#storage-comparison).
Keep the reference independent of both specializations.

Two details matter when sharing these algorithms. Rendering keeps separate
arcs until publication. Combining reasons before culling requires testing
each bit independently. Also, [logical expansion](src/recording/logical.c)
requires complete writes on partial replacements. Its coverage walk can
skip possible writes when projecting gaps under that restriction. In the
general model an unguaranteed clobber on a child blocks inheritance there.

The [matched renderer comparison](../../docs/benchmarks/specialization.md#representation-costs)
measures the cost of this split separately from the standalone correctness
checks.

## Independent reference

The [work model](../../docs/work-model.md#observations-and-correctness) defines the
observations for one invocation. The test directory contains its independent
oracle. From the repository root, run

```sh
cc -std=c11 -pedantic-errors -Wall -Wextra -Werror vendor/vrx/tests/work/reference.c vendor/vrx/tests/work/cases.c -o /tmp/work-reference
/tmp/work-reference
```

The two C files and [reference.h](tests/work/reference.h) suffice in isolation.
There is no renderer, build system or platform dependency.

## Bounded inputs

Give `ref_enumerate` a program with entry values, one fixed binding and an
execution profile. Start structures at zero. Names are positive integers,
independent of declaration position. The following limits make it possible
to keep **every** answer, including ties, in ordinary arrays.

| Item | Limit |
|---|---|
| Operations | 5, names 1–5, at most 25 explicit pairs |
| Versions | 6, names 1–6, up to 4 cells each |
| Records | 1–4 per operation, 8 total including dead work, 3 read slots per record |
| Writes and events | 3 writes and 2 events per operation |
| Outputs | 4 distinct positive names |
| Search | At most 5! orders and 2⁷ cut masks per order |

Regions are bit sets. Bit `i` selects cell `i`. Zero denotes no parent, an
import as writer, or an unassigned allocation. Bind source cells by version
name and index to an allocation and offset. A missing required location
makes the binding unsafe. Inherited cells use the defining cell's location.
For cuts, bit `i` marks the gap **after** zero-based record `i`, locally
for split permissions and globally in the concatenated order for a plan.
There is no bit for either end.

The interpreter uses C `unsigned` values. A record carries a label, local
index and constant in addition to its ordinal and ordered reads. These
fields remain observable even when ignored by the function. The bounded
function vocabulary fixes result shapes by construction.

| Function | Inputs | Guaranteed writes | Event payload when requested |
|---|---|---|---|
| Literal | One empty record | Parameter at the destination cell index | Parameter 0 |
| Add | Exactly one selected cell | Read plus parameter 0, unsigned arithmetic | Same sum |
| Maximum | At least one selected cell | Maximum of all reads | Same maximum |

Every operation belongs to one class. The profile admits one class per
batch, limits the record count, and specifies whether the executor can
carry a snapshot across a split, realize this binding and execute each
operation. A split remains one step with one commit and one event list.

## Reading the answers

Use static storage for `RefAnswers`. [The interpreter](tests/work/reference.c)
records each logical order once. Each order includes its immutable trace,
inclusive cell lifetimes (entry 0, read `2i-1`, write `2i`, exit `2n+1`,
steps starting at 1), storage verdict and cut verdicts. An end of zero
means absent. The global minimum counts batches over all feasible orders
and partitions. Zero is the cost of the empty plan. A minimum of −1 means
there is no feasible plan.

For an unsupported partition, `blocked[mask]` identifies every failed
capability check for that order and mask. The flags cover binding,
operation, snapshot, batch class and capacity. These checks apply only
after a partition passes the boundary and storage checks.

`ref_check` takes a candidate's own decoded trace and actual cut mask.
Supply the recovered steps with their original records, read sources and
values, guaranteed results, ordered events and named exit observations.
Each write carries its own guaranteed results. Simultaneous writes can be
listed in any order, as can named outputs.
Do not fill gaps from the declarations. The reference checks an expansion,
so the caller must decode its representation and account for all actual
accesses. This test cannot detect behavior omitted by a decoder.

| Verdict | Meaning |
|---|---|
| `REF_LIMIT` | Input exceeds the reference bounds |
| `REF_INVALID` | A declaration fails, even in omitted work |
| `REF_WRONG_TRACE`, `REF_BAD_CUT` | No matching logical execution or the actual partition violates a boundary |
| `REF_UNSAFE` | No safe order for this binding, or the submitted order is unsafe |
| `REF_UNSUPPORTED` | No feasible partition, or the submitted legal partition exceeds the profile |
| `REF_OK`, `REF_NONMINIMAL` | Enumeration found a feasible plan. For a submission these distinguish a minimum from a feasible higher cost. |

## Verification

The [cases](tests/work/cases.c) encode the [eleven hand-derived answers](../../docs/work-model.md#checks-for-an-independent-reference)
independently of the search. Run one group by name to replay a failure,
for example `/tmp/work-reference partial`. The diagnostic identifies the
group, variant, failing check, operation names, permutation and worker layout.
There is no random seed.

| Groups | Check |
|---|---|
| `replacement`, `effects`, `partial`, `possible`, `writers`, `repeated` | All six worked examples, their variants, safe orders, cuts, minima, observations and lifetimes |
| `regions` | One read crossing two producers through two parent gaps, repeated slots, disjoint writes, two named outputs and ordered events |
| `invalid`, `storage` | Dead cycles, missing definitions, malformed declarations, entry and write collisions, unused locations and partial guarantees |
| `bounds` | Five independent event steps, one with four records. All 120 orders admit 128 masks at capacity eight. Capacity two allows 34 partitions per order by counting tilings with singles and pairs. |

The search tests permutations against data and explicit order separately.
It evaluates immutable cells, then replays each order with tags at physical
locations. The tests cross-check safety by comparing every pair of inclusive
lifetimes. Both reuse directions in [two writers](../../docs/work-model.md#two-writers-sharing-one-location)
survive. The order with both writes before either read fails on shared storage.

For each hand-count row and `regions`, test every operation declaration
permutation with four worker layouts (single, contiguous, interleaved and
shuffled). Workers only determine how declarations arrive. Rotate version
lists and reverse explicit pairs, simultaneous writes and output lists.
Compare the whole set of traces, lifetimes and cut verdicts across 1,364
runs, including repeated layouts on small inputs.

The suite rejects 25 trace mutations, including a wrong source with equal
values, a dropped copy of a repeated record and reversed effects with the
same exit. It also checks illegal cuts and unsupported partitions separately.
To test the failure report, remove the local-index comparison in
`same_execution` in a temporary copy. The `repeated` group must fail at mask
2 when the last record restarts its local index. The maximum remains 8.

## Contiguous blocks in tests

The [test problem](tests/work/blocks.h) takes a fixed live DAG and a partition
of its vertices. Keep every surviving operation, internal edge and effect.
Include explicit paths across omitted work and resolve storage directions
and reader protection **before** constructing this input. The public plan's
semantic pairs alone need not describe safe execution on a shared binding.

The question is whether some topological order visits each block once.
A witness must expand to a permutation respecting every original edge.
This imposes no batch cuts or executor capabilities and changes no compiler
policy. The [standalone test](tests/work/partitions.c) compares a permutation
search with sparse contraction and Boolean matrix multiplication.
See the [proof, bounds and results](../../docs/benchmarks/contraction.md#when-blocks-can-stay-together).
