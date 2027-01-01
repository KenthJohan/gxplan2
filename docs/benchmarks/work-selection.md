# Work class grouping and selection

[Public scheduling policy](../../vendor/vrx/WORK.md#how-a-plan-is-chosen) ·
[Stable order and exchange](work-scheduling.md#scheduling-comparison) ·
[Renderer transfer](../work-equivalence.md#selection-on-native-packets) ·
[Retained checks](work-comparisons.md#ownership-and-checks)

Milestones 19 and 21 tested whether proven properties of an input suffice
to choose an order at fixed storage. The production compiler still uses
one exchange. The [comparison driver](../../vendor/vrx/tests/work/policies.c)
keeps the other policies private. The proofs below describe the conditions
on a trial. The tables report the measurements at the indicated revisions.

## Scalable work scheduling

**Milestone 19.** Verified 2027-01-01 at `429fd35` against `7ab88cb`. The controls
start at the same first safe order with the same binding, dependencies,
support, class IDs and capacity. A class ID permits batching and supplies
a deterministic sort key. It grants no permission to move an operation.

**Bound.** For unit steps and positive capacity `C`, a class with `m`
members needs at least `ceil(m / C)` batches. Each batch serves only one
class. Sum over classes, including zero for empty work. If every
permutation is legal and no break intervenes, sorting by class attains
the sum. The [prefix rule](../../vendor/vrx/WORK.md#fixed-order-grouping) fills all but possibly
the last batch of each class. More generally, in a feasible partition
with `b` batches of a class, its unused slots total `b C − m`. Equality
holds exactly when this is less than `C` for every class. A strict
A → B → A chain needs three batches at capacity two despite the lower
bound of two.

**Independent regions.** Keep membership and region order fixed. At
fixed binding, individually legal permutations within disjoint contiguous
regions preserve [semantic order and storage](../work-model.md#storage-and-lifetimes)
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
orders, including the [separate replacement](../work-model.md#two-reads-across-a-replacement)
with an internal producer edge. Given the fixed pieces, forced gaps make
the costs additive. The sum of the movable pieces' bounds and the fixed
pieces' prefix costs is optimal under those restrictions.

**Decision rule.** On each admitted piece, [stably order entries](../../vendor/vrx/tests/work/classes.h) by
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
The [admission check](../../vendor/vrx/tests/work/regions.h) requires the latter guarantee.

## Scaling comparison

**Decision (19).** The results justified testing [stable class grouping](#scalable-work-scheduling)
on independently certified unordered renderer intervals of unit inputs.
The [subsequent renderer checks](../work-equivalence.md#selection-on-native-packets)
kept reordering private. Rendering must prove that compatibility is an equality class,
that capacity counts the same units and that no outside batch can join.
These results establish neither a native preparation cost nor a frame
time benefit.

**Small cases.** The [compiler tests](../../vendor/vrx/tests/work/compiler.c) check each
policy against the same [independent reference](../../vendor/vrx/WORK.md#independent-reference).
Enumerate every ordering of equality classes through five live steps by
using every word whose distinct keys are exactly `0..k−1`. Larger keys
can be ranked without changing equality or order. Try capacities one
through the word length, plus empty work once. Each step reads a shared
import and emits an event. Up to four steps also write named outputs.
Check the full decoded trace, locations, lifetimes, dependencies, cuts
and predicted savings against exhaustive orders and partitions.

The [combined table](#selection-comparison) gives these original, exchange,
grouped and global costs alongside the later selection results. The A B A
cases include strict order and capacity one. The interaction cases include
shared storage. See the [original report](../data/vrx-20/before-work.log)
for separate group totals.

Grouping attained every free minimum, improving 1,150 inputs and
keeping all 1,902 ties. On the original inputs it improved only one,
versus 154 for one exchange. A break before the second of two equal
steps is already a miss. The policy fixes both pieces while reversing
the steps moves the break outside. The three policies agreed on all
4,866 original rejections and 24 further unsafe bindings. Each detected
all 16 original plan faults.

The oracle confirmed all five [A B A B costs](#scalable-work-scheduling) and both middle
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
classifies once per step. [Admission](../../vendor/vrx/tests/work/regions.h) reuses the pending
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
and the potentially exponential [first safe order search](../../vendor/vrx/WORK.md#how-a-plan-is-chosen)
precede all three policies and have no such guarantee.

**Scaling control.** The [C11 test](../../vendor/vrx/tests/work/large.c) ran three
policies in Milestone 19 on one unordered interval of unit events at capacity two.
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
The [current finalizer](scheduling-state.md#work-and-storage)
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

The [direct C11 checks](../../vendor/vrx/WORK.md#build-and-test) and isolated builds with
`CC=gcc` (15.3) and `CC=clang-19` (19.1) produced identical output.
The compiler comparison also matched with Clang address and undefined
behavior sanitizers. LeakSanitizer required running the same binary
outside process tracing. No rendering SDK, GPU execution or timings.

## Selection without hints

**Private comparison (21).** Minimize batches at fixed declarations,
entry values, binding and executor. Keep the first safe order on ties.
When both alternatives improve it equally prefer stable class grouping.
One exchange retains its own leftmost tie break. The [three decisions](../work-model.md#three-separate-decisions)
have different owners and lifetimes. No fact survives a new compilation.

| Decision | Established by | Valid until | Check or reuse cost |
|---|---|---|---|
| Semantic legality of the starting order | Work resolves reads and roots, projects live arcs including explicit bridges, binds possible writes and proves inclusive lifetimes. | Moving a step invalidates positions and lifetimes. Changing roots, accesses or binding requires new preparation. | Reuse the [first safe order](../../vendor/vrx/WORK.md#how-a-plan-is-chosen). Storage search can be exponential. No repeat search. |
| Executor support for every path | The profile supplies binding support, operation support, equality classes, capacity and snapshot carry. Work checks indivisible spans and required gaps. | Classes follow ranks across moves at this profile. Counts and cuts belong to an order. | One classifier call per live step and one initial record scan. Reuse the score and class array. Emit the selected partition once. |
| Keep the order | Work has fewer than two steps, capacity one, or a score equal to the capacity lower bound. | For this profile and live set. Each live step has at least one record. | Test the weaker step-count bound in constant time after support, including empty work at zero capacity. Accumulate exact record counts during admission. |
| Group by class | Work proves [independent regions](#scalable-work-scheduling) from existing edges, breaks, widths and neighbours of each destination in the sorted source table. Class keys alone grant no permission. | Preserve region membership and order, binding and boundary owners. A certificate covering the whole order proves the global class bound. | One visit per step, at most one per incoming arc and destination. In a free unit region nondecreasing classes or fewer than three members already attain the bound. Otherwise use the stable merge. |
| Try one exchange | Work checks the reversed pair against semantic arcs, then checks the trial's concrete lifetimes, including possible clobbers. | Only that pair in the original order at this binding. | [At most n−1 trials](work-scheduling.md#scheduling-comparison), each potentially revisiting all records, operands, sources and co-located pairs. Restore winning lifetimes. |

The [test selector](../../vendor/vrx/tests/work/policies.c) accepts a whole free interval's
minimum without running exchange. Any feasible score of `ceil(records / capacity)`
also proves optimality. On mixed inputs a break owner can move
in an exchange. Compare the certified pieces' combined score with one
exchange **from the same starting order**. Never add their savings.
Keep improving pieces in two temporary runs. Only the winning grouped
order is copied to the compiler, including unchanged gaps. Release the
block before allocating batches. Exhaustion aborts the compilation.
The selector owns the score and request size. Counters report the
grouping gain even on a loss and count only ranks installed on a win.
See the [control results](#selection-comparison) and [current costs](scheduling-state.md#work-and-storage).

**Public hint decision.** The [comparison](#selection-comparison) supports
using the existing declarations for batch count at fixed binding and
executor. No caller estimate is needed. Estimates cannot authorize moves,
prove storage safe or bypass validation.

Work cannot infer native reordering permission from a batch key,
price binding changes or predict future reuse. Rendering must prove
[independent ordering and batching permissions](../../vendor/vrx/README.md#ordering-and-reference-execution),
stable boundaries, class equivalence and capacity units for each native
interval. Recheck those facts when the packets, permissions, bindings or
limits change. The [private renderer comparison](../../vendor/vrx/README.md#tests) uses
the same closed-interval decision and stable merge on packet references.
Each caller supplies a typed comparison whose equality means exactly
that two admitted units can occupy the same batch, subject to capacity.
Work compares class IDs through ranks. VRX compares [native bindings](../../vendor/vrx/src/rendering/compiler/class.h)
through packet references. Neither algorithm inspects the other's layout.
The [prefix scan](../../vendor/vrx/WORK.md#fixed-order-grouping) compares a candidate with
the head of the open batch only if it can fit. Class equality must be
transitive. The merge comparison counter excludes these checks.
See the [transfer results and costs](../work-equivalence.md#selection-on-native-packets).

Work could count distinct classes exactly during the merge. A count alone
cannot distinguish A A B from A B A. [Sequence density](../../vendor/vrx/src/rendering/compiler/sort.c)
permits direct indexing for unique sequence IDs, whereas class IDs can
repeat or span `size_t`. The rank merge needs neither a key-range allocation
nor a definition lookup. No new caller data enters selection.

## Selection comparison

**Milestone 21.** Verified 2027-01-01 at `36389eb` against `38b6afb`.
The four runs per input used independent mutable declarations with the
same names, values, binding and executor. [Milestone 22](work-comparisons.md)
shares one translation per case except when testing mutations. The three
controls run separately. The [selector](#selection-without-hints) sees only
the compiler state. Each successful path classifies every live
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

Batch sums include declaration permutations. The [test log](../data/vrx-21/work.log)
also records dispatch separately from wins. The selector skipped both
searches on 1,130 original inputs, tried exchange alone on 1,014 and
merged on one. Summing record counts during admission [removed 175 searches](../data/vrx-21/links.txt)
over the step-count bound alone. On free words it skipped 770 searches
and tried 2,282 merges. All 3,052 attained the class bound without exchange.
All four paths matched the 4,866 original rejections and 24 further unsafe
bindings, including diagnostic details and empty plans. Each detected
all 16 original plan faults.

**Limits of the rules.** At capacity two a [single break on two equal steps](work-scheduling.md#scheduling-comparison)
already defeats unconditional grouping. Conversely, A B C A needs four
batches after any one exchange and three after grouping. With at most
three free units any separated repeat can join in one exchange. A B A
also shows why a cost tie need not preserve order across policies.
Selection chooses A A B and exchange chooses B A A. The [three-step,
two-break miss](work-scheduling.md#scheduling-comparison) remains.

The [mixed controls](../../vendor/vrx/tests/work/large.c) have unit records, two sparse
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
The [current selector](scheduling-state.md#order-and-cut-traces)
keeps it intact and restores the winner's lifetimes before emission.

**Work and memory.** From the first safe order through batch emission,
including selection, the [unit family](#scaling-comparison) takes
**O(n log n)**. The five linear visits per step cover initial support and
score, admission, scoring the sorted candidate, lifetime refresh and
emission. The standalone grouping control also scores the original piece.
The [full series](../data/vrx-21/work.log) checks exact orders,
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
and [exchange cost](work-scheduling.md#scheduling-comparison). The table records Milestone 21's
scan counts. These bounds exclude preparation of the first
safe order. There is no general subquadratic or frame-time claim.

## Isolation and reproduction

On Ryzen 7 7800X3D, x86-64 Linux
7.3.0-27, [matched links](../data/vrx-21/links.txt) used C11
`-O2 -g` without LTO. Counts include all C and header lines in each Work
directory. The public header is unchanged.

| Work area | Lines / bytes before → after | GCC 15.3 executable .text B | Clang 19.1 executable .text B |
|---|---:|---:|---:|
| Production sources and consumer link | 1,063 / 34,292 → 1,067 / 34,402 | 14,113 → 14,032 | 14,555 → 14,589 |
| Test sources and comparison link | 4,694 / 158,095 → 4,825 / 164,440 | 83,344 → 86,672 | 116,503 → 118,279 |

The [link check](../../benchmarks/vrx/cpu/selection.sh) inspects disassembly
including inlined sources. No selector, class merge or test counters
entered either consumer. All 19,439 public calls matched byte for byte
including plans, diagnostics and allocation reports. The [19,437 common calls](../data/vrx-20/plans.log.gz)
also matched the previous log. The two additional calls are in the
[link report](../data/vrx-21/links.txt). At 10,000 the public
compiler still made five positive requests and retained 639,976 B.

For the original scaling control use the [C11 export procedure](work-scheduling.md#reproduction)
at `429fd35`. For the Milestone 21 results run from the repository
root at `36389eb` with Git history available for the `38b6afb` control.
The [direct and isolated checks](../../vendor/vrx/WORK.md#build-and-test)
with GCC and Clang matched the archive. Use GNU binutils and SDL headers
for the allocation probe. The isolated suite needs no SDK.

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
