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
The [comparison driver](tests/work/policies.c), [selector](#selection-without-hints), class sort, counters,
exhaustive reference and partition checks belong to tests. The [Work-only link](../../docs/benchmarks/consolidation.md#source-and-linked-size)
contains only the adjacent exchange scheduler. The direct and archive
builds exercise the same compiled stages without a production policy switch.
For each bounded input the [comparison](tests/work/compiler.c) owns one
enumeration and checks each requested policy against it. Scheduling cases
run all four policies. [Layout cases](tests/work/grouping.c) run the public
policy and compare three additional traversals against the same answers.
Both require empty plans with diagnostics on rejection and independently
replay every success. Each caller frees the plan before reusing its
declarations. Only observations and policy statistics survive for
comparison. Suite totals contain no case references. The
[shared fixtures](tests/work/fixtures.h) supply declarations and
permutations. The interpreter, plan executor and compact stream decoder
derive their observations independently.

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

The private compiler boundary is the **scored** first safe order. Preparation
resolves and checks the binding before executor support. After the last
storage search the ready heap becomes a class table indexed by rank.
Live pending counts are spent. The private region proof can reuse their
slots for membership while walking the original order once.

All candidates start from those ranks and the same exact score. Trial
lifetimes borrow the source endpoints until execution. A rejected trial
can leave them stale. Only the chosen order is installed. Finalization
reconstructs its endpoints, emits its slices, transfers live operands and
releases scratch, including on failure. Test controls use the same
preparation, partition scan and finalization. The adjacent control always
calls the public entry point.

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

The private [C11 search](src/work/exchange.h) takes a count, the original
score and a typed domain scorer. It returns a score and the right position
of one pair. Zero keeps the original, including empty work. Strict
improvement preserves the leftmost tie. A forbidden move is skipped.
A scoring error aborts the search.

The [position mapping](src/work/order.h) reads each trial from the
unchanged order. Work checks semantic arcs and recomputes storage
lifetimes before counting batches. The [private renderer test](README.md#tests)
scores native entries within a fixed interval with the same
[Work prefix](#fixed-order-grouping) and local table accounting. Each domain
applies its own winner. Neither lends permission to reorder work in the other.

### Scalable work scheduling

**Private comparison (19).** Start at the same first safe order with
the same binding, live dependencies, operation support, class IDs and
capacity. The public compiler still chooses one exchange. A class ID
permits batching and supplies a deterministic sort key. It grants no
permission to move an operation.

**Bound.** For unit steps and positive capacity `C`, a class with `m`
members needs at least `ceil(m / C)` batches. Each batch serves only one
class. Sum over classes, including zero for empty work. If every
permutation is legal and no break intervenes, sorting by class attains
the sum. The [prefix rule](#fixed-order-grouping) fills all but possibly
the last batch of each class. More generally, in a feasible partition
with `b` batches of a class, its unused slots total `b C − m`. Equality
holds exactly when this is less than `C` for every class. A strict
A → B → A chain needs three batches at capacity two despite the lower
bound of two.

**Independent regions.** Keep membership and region order fixed. At
fixed binding, individually legal permutations within disjoint contiguous
regions preserve [semantic order and storage](../../docs/work-model.md#storage-and-lifetimes)
when combined. A reversed precedence has two witnesses. A storage violation
needs at most three instants from the installation of a source through
an intervening clobber to a read. Entry and exit are fixed. Among three instants,
at most one region can contain two or more. Only that region can change
their relative order. Any violation would already occur in that region's
individual trial. Simultaneous writes and read-before-write within one
step never change.

Batch costs can still interact. Work uses this sufficient test to
certify free permutation and additive costs on the first safe order.

1. Split at required gaps. Keep any piece containing a break owner or
   a non-unit step fixed. Every movable piece therefore has program ends
   or breaks imposed by fixed neighbours on both sides. A break moves
   with its owner. No cut is inserted by the scheduler.
2. Require no internal live arc. This includes data and explicit order
   through omitted steps, hence required event order. A path between
   members cannot leave and reenter a contiguous piece of a topological
   order. All crossing arcs still point forward.
3. Require each possible destination in the piece to be the only source
   at its location in the live binding. The location-sorted source
   table makes two neighbour checks sufficient. This includes possible
   clobbers. No other installation can destroy a moved result. Internal
   reads of those results would require a data arc. All other reads see
   the same tags since they stay between the same outside installations.
   Repeated reads may share a source. Recompute inclusive lifetimes once
   after committing the winners.

These are conservative conditions. They exclude some useful legal
orders, including the [separate replacement](../../docs/work-model.md#two-reads-across-a-replacement)
with an internal producer edge. Given the fixed pieces, forced gaps make
the costs additive. The sum of the movable pieces' bounds and the fixed
pieces' prefix costs is optimal under those restrictions.

**Decision rule.** On each admitted piece, [stably order entries](tests/work/classes.h) by
ascending class, preserving input order within equal classes. Score the
original and the entire candidate with the same unit prefix rule. Commit
only a strict decrease. No sequence of local savings is assumed.
See the [comparison and cost bounds](#scaling-comparison).

| Capacity two | Original | First pair exchanged | Last pair exchanged | Both | Grouped |
|---|---|---|---|---|---|
| Free A B A B | A B A B, 4 | B A A B, 3 | A B B A, 3 | B A B A, 4 | A A B B, 2 |

Even a single change can lose across unprotected edges. In
`B | B A B | B` the middle alone improves from three to two. Without
forced cuts, `[B B] [A] [B B]` becomes `[B] [A] [B B] [B]`.
With forced gaps on both sides of the middle, its saving is real.
The [admission check](tests/work/regions.h) requires the latter guarantee.

### Selection without hints

**Private comparison (21).** Minimize batches at fixed declarations,
entry values, binding and executor. Keep the first safe order on ties.
When both alternatives improve it equally prefer stable class grouping.
One exchange retains its own leftmost tie break. The [three decisions](../../docs/work-model.md#three-separate-decisions)
have different owners and lifetimes. No fact survives a new compilation.

| Decision | Established by | Valid until | Check or reuse cost |
|---|---|---|---|
| Semantic legality of the starting order | Work resolves reads and roots, projects live arcs including explicit bridges, binds possible writes and proves inclusive lifetimes. | Moving a step invalidates positions and lifetimes. Changing roots, accesses or binding requires new preparation. | Reuse the [first safe order](#how-a-plan-is-chosen). Storage search can be exponential. No repeat search. |
| Executor support for every path | The profile supplies binding support, operation support, equality classes, capacity and snapshot carry. Work checks indivisible spans and required gaps. | Classes follow ranks across moves at this profile. Counts and cuts belong to an order. | One classifier call per live step and one initial record scan. Reuse the score and class array. Emit the selected partition once. |
| Keep the order | Work has fewer than two steps, capacity one, or a score equal to the capacity lower bound. | For this profile and live set. Each live step has at least one record. | Test the weaker step-count bound in constant time after support, including empty work at zero capacity. Accumulate exact record counts during admission. |
| Group by class | Work proves [independent regions](#scalable-work-scheduling) from existing edges, breaks, widths and neighbours of each destination in the sorted source table. Class keys alone grant no permission. | Preserve region membership and order, binding and boundary owners. A certificate covering the whole order proves the global class bound. | One visit per step, at most one per incoming arc and destination. In a free unit region nondecreasing classes or fewer than three members already attain the bound. Otherwise use the stable merge. |
| Try one exchange | Work checks the reversed pair against semantic arcs, then checks the trial's concrete lifetimes, including possible clobbers. | Only that pair in the original order at this binding. | [At most n−1 trials](#scheduling-comparison), each potentially revisiting all records, operands, sources and co-located pairs. Restore winning lifetimes. |

The [test selector](tests/work/policies.c) accepts a whole free interval's
minimum without running exchange. Any feasible score of `ceil(records / capacity)`
also proves optimality. On mixed inputs a break owner can move
in an exchange. Compare the certified pieces' combined score with one
exchange **from the same starting order**. Never add their savings.
Keep improving pieces in two temporary runs. Only the winning grouped
order is copied to the compiler, including unchanged gaps. Release the
block before allocating batches. Exhaustion aborts the compilation.
The selector owns the score and request size. Counters report the
grouping gain even on a loss and count only ranks installed on a win.
See the [control results](#selection-comparison) and [current costs](../../docs/benchmarks/scheduling-state.md#work-and-storage).

**Public hint decision.** The [comparison](#selection-comparison) supports
using the existing declarations for batch count at fixed binding and
executor. No caller estimate is needed. Estimates cannot authorize moves,
prove storage safe or bypass validation.

Work cannot infer native reordering permission from a batch key,
price binding changes or predict future reuse. Rendering must prove
[independent ordering and batching permissions](README.md#ordering-and-reference-execution),
stable boundaries, class equivalence and capacity units for each native
interval. Recheck those facts when the packets, permissions, bindings or
limits change. The [private renderer comparison](README.md#tests) uses
the same closed-interval decision and stable merge on packet references.
Each caller supplies a typed comparison whose equality means exactly
that two admitted units can occupy the same batch, subject to capacity.
Work compares class IDs through ranks. VRX compares [native bindings](src/compiler/class.h)
through packet references. Neither algorithm inspects the other's layout.
The [prefix scan](#fixed-order-grouping) compares a candidate with
the head of the open batch only if it can fit. Class equality must be
transitive. The merge comparison counter excludes these checks.
Work's rank scratch, scans and policy results are unchanged.
See the [transfer results and costs](../../docs/work-equivalence.md#selection-on-native-packets).

Work could count distinct classes exactly during the merge. A count alone
cannot distinguish A A B from A B A. [Sequence density](src/compiler/sort.c)
permits direct indexing for unique sequence IDs, whereas class IDs can
repeat or span `size_t`. The rank merge needs neither a key-range allocation
nor a definition lookup. No new caller data enters selection.

### Fixed-order grouping

Both production compilers and the private scorers instantiate
[one C11 scan](src/work/prefix.h). Its typed input reads a [run](src/work/runs.h)
at a position and record offset and supplies a borrowed class key.
The record count is a positive multiple of the indivisible unit width.
All unit boundaries admit cuts. Breaks apply at the two outer edges.
A further run at the same position can describe irregular permissions.
Keys and unread inputs must remain valid until the scan returns.

Work starts empty at the interval's first position. It consumes the
longest prefix of whole units in one class without crossing a required
break or the count limit. A class change or a next unit too wide for
the remaining space closes the batch. Keep that next run for the next
batch. Inside a run with `r` slots left and width `w`, use
`r − r % w` records when splitting. Continue at the first unconsumed
offset. This reaches the same gap as considering every unit in order,
so the [fixed-order proof](#how-a-plan-is-chosen) applies.

The sink receives a complete batch with its first key, half-open input
range, starting offset and record count. Preserve all step observations
even when batches cross steps. The scan can read one run ahead. It stops
on a reader or sink error, or reports the position and width of the
first infeasible unit. Discard partial results on failure. Empty work
succeeds at zero capacity. A nonempty input then fails on its first unit.

[Portable operations](src/work/batch.c) supply a whole step without
snapshot carry. With carry, combine consecutive legal gaps into a run
of width-one units and retain each wider span intact. Only the initial
pass classifies operations. The winner emits [flat batches](#plan-and-rejection).
[Rendering](#rendering-specialization) and the [compact test](#grouping-comparison)
consume offsets directly. No step moves during this scan. See the
[matched traces](../../docs/benchmarks/work-batches.md#decision-traces).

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
The [comparison checks](../../docs/benchmarks/work-comparisons.md#ownership-and-checks)
run faults on fresh declarations and plans for each policy. After a
lost record, all four policies must recover the original records and
cuts on the next input. After a capacity rejection, increasing capacity
alone must produce a valid single batch with no stale diagnostic.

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

### Scaling comparison

**Decision (19).** Recommend testing [stable class grouping](#scalable-work-scheduling)
on independently certified unordered renderer intervals of unit inputs.
Keep the public Work policy and production rendering unchanged. A renderer
must establish that native compatibility really is an equality class,
that capacity counts the same units and that no outside batch can join.
These results establish neither a native preparation cost nor a frame
time benefit.

**Small cases.** The [compiler tests](tests/work/compiler.c) check each
policy against the same [independent reference](#independent-reference).
Enumerate every ordering of equality classes through five live steps by
using every word whose distinct keys are exactly `0..k−1`. Larger keys
can be ranked without changing equality or order. Try capacities one
through the word length, plus empty work once. Each step reads a shared
import and emits an event. Up to four steps also write named outputs.
Check the full decoded trace, locations, lifetimes, dependencies, cuts
and predicted savings against exhaustive orders and partitions.

| Feasible inputs, including declaration permutations where tested | Original batches | One exchange | By class | Global minimum |
|---|---:|---:|---:|---:|
| 3,052 free class patterns and capacities | 13,572 | 12,844 | 12,216 | 12,216 |
| 2,145 [original inputs](#scheduling-comparison) | 6,013 | 5,859 | 6,012 | 5,859 |
| 85 capacity and break controls | 227 | 192 | 227 | 185 |
| 8 storage choices | 25 | 23 | 25 | 22 |
| 21 A B A inputs including strict and capacity one | 63 | 56 | 56 | 56 |
| 6 interaction and storage controls | 21 | 15 | 17 | 14 |

Grouping attained every free minimum, improving 1,150 inputs and
keeping all 1,902 ties. On the original inputs it improved only one,
versus 154 for one exchange. A break before the second of two equal
steps is already a miss. The policy fixes both pieces while reversing
the steps moves the break outside. The three policies agreed on all
4,866 original rejections and 24 further unsafe bindings. Each detected
all 16 original plan faults.

The oracle confirmed all five A B A B costs above and both middle
permutations with and without forced cuts. In B A B with no edges, the
first B reads an import and A replaces it with the same value. With
separate storage A B B is safe. With sharing, three of six orders are
unsafe, including A B B, even for an unguaranteed clobber. B B A remains
legal, but the conservative test retains B A B. Beyond the oracle, two
regions around one fixed step with breaks on both sides saved two batches
with one allocation and preserved a crossing edge.

**Scheduling cost.** Start at the first safe order. Include classification,
admission, scoring, committing ranks, lifetime updates and batch emission.
For `n` live steps, let `R` count records, `E` live arcs including storage
constraints, `A` read and possible write indices plus exit requests and
their indices, and `F` the cost of the classifier calls. The initial scan
classifies once per step. [Admission](tests/work/regions.h) reuses the pending
slots for region membership and scans each incoming arc and destination at most
once. Each admitted piece of length `m > 1` uses two full prefix scans and
`ceil(log2 m)` bottom-up merge passes. Each pass copies `m` ranks and
makes at most `m` comparisons. Equal keys take the left rank first.
All piece lengths sum to `n`. The current selector can copy up to `n`
ranks to assemble a mixed candidate and `n` to install a winner.
One lifetime refresh suffices for all improvements.

Total work is **O(F + R + E + A + n log(n+1))**, or **O(n log n)**
on the unit family below. Dense dependencies or many operands need not
be subquadratic in step count alone. Declaration lookup, graph projection
and the potentially exponential [first safe order search](#how-a-plan-is-chosen)
precede all three policies and have no such guarantee.

**Scaling control.** The [C11 test](tests/work/large.c) runs all three
policies on one unordered interval of unit events at capacity two.
Each A B A has its own two keys and the single trailing event has a
fresh key. Only the fixture knows the triples. Every adjacent pair
differs. Exchanging neighbours within a triple joins its two As.
Exchanging neighbours across triples moves both away from their
partners. A singleton tail has no partner. Sorting joins all
`floor(n / 3)` pairs. The test checks the exact event order, batch slices
and classes. The remaining columns count class scheduling.

| Steps | Original | Exchange | Grouped | Linear scan visits | Key comparisons | Merge copies | Committed ranks | Peak extra bytes |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 3 | 3 | 2 | 2 | 18 | 3 | 6 | 3 | 48 |
| 6 | 6 | 5 | 4 | 36 | 10 | 18 | 6 | 96 |
| 30 | 30 | 29 | 20 | 180 | 82 | 150 | 30 | 480 |
| 300 | 300 | 299 | 200 | 1,800 | 1,466 | 2,700 | 300 | 4,800 |
| 10,000 | 10,000 | 9,999 | 6,667 | 60,000 | 73,379 | 140,000 | 10,000 | 160,000 |

Linear visits add the admission and score counters to one step visit
each for initial support, lifetime refresh and emission. There are no
arcs or operands here. Original order needed two scans in this control.
The [current finalizer](../../docs/benchmarks/scheduling-state.md#work-and-storage)
also refreshes lifetimes on unchanged orders. One exchange
uses `n` partition scans plus emission and `n` lifetime scans including
restoration, or `2n² + n` step visits. Rank writes on these winning
inputs fell from `4(n−1) + 2` to two. Both controls use constant extra scratch.

All policies borrow the order and class arrays (160,000 B together at
10,000 on x86-64). Grouping allocates two more arrays of `n` ranks in
one block on the first admitted nontrivial piece. It reuses that block
and frees it before allocating batches. No operation or payload is copied
by the sort. Bytes above count additional heap scratch, excluding allocator
metadata, constant stack state, the input graph and returned plan. All
policies publish one step per event and one batch slice per batch.

The [direct C11 checks](#build-and-test) and isolated builds with
`CC=gcc` (15.3) and `CC=clang-19` (19.1) produced identical output.
The compiler comparison also matched with Clang address and undefined
behavior sanitizers. LeakSanitizer required running the same binary
outside process tracing. No rendering SDK, GPU execution or timings.

### Selection comparison

**Verified 2027-01-01 (21), starting at `38b6afb`.** The [four runs per input](tests/work/compiler.c)
use independent mutable declarations with the same names, values, binding
and executor. The three controls run separately. The [selector](#selection-without-hints)
sees only the compiler state. Each successful path classifies every live
operation exactly once. Compare the selected order and cuts to the cheaper
control, preferring grouping on an improved tie. Independently check all
four replays against one exhaustive enumeration of read sources, lifetimes,
locations, dependencies, outputs, events, supported partitions and costs.

| Feasible cases | Original | Exchange | Grouped | Selected | Minimum | Selected vs exchange, gains / ties / losses |
|---|---:|---:|---:|---:|---:|---:|
| 2,145 original | 6,013 | 5,859 | 6,012 | 5,859 | 5,859 | 0 / 2,145 / 0 |
| 3,052 free unit | 13,572 | 12,844 | 12,216 | 12,216 | 12,216 | 604 / 2,448 / 0 |
| 85 capacity and breaks | 227 | 192 | 227 | 192 | 185 | 0 / 85 / 0 |
| 8 storage choices | 25 | 23 | 25 | 23 | 22 | 0 / 8 / 0 |
| 21 A B A | 63 | 56 | 56 | 56 | 56 | 0 / 21 / 0 |
| 6 interactions | 21 | 15 | 17 | 15 | 14 | 0 / 6 / 0 |

Batch sums include declaration permutations. The [test log](../../docs/data/vrx-21/work.log)
also records dispatch separately from wins. The selector skipped both
searches on 1,130 original inputs, tried exchange alone on 1,014 and
merged on one. Summing record counts during admission [removed 175 searches](../../docs/data/vrx-21/links.txt)
over the step-count bound alone. On free words it skipped 770 searches
and tried 2,282 merges. All 3,052 attained the class bound without exchange.
All four paths matched the 4,866 original rejections and 24 further unsafe
bindings, including diagnostic details and empty plans. Each detected
all 16 original plan faults.

**Limits of the rules.** At capacity two a [single break on two equal steps](#scheduling-comparison)
already defeats unconditional grouping. Conversely, A B C A needs four
batches after any one exchange and three after grouping. With at most
three free units any separated repeat can join in one exchange. A B A
also shows why a cost tie need not preserve order across policies.
Selection chooses A A B and exchange chooses B A A. The [three-step,
two-break miss](#scheduling-comparison) remains.

The [mixed controls](tests/work/large.c) have unit records, two sparse
keys, capacity two and a crossing edge. Vertical bars show forced cuts.

| Initial order | Break owners | Exchange | Grouped | Selected |
|---|---|---:|---:|---:|
| `A B A \| A \| B A B` | Middle A owns both | 6 | 5 | 5 |
| `A B A \| B A B` | First B of the second triple owns the break before it | 4 | 5 | 4 |

The second case is a smallest unit example where a **positive** grouping
gain still loses to exchange. Moving the break yields `A B A A | B B`.
An improving free piece needs at least three members. A swap inside it
cannot beat its minimum. With at most two outside members, a swap across
its boundary moves the forced cut one position and can save at most one
batch. Swapping the two outside members on the same side also retains
the owner's forced cut between them and can add only one join to the piece.
Milestone 21 restored the original via the positions used for admission.
The [current selector](../../docs/benchmarks/scheduling-state.md#order-and-cut-traces)
keeps it intact and restores the winner's lifetimes before emission.

**Work and memory.** From the first safe order through batch emission,
including selection, the [unit family](#scaling-comparison) takes
**O(n log n)**. The five linear visits per step cover initial support and
score, admission, scoring the sorted candidate, lifetime refresh and
emission. The standalone grouping control also scores the original piece.
The [full series](../../docs/data/vrx-21/work.log) checks exact orders,
classes, cuts, zero exchange trials and at most one key comparison per
merge copy at 3, 6, 30, 300 and 10,000 steps.

| 10,000 events | Batches | Linear step visits including repeated scans | Extra allocations | Peak extra heap B |
|---|---:|---:|---:|---:|
| Original | 10,000 | 20,000 | 0 | 0 |
| Exchange | 9,999 | 200,010,000 | 0 | 0 |
| Grouped | 6,667 | 60,000 | 1 | 160,000 |
| Selected | 6,667 | 50,000 | 1 | 160,000 |

Selection found the first inversion on the second key check. Both merges
used 73,379 key comparisons, 140,000 rank copies and 10,000 commits.
Both free their two temporary rank arrays before batch allocation.
Peak requested scratch on x86-64 grows from 880,000 B to 1,040,000 B.
No payloads are copied. Mixed work can pay both the [grouping bound](#scaling-comparison)
and [exchange cost](#scheduling-comparison). The table records Milestone 21's
scan counts. These bounds exclude preparation of the first
safe order. There is no general subquadratic or frame-time claim.

**Isolation and reproduction.** On Ryzen 7 7800X3D, x86-64 Linux
7.3.0-27, [matched links](../../docs/data/vrx-21/links.txt) used C11
`-O2 -g` without LTO. Counts include all C and header lines in each Work
directory. The public header is unchanged.

| Work area | Lines / bytes before → after | GCC 15.3 executable .text B | Clang 19.1 executable .text B |
|---|---:|---:|---:|
| Production sources and consumer link | 1,063 / 34,292 → 1,067 / 34,402 | 14,113 → 14,032 | 14,555 → 14,589 |
| Test sources and comparison link | 4,694 / 158,095 → 4,825 / 164,440 | 83,344 → 86,672 | 116,503 → 118,279 |

The [link check](../../benchmarks/vrx/cpu/selection.sh) inspects disassembly
including inlined sources. No selector, class merge or test counters
entered either consumer. All 19,439 public calls matched byte for byte
including plans, diagnostics and allocation reports. The [19,437 common calls](../../docs/data/vrx-20/plans.log.gz)
also matched the previous log. The two additional calls are in the
[link report](../../docs/data/vrx-21/links.txt). At 10,000 the public
compiler still made five positive requests and retained 639,976 B.

Run the [direct, isolated and archive checks](#build-and-test) from the
repository root. GCC and Clang direct and isolated reports matched the
archive. The extra link comparison uses GNU binutils and the existing
allocation probe's SDL headers. The isolated suite needs no SDK.

```bash
out=$(mktemp -d)
bash benchmarks/vrx/cpu/selection.sh "$out/links"
clang-19 -std=c11 -pedantic-errors -Wall -Wextra -Werror -g -O1 -fno-omit-frame-pointer \
  -fsanitize=address,undefined -fno-sanitize-recover=all -Ivendor/vrx/include \
  vendor/vrx/tests/work/{compiler,reference,replay,large,policies,grouping,blocks}.c \
  vendor/vrx/src/work/*.c -o "$out/check"
ASAN_OPTIONS=detect_leaks=1 "$out/check"
```

Address, undefined behavior and leak checks passed. Leak inspection
required running the same binary outside process tracing.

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

Verified 2027-01-01 on `work-model` starting at `570700d`. The
original comparison used a function on counts. [Milestone 22](../../docs/benchmarks/work-batches.md)
replaced it with a typed scan that owns the cursor and all cuts. The
four input layouts still use independent enumeration and replay.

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

| Traversal | Setup | Visits during grouping | Slices | Bytes | Allocations |
|---|---|---|---:|---:|---:|
| Work records, direct | None | 2 operations, 6 internal gaps | 4 | 0 | 0 |
| Records, indexed | Sum lengths, inspect 6 gaps, write 8 ends | 2 operations, 8 end indices | 8 | 64 | 1 |
| Compact, direct | None | 2 runs | 4 | 0 | 0 |
| Compact, indexed | Write 2 indices | 2 indices and 2 runs | 4 | 16 | 1 |

The direct record counts follow from [the loop](src/work/batch.c).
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

**Reproduction.** The [direct and isolated C11 checks](#build-and-test)
with `CC=gcc` and `CC=clang-19` agreed, including the original results.
The compiler comparison also passed address and undefined behavior
checks. In the original comparison, compiling `vendor/vrx/src/work/batch.c` with
`-std=c11 -O2 -Ivendor/vrx/include -c` and reading `.text` with
`size -A` gave 1,677 → 1,709 B under GCC 15.3 and 1,794 → 1,659 B
under Clang 19.1 from the starting revision. Neither object divides
for single units. These are object sizes and traversal counts. Timing,
arbitrary compatibility predicates and renderer applicability remain
outside this result.

### Rendering specialization

The [graph algorithms](src/work/graph.h) are a private C11 specialization
header. Include it once in the graph implementation after supplying the
graph, arc, dependency pair and index types and the ready key. The owner
constructs one-based adjacency and counts incoming constraints for the selected nodes. The
traversal consumes those counts and writes dense indices to caller scratch.
The first pass covers every declaration. Only after success may the caller
seed or use roots, close over data edges, bridge explicit paths and add
storage constraints. A bridge can grow the arc array. No pointer into that
array survives an insertion. Reuse the queue only between walks.

The common pair reduction sorts by predecessor and successor and ORs
reason bits for equal endpoints in place. The owner selects the array
and when its order can change. Work reduces its dense arcs before
linking them. Rendering reduces only the live public ID pairs after
traversal. Sorting its adjacency would change cycle witnesses.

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
| [Single adjacent exchange](#choosing-one-exchange) in a private build | VRX supplies one optimized unordered interval after sorting and scores it with the shared fixed-order rule. Group membership, boundaries and reuse proofs stay fixed. |
| [Fixed-order grouping](#fixed-order-grouping) on [production packets](README.md#draw-contract) | The renderer establishes order, interval boundaries, geometry, payload and shader compatibility, device limits and split permission. Directional copy adjacency needs a different compatibility test. |

[Packet facts](src/compiler/batch.h) describe a fixed interval to Work.
Each divisible indexed packet of N instances supplies N width-one units.
Reference mode forbids joining packets while preserving legal internal
splits. Arrays, generated draws and other indivisible packets supply
one width-N unit with breaks at both ends. Only proven unit intervals
can use cached state for class equality. Every other join requires the
full packet class. Work chooses the longest prefix in either layout.
[Emission](src/compiler/batch.c) maps slices back to packet positions,
checks host table bytes and retains the phase output. Trials charge
only their own interval. No Work program or instance list is constructed.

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

Work now checks the original predecessor on the left. Reject required
edges before recomputing trial lifetimes and checking the fixed binding.
The [position mapping](#choosing-one-exchange) leaves ranks intact. Only the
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
