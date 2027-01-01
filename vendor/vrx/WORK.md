# Work compiler

[vrx_work.h](include/vrx/vrx_work.h) compiles one finite [work program](../../docs/work-model.md#program)
in standard C11. Work is the portable component of VRX. It depends only
on the C standard library. It plans a deterministic execution for one fixed
binding. The caller supplies the domain, storage and executor. The compiler
never calls the operations, mutates entry values or emits events.

[Build and test](#build-and-test) · [Input](#input-and-ownership) ·
[Plan and rejection](#plan-and-rejection) · [Scheduling](#how-a-plan-is-chosen) ·
[Verification](#compiler-verification) · [Reference](#independent-reference)

## Build and test

The [VRX project](project.json) builds one static library. Include
`<vrx/vrx_work.h>` and link `libvrx.a` directly, as in the
[standalone consumer](tests/work/consumer.c). A Work-only program needs
only the C runtime. The linker selects the compiler objects without
pulling in rendering. The umbrella header `<vrx.h>` also exposes Work.

The [portable compiler](src/work/compiler/) owns program preparation,
cell storage, batching and plan emission. It instantiates the same private
[graph](src/work/graph/) and [scheduling](src/work/scheduling/) headers
as rendering. Only these headers are shared across the two modules.
Work has no dependency on `src/rendering/` or `src/core/`.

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

```sh
bake rebuild vendor/vrx
sh vendor/vrx/tests/archive.sh
```

The [link audit](../../benchmarks/vrx/cpu/selection.sh) compares public calls
against a control revision and inspects disassembly for inlined test code.
Only the public scheduler belongs in a Work consumer. Use Bash, GCC,
Clang 19, GNU binutils and SDL headers for the allocation probe.

```bash
control=7f46578  # Replace with the unchanged revision for a new comparison.
out=$(mktemp -d)
bash benchmarks/vrx/cpu/selection.sh "$out/links" "$control"
```

The probe uses current fixtures on both sides. If the fixtures changed,
also compare the [original driver](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-comparisons.md#reproduction).
Compare `before-gcc/costs.log` and `after-gcc/costs.log` separately.
The script matches plans, diagnostics and retained bytes across revisions
and all costs across compilers within a revision.

## Input and ownership

Pass a program, binding and execution profile to `work_compile` and provide
fresh storage for the resulting `work_plan`. On success keep the program
and everything it references immutable until `work_plan_fini(&plan)`.
This replaces `work_free`. It releases the arrays and clears the caller's
plan for reuse. Finalize a successful result before compiling into the same
storage again. An empty plan is safe to finalize. The plan owns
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

[`work_prepare_schedule`](src/work/compiler/prepare.c) submits the program and
binding to [`work_graph_compile`](src/work/graph/compile.h) and scores the
accepted order. `work_find_operation_rank` maps an operation ID to its
position in the sorted step table. That rank stays fixed when the order
changes. The driver calls `seed_roots` after validation and
`stage_dependencies` after storage succeeds.

1. [Resolve declarations](src/work/compiler/compile.c) by name and cell before culling.
   Index every possible write, even if it supplies no value. Follow parents
   only across untouched cells. A read may select multiple producers.
2. [Order the full graph](src/work/graph/compile.h) with a ready heap keyed by operation
   name. On failure follow unresolved predecessors to a repeat to identify
   a cycle edge. Seed outputs and events only after validation. Walk the full order backwards,
   following data reasons. For each survivor follow explicit predecessors
   through omitted nodes to the nearest survivors. Keep both reason bits
   when a pair serves both purposes.
3. [Bind live cells](src/work/compiler/storage.c) once. On each live order compute first and
   last use of every defining cell. For the first inclusive overlap at a
   location, try ordering one installation and all its readers before the
   other installation. A reader in the replacing step already reads first.
   Entry must be first and exit claims must be last. Simultaneous claims
   cannot share. For two possible directions try the lower version and
   cell first. The driver saves the other direction with its edge prefix.
   A blocked trial resumes the most recent remaining direction. A terminal
   collision or allocation failure aborts all trials. Recompute the order
   and lifetimes after each new constraint. Stage only the semantic prefix
   as public dependencies once the order is safe.
4. [Check executor support](src/work/compiler/batch.c) while scoring the first safe order.
   Classify each live operation once. Divide each step into indivisible
   spans at its permitted gaps if the executor can carry a snapshot.
   A span larger than capacity cannot fit in any order. Otherwise each
   span could run alone, so feasibility under this profile is independent
   of the chosen safe order.
5. Also score each [single adjacent exchange](#choosing-one-exchange)
   that respects semantic dependencies and passes a fresh storage check.
   For each order join as many consecutive spans as fit in one class,
   stopping at required breaks. Choose the fewest batches, preferring
   the original order and then the leftmost exchange on ties. Restore
   lifetimes for the chosen order and emit its batches with the same rule.
   The binding and public dependencies stay fixed.

Preparation ends with the **scored** first safe order. Only after the last
storage retry can the ready heap become a class table indexed by rank
and the private region proof reuse pending counts for membership.

All candidates start from those ranks and the same exact score. Trial
lifetimes borrow the source endpoints until execution. A rejected trial
can leave them stale. Only the chosen order is installed. Finalization
reconstructs its endpoints, emits its slices, transfers live operands and
releases scratch. Failure releases all temporary storage and publishes
no partial plan.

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

The private [C11 search](src/work/scheduling/exchange.h) takes a count, the original
score and a typed domain scorer. It returns a score and the right position
of one pair. Zero keeps the original, including empty work. Strict
improvement preserves the leftmost tie. A forbidden move is skipped.
A scoring error aborts the search.

The [position mapping](src/work/scheduling/order.h) reads each trial from the
unchanged order. Work checks semantic arcs and recomputes storage
lifetimes before counting batches. The [private renderer test](README.md#tests)
scores native entries within a fixed interval with the same
[Work prefix](#fixed-order-grouping) and local table accounting. Each domain
applies its own winner. Neither lends permission to reorder work in the other.

### Fixed-order grouping

Both production compilers and the private scorers instantiate
[one C11 scan](src/work/scheduling/prefix.h). Its typed input reads a [run](src/work/scheduling/runs.h)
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

[Portable operations](src/work/compiler/batch.c) supply a whole step without
snapshot carry. With carry, combine consecutive legal gaps into a run
of width-one units and retain each wider span intact. Only the initial
pass classifies operations. The winner emits [flat batches](#plan-and-rejection).
[Rendering](#rendering-specialization) and the [compact test](tests/work/grouping.c)
consume offsets directly. No step moves during this scan. See the
[matched traces](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-batches.md#decision-traces).

## Rendering specialization

Both callers instantiate one private C11 [graph state](src/work/graph/state.h)
and [traversal](src/work/graph/traversal.h). Work owns dense nodes, one-based
adjacency, edge capacity, live flags, counts, order and queue. Steps and
renderer groups live in separate arrays indexed by rank or declaration.
Only indices survive growth. A failed insertion changes neither the
retained prefix nor its heads. Abort the build on allocation failure.

Work restores both heads when undoing an appended suffix. Each sort
starts with fresh counts for the selected endpoints, including parallel
edges. Only after the last sort of a choice may lifetime positions or
executor classes borrow the queue. A new renderer choice restores the
full order and starts with fresh roots. A portable storage retry keeps
the live set and explicit bridges. [`work_graph_compile`](src/work/graph/compile.h)
owns full validation, root iteration, projection, storage trials and staging.
Portable Work supplies one root set and retains the accepted graph through
batch emission. [`vrx_build_render_projections`](src/rendering/constraints/projection.c) submits one or more
root sets with fixed storage constraints and no search. It stages
public pairs and region lifetimes for inspection, compact steps for
frame execution and both together for each reusable plan choice.
Work discards earlier stages if a later choice fails.

The [driver](src/work/graph/compile.h) alone starts a sort. Only a
blocked storage trial can consume a saved alternative. A blocked full
order reports a cycle. With fixed renderer hazards a blocked live order
also reports a cycle. A terminal storage conflict, failed allocation or
failed stage ends the build even with untried directions. The stage
releases its incomplete product before Work discards earlier choices.
The [two rollback boundaries](../../docs/work-graph-compilation.md#state-and-control-flow)
keep trial edges out of portable dependencies and choice-specific edges
out of the next renderer schedule.

| Decision | [Portable Work](src/work/compiler/prepare.c) | [Rendering](src/rendering/constraints/projection.c) |
|---|---|---|
| Ready key and rollback point | Rank by sorted name. Save the live prefix when both storage directions are possible. | Rank declaration indices by work ID. Save the structural prefix and full order only for multiple choices. |
| Edges and cycle witness | Sort and combine dense semantic pairs, then rebuild links in ascending predecessor order before validation. | Keep parallel edges in insertion order for [exact diagnostics](README.md#dependencies-and-liveness). Reduce only the live public ID pairs after traversal. |
| Coverage and reuse | A possible clobber blocks inheritance. Search permitted storage directions and protect readers through inclusive cell lifetimes. | [Partial replacements](src/rendering/recording/logical.c) require complete writes. Check byte and image ranges, guarded prefixes and generations. Overlapping writers need a proven direction. Round [lifetimes](src/rendering/constraints/lifetimes.c) to steps and physical passes and retain pins until retirement. |
| Scheduling | Breaks move with their operations. Check each adjacent trial against semantic edges and storage. | Respect phases, fixed intervals, effect isolation and directional copy adjacency. [Private tests](README.md#headless-command-checks) can search optimized unordered intervals. |

The shared pair reduction sorts by predecessor and successor and ORs the
reason bits of equal pairs. Test each reason separately. Bit values differ
between callers. Cycle walks follow unresolved predecessors in adjacency
order. Only producer reasons propagate liveness. Only explicit order,
including renderer phase order, bridges omitted work.

[Rendering](README.md#draw-contract) supplies [packet facts](src/rendering/compiler/batch.h)
to the [fixed-order scan](#fixed-order-grouping) without creating a portable
program or instance list. A divisible indexed draw supplies N width-one
units. An indivisible draw supplies one width-N unit with breaks at both
ends. Reference mode also separates packets. Rendering maps chosen ranges
to offsets, checks host table bytes and owns emission.

## Compiler verification

The [comparison driver](tests/work/compiler.c) translates each bounded
[fixture](tests/work/fixtures.h) and enumerates its answers once. The
[case](tests/work/check.h) owns the declarations, answers and observations.
Keep it stationary. Free each plan before reusing its inputs. Compare
completed observations and accumulate suite totals without retaining plan
pointers. The [interpreter](tests/work/reference.c), [plan replay](tests/work/replay.c)
and compact decoder derive their answers independently of the scheduler.

| Check | Required result |
|---|---|
| Graph | Intersect predecessors over **all** logical orders, including unsafe ones. Match ancestry against that intersection. Compare sorted pairs, reason bits and source counts across policies. Exercise explicit paths through dead steps, both storage directions, backtracking and exhaustion of both directions. |
| Execution | Classify each live step once. Walk the returned slices, read tagged locations and invalidate possible clobbers. Match record identities, read sources, values, locations, inclusive lifetimes, classes, outputs and ordered events. |
| Partition | Require the minimum for that order. Among equal minima prefer no cut at the first differing gap. Pass the decoded trace and actual mask to `ref_check`. Report a legal miss of the global minimum separately. |
| Rejection | Invalid input or a cycle, unsafe storage and unsupported execution must leave empty arrays and zero counts. Compare status, diagnostic witnesses, reasons and message across policies. Check cycle edges and unsupported widths explicitly. |
| Recovery | Corrupt a private plan on fresh declarations for each policy. Check graph, storage, class and replay faults, including wrong sources with equal values. Accept another legal order with repaired lifetimes. After a lost record require the original records and cuts on retry. Raising only capacity after rejection must clear the diagnostic. |

The [C11 driver test](tests/work/driver.c) uses 32-bit indices and parallel
arcs. Validate once and project two different root sets, an empty choice
and the first set again. A blocked last choice or failed stage must
discard all earlier results. The [allocation test](tests/work/allocations.c)
fails each positive allocation across ten nested storage decisions and
checks simultaneous exit claims, empty results and recovery. It uses
GNU linker wrapping in the [portable runner](README.md#graph-and-plan-checks).

**Scheduling.** The [four policies](tests/work/policies.c) share preparation
and publication. Compare the first safe order with public `work_compile`,
stable class grouping and selection. Check the public winner against
exhaustive adjacent neighbours. Grouping may move only [certified regions](tests/work/regions.h)
and must improve strictly. Selection takes the cheaper result, preferring
grouping on an improved tie. Check exact orders, cuts, trials, savings and
committed ranks. Counters never decide a winner. Grouping and selection
are test-only. See the [policy bounds](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-selection.md).

**Fixed layouts.** [Grouping tests](tests/work/grouping.c) compare public
records, indexed records and direct and reverse-indexed runs with the same
enumeration. Replay the indexed batches and decode each compact stream
from its own slices. On rejection require zero partitions, minimum −1 and the
correct offending span. Check irregular gaps and duplicate ordinals.
[Large cases](tests/work/large.c) outside the oracle use explicit
expectations for order, cuts and work counts.

See the [matched results and isolation checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-comparisons.md)
and [scheduling, storage and layout controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-scheduling.md).

## Independent reference

The [work model](../../docs/work-model.md#observations-and-correctness) defines the
observations for one invocation. The test directory contains its independent
oracle. From the repository root, run

```sh
out=$(mktemp -d)
cc -std=c11 -pedantic-errors -Wall -Wextra -Werror \
  vendor/vrx/tests/work/reference.c vendor/vrx/tests/work/cases.c -o "$out/work-reference"
"$out/work-reference"
```

For isolation include [reference.h](tests/work/reference.h) and
[fixtures.h](tests/work/fixtures.h) alongside the two C files.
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

Keep each large `RefAnswers` table alive while inspecting its orders.
[The interpreter](tests/work/reference.c)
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
for example `"$out/work-reference" partial`. The diagnostic identifies the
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
See the [proof, bounds and results](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contraction.md#when-blocks-can-stay-together).
