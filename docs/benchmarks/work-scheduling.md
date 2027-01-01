# Work scheduling, storage and grouping

[Current compiler](../../vendor/vrx/WORK.md#how-a-plan-is-chosen) ·
[Retained comparisons](work-comparisons.md) ·
[Private class policies](work-selection.md) ·
[Rendering transfer](../work-equivalence.md#work-on-typed-packets)

These are deterministic C11 comparisons at fixed inputs, binding and
executor. Each cost counts batches. Compare bindings only after finding
the minimum at each binding. The [reference](../../vendor/vrx/WORK.md#independent-reference)
enumerates legal orders and cut masks independently of the compiler.

## Reproduction

Run the [current checks](../../vendor/vrx/WORK.md#build-and-test) from the repository root.
The [saved report](../data/vrx-22/batching/work.log) includes the original
families, storage budgets and all four layouts. To recover an earlier
implementation and its own fixtures, export the indicated revision.

| Comparison | Verified implementation | Control |
|---|---|---|
| [Stable order](#stable-order-baseline) (12.3) | `3584321` | [Hand counts](../work-model.md#checks-for-an-independent-reference) |
| [One exchange](#scheduling-comparison) (16.1) | `125b8c6` | `dc12914` |
| [Storage](#storage-comparison) (16.2) | `570700d` | `125b8c6` |
| [Four layouts](#grouping-comparison) (16.3) | `deb05ef` | `570700d` |

```bash
set -eo pipefail
out=$(mktemp -d)
git archive deb05ef vendor/vrx | tar -xf - -C "$out"
(cd "$out" && CC=gcc sh vendor/vrx/tests/work/run.sh)
(cd "$out" && CC=clang-19 sh vendor/vrx/tests/work/isolate.sh)
```

Substitute the desired revision and run both commands with each compiler.
Before [integration](../data/vrx-17/README.md), export `vendor/work`
at `3584321` instead and run `sh vendor/work/tests/run.sh`. Its
`vendor/work/README.md` gives the standalone Bake archive procedure.
The [later shared scan](work-batches.md#decision-traces) supersedes
the original fixed-order traversal. See [production and test costs](work-batches.md#work-and-storage)
for the current implementation.

## Stable order baseline

Verified 2026-12-30 on `work-model` following `a3e5500`.
The [stable compiler](../data/vrx-12.4/checks/work.txt) stopped at
the first safe order. The [current driver](../../vendor/vrx/WORK.md#compiler-verification)
retains that control. Match each verdict at the same binding, class
assignments, support, capacity and carry setting. Compare tagged replay
and actual cuts with the reference, and graph ancestry with every logical
order, including unsafe ones.

| Compiler comparisons | Count |
|---|---:|
| Feasible plans, including 341 operation declaration permutations | 2,145 |
| Invalid declarations or cycles | 2,792 |
| Valid programs without a safe order | 1,662 |
| Safe programs without executor support | 412 |
| Total | 7,011 |

These are deterministic test runs, including repeated inputs. They cover
the [eleven hand counts](../work-model.md#checks-for-an-independent-reference)
and `regions`, all 1,728 combinations of three-cell coverage, selection,
offset sharing and roots in `coverage`, 768 two-step batch profiles and
4,096 three-writer variants. The largest reference case has 120 orders
with 128 feasible masks each. The [separate large case](../../vendor/vrx/tests/work/large.c)
checks 257 steps, a 73-record input, a sparse extent of `SIZE_MAX` cells
and a long explicit path with just two surviving ends. It has no oracle
comparison.

**Storage choices.** On shared storage both P A Q B and Q B P A pass.
Forcing either direction leaves one answer. Adding a reader D of P with
explicit P → D → Q leaves only P first. Removing just P → D restores both
choices. The tests force each by ordering one writer before the other's
live reader. Adding Q → P directly in this last case instead creates a
[cycle before culling](../work-model.md#two-writers-sharing-one-location).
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

## Scheduling comparison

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
IDs, batch slices and classes on all 7,011 original inputs. Both
[policies](../../vendor/vrx/tests/work/compiler.c) use identical declarations,
entry values, bindings, executor profiles and partition rules. Check
the winner and tie break against the exhaustive neighbours, then compare
costs across orders. [Replay](../../vendor/vrx/tests/work/replay.c) must
match an allowed trace, cuts, lifetimes, locations, classes and dependencies.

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
a replacement](../work-model.md#two-reads-across-a-replacement),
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

In the [capacity example](../research.md#scheduling-with-batch-limits)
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
The [Work scorer](../../vendor/vrx/src/work/compiler/batch.c) scans each outgoing arc at most once
across the trials. Each trial visits at most all live records, operand
indices, exit requests and sources, plus all source pairs sharing a
location. That last count can be quadratic in sources. Trials reuse
the order and lifetime arrays and the ready heap's slots for class IDs.
Additional scratch is constant. Only the winning batch array is allocated.
The initial storage search can still take exponential time.

The [C11 commands](#reproduction) and isolated builds with `CC=gcc`
and `CC=clang-19` gave identical output under GCC 15.3 and Clang 19.1.
Address and undefined behavior checks passed the paired compiler tests.
These are deterministic batch counts on bounded programs. No rendering
or timing measurements enter the decision.

## Storage comparison

**Storage decision (16.2).** Keep the binding caller-supplied. With
two writers, one additional location saves two batches. For partial
replacement it enables a saving of one batch, which the retained
policy can miss.

The [test comparison](../../vendor/vrx/tests/work/compiler.c) uses the [two writers](../work-model.md#two-writers-sharing-one-location)
and [partial replacement](../work-model.md#partial-replacement-and-disjoint-reads)
with one record per operation, one class per batch, capacity two,
snapshot carry and full executor support. Each invocation still takes
one fixed binding. First compare the replayed policy plan with the
independent minimum over all orders and cuts **at that binding**.
Only then compare feasible results across the supplied bindings for
the same input.

The [budget](../work-model.md#three-separate-decisions) counts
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
The [reference](../../vendor/vrx/WORK.md#independent-reference) rejects that two-batch order
on both three-location bindings. R would read 8 on `0112` or 9 on
`0121` instead of 5, despite a correct exit. In both programs, the
shared witness remains legal but becomes nonminimal on separate storage.

Verified 2027-01-01 on `work-model` starting at `125b8c6`. The
[C11 checks](../../vendor/vrx/WORK.md#build-and-test) and isolated runs with `CC=gcc` and
`CC=clang-19` agreed under GCC 15.3 and Clang 19.1. The compiler
comparison passed address and undefined behavior checks. These bounds
apply to the stated bindings and executor. They imply no general
scheduling optimum or speedup.

## Grouping comparison

Verified 2027-01-01 on `work-model` starting at `570700d`. The
original comparison used a function on counts. [Milestone 22](work-batches.md)
replaced it with a typed scan that owns the cursor and all cuts. The
four input layouts still use independent enumeration and replay.

**Matched inputs.** The [comparison](../../vendor/vrx/tests/work/grouping.c) fixes two
four-record maxima in order 2 → 1 with separate locations. Each reads
cells 0, 0, 1, 1 of the same import, writes a named result and emits
one event. Cross both sets of eight split masks, four combinations of
the two breaks at the join, equal or different classes, snapshot carry
on or off and capacities 0–8. Required breaks also bracket the sequence.

All four traversals below accepted **5,720** profiles and rejected
**3,496** with no fitting partition. The [independent reference](../../vendor/vrx/WORK.md#independent-reference)
enumerated every mask. Among its minima, prefer no cut at the first
differing gap. This checks exact cuts without using the prefix rule to
derive expected positions. The [compiler comparison](../../vendor/vrx/tests/work/compiler.c)
also checks that tie rule on each previously tested order.

The [plan executor](../../vendor/vrx/tests/work/replay.c) reads the actual flat batches.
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
In the required chain A → B → A the [block check](../../vendor/vrx/WORK.md#contiguous-blocks-in-tests)
finds one order and no contiguous A block. All four scans keep three
batches at capacity three. Empty work costs zero at capacity zero.

**Traversal costs.** One successful partition pass on eight records
in one class, all gaps usable, no break between operations and capacity
three. All chose lengths `3 + 3 + 2` (mask 36). The equally cheap
`2 + 3 + 3` (mask 18) would fail the cut comparison. Bytes count
additional order metadata on x86-64 Linux. Allocations exclude input,
output and the scheduler's existing order and class storage.

| Traversal | Setup | Visits during grouping | Slices | Bytes | Allocations |
|---|---|---|---:|---:|---:|
| Work records, direct | None | 2 operations, 6 internal gaps | 4 | 0 | 0 |
| Records, indexed | Sum lengths, inspect 6 gaps, write 8 ends | 2 operations, 8 end indices | 8 | 64 | 1 |
| Compact, direct | None | 2 runs | 4 | 0 | 0 |
| Compact, indexed | Write 2 indices | 2 indices and 2 runs | 4 | 16 | 1 |

The direct record counts reflect [the current loop](../../vendor/vrx/src/work/compiler/batch.c).
The original direct scan consumed eight slices. The current reader
groups the six permitted gaps into two runs here. At a transition from
unit to wider spans it can inspect a closed gap twice. Without carry
it visits one span per operation. The other rows use test counters.
The record index reserves one `size_t` per record and writes one
exclusive end per span. It could save gap checks over repeated scans
of the same order, but a change of order invalidates those flat ends.
The compact index selects runs stored in reverse physical order. The
test constructs both physical layouts before the comparison. Reuse an
existing order if one is needed to avoid moving inputs.

On x86-64 the run is 24 B and the emitted range is 32 B.
Local cursors use constant space. Work allocates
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

**Reproduction.** The [direct and isolated C11 checks](../../vendor/vrx/WORK.md#build-and-test)
with `CC=gcc` and `CC=clang-19` agreed, including the original results.
The compiler comparison also passed address and undefined behavior
checks. In the original comparison, compiling `vendor/vrx/src/work/batch.c` with
`-std=c11 -O2 -Ivendor/vrx/include -c` and reading `.text` with
`size -A` gave 1,677 → 1,709 B under GCC 15.3 and 1,794 → 1,659 B
under Clang 19.1 from the starting revision. Neither object divides
for single units. These are object sizes and traversal counts. Timing,
arbitrary compatibility predicates and renderer applicability remain
outside this result.
