# Work model

**Specification for one finite invocation.** Given input values, what may a compiler
change while preserving every required observation? Start with immutable values.
Check which ones must coexist before reusing storage.

For example, one operation records the old value of a counter and another records
its replacement. The replacement can be computed early if the old value survives.
A final counter of 9 tells us nothing about what the first reader saw.
[The overwrite case](#two-reads-across-a-replacement) gives the complete answer.

This is the contract for the [Work module](../vendor/vrx/WORK.md). It defines testable results
independently of any implementation. The [worked cases](#worked-cases) need only
small integers, arrays and event lists. The [expected counts](#checks-for-an-independent-reference)
give a starting point for checking an independent implementation.

## Program

The compiler takes a program, its entry values, allowed storage assignments
and execution capabilities. A plan chooses a live order, a storage assignment
and a partition into batches. Execution returns the requested values and
emits the declared effects as events.

Names are stable and unique within each kind. References can point forward.
Declaration order, numeric name order and the order in which workers record
or finish supply no execution constraints.

| Input | Meaning |
|---|---|
| Version | A name and a finite extent of cells `[0,n)`. An import supplies an entry value for every cell. A produced version has writes and may name one parent of equal extent for unchanged cells. |
| Operation | A name, a fixed function and immutable parameters, an ordered list of input records, write declarations and a fixed list of observable event kinds. |
| Input record | Its position within the operation, any declared labels and constants, and an ordered list of reads. Each read selects a version and a region. Repeated records and reads count separately. |
| Write | A produced version, the region `W` that may be changed and the subset `G` guaranteed to receive a defined value. An ordinary assignment has `G = W`. |
| Output | A named request for a version and region at exit. Several requests may select the same source. |
| Order | Explicit pairs of operations that must run in that order if retained, including order implied by chains of such pairs. |
| Boundaries | An operation may require a batch break immediately before or after it and may permit cuts at specified gaps in its input list. The default allows joining adjacent operations and forbids internal cuts. |

A cell holds one value with exact equality. Regions are sets of cells within
an extent, written as unions of half-open intervals. A read visits cells in
increasing index order. Ordinals and indices start at zero.
Use separate read slots to express repetition or a different order. For an
operation without inputs use one empty record, so even a constant or an event
with no payload has one occurrence.

An operation snapshots all its reads, then computes the values for each `G` and
the payloads of its events, commits its writes and emits its events in list
order. It runs as a single logical step. Functions are total and deterministic
on admitted inputs. A possible write outside `G` can destroy a value, but its
result cannot be consumed. No other state changes or observations are implicit.

Events are append-only. Declare order when two events must have a particular
relative order. If the program allows either order, both event lists are
valid even if a particular binding permits only one.
To communicate state to a later step, produce a value and give it a reader.
Clocks, failures, hidden reads and interleaving within a step are outside this
model. A caller must first express relevant behavior through the inputs,
operations, outputs and events.

## Which value does a read select?

Resolve each requested cell `(v,i)` separately. The **source** is the defining
version and index, together with the import or operation that supplied it.
The **value** is the content at that source. Equal values can have different
sources. Neither the last writer to an address nor the largest name selects a
version.

| Condition at cell `i` of `v` | Resolution |
|---|---|
| Imported | The entry cell `(v,i)` |
| Covered by a guaranteed write | The cell `(v,i)` defined by that writer |
| Covered only by a possible write | Undefined, even with a parent |
| Outside every possible write | Resolve `(parent(v),i)` if present, otherwise undefined |

A parent supplies gaps without executing a copy. No whole-parent read is
implied. To conditionally replace a value while keeping a defined result, read
the old value explicitly and guarantee the selected old or new value on every
path. Merely promising that the operation *might* write leaves both the content
and its origin uncertain.

**Validate before selecting work.** Check names, references, bounds, record
positions, cut positions, function inputs and results, `G ⊆ W` and acyclic
parent links. Writes to imports and intersecting write regions `W` within one
version are invalid, even with an explicit order. Use successive versions for
replacement. Resolve every declared read and output, including reads of unused
operations. Reject any undefined selection. Unrequested gaps may remain
undefined.

## What must run?

For each cell selected by a read, add a pair to the data relation `D` from
its defining operation to the reader. Skip entry cells. One read may depend
on several writers. Repeated pairs count once for ordering, even though
every read occurrence remains observable.

Let `O` contain the explicit order pairs. Reject cycles, including self edges,
in the full union of `D` and `O` before removing anything. To read and replace
one cell in a single step, select the old version for the input and define
a different version for the result.

1. Start the live set `L` with every operation that emits an event and every
   writer supplying a requested output cell.
2. Take the least set closed under predecessors in `D`. Retaining an operation
   retains all its input records, reads, possible writes and events. Imports
   need no operation.
3. A logical order is any permutation of `L` respecting the following pairs.
   Here `O+` means reachability by one or more explicit order edges.

```text
required pairs = (D ∪ O+) ∩ (L × L)
```

Only explicit order survives a path through removed work. A data edge to an
unused reader imposes no duty to execute that reader or to preserve its place.
Keep both reasons when a pair belongs to both relations. Storage conflicts are
checked on the surviving accesses. They never bring a producer back to life.

This rule keeps every input of a retained step available by construction.
Conversely, an omitted step has no event and supplies no output or live read.
Restricting explicit order *after* taking its closure preserves every promise
between survivors. An empty set of live operations has one order, the empty
sequence. An output can still select an import.

## Observations and correctness

Evaluate a logical order with immutable source cells. The resulting **trace**
contains the ordered steps and exit observations below. These are obligations
for checking a plan. An implementation need not materialize a trace.

| At | What must be recoverable |
|---|---|
| Each live step | Original operation, parameters and write declarations, record boundaries, every original ordinal and declared label, constants and multiplicity |
| Each read | Operation, record ordinal, read slot, requested version and region, then the actual source and value for each selected cell |
| Each event | Operation and event ordinal, kind and payload, in emitted order |
| Exit | For each output name, the requested version and region, resolved sources and values |

Match simultaneous writes by declaration (version, `W` and `G`), preserving
multiplicity and each declaration's guaranteed results. Their listing order
has no meaning. Match outputs by name. Records, read slots and events retain
their specified order.

For example, two records can choose the same cell. The observer still sees two
occurrences. A domain can expose a logical owner, offset or local index as a
label. A storage location, temporary index or batch number has no such meaning
unless explicitly included in the program.

A correct plan admits at least one execution. Every execution it permits
must expand to one of these traces, perform the specified functions within
their write regions, meet the declared boundaries and keep storage valid.
A transformation offered for a family of inputs must satisfy this for every
admitted input. It can select one legal order among many. Two implementations
need not choose the same order.

**Why this suffices.** In any logical order the entry sources agree. At each
step the defining cells of its inputs are already available. If the selections
and values agree, determinism gives the same guaranteed results and events.
Induction covers every step and then the exit reads. Conversely, testing only
the final values loses evidence about which inputs were selected and which
effects occurred. The trace deliberately preserves more than a calculation
that exposes only its final answer.

## Storage and lifetimes

A **binding** assigns each needed entry cell and each cell in a live write's
`W` to one location, an allocation name and offset. A read of an inherited
cell uses the location of its resolved source. Each source stays in one place.
Distinct locations are independent. If the caller fixes a binding, changing
it requires permission. Otherwise placement is a choice to check with the
order. There are no implicit moves, saved copies or recomputations.

For an order of length `n`, use the following instants. All reads of step
`i` precede all its writes, including when both use one location.

```text
0 < r1 < w1 < r2 < w2 < ... < rn < wn < X
entry                                 exit
```

| Cell | Inclusive lifetime |
|---|---|
| Used import | From `0` to its last live read, or to `X` if requested at exit |
| Guaranteed definition at step `i` | From `wi` through the last read of that source, including exit. End at `wi` if unread. |
| Possible write without a guarantee | The single instant `[wi,wi]` as a potential clobber |
| Unused import or omitted write | None |

Take the last use over **all** names that resolve to the source. Split ranges
where endpoints differ. Two distinct cells or clobbers assigned to one
location must have disjoint lifetimes. Two reads of the same source share
its lifetime. Writing two different cells to one location at the same instant
fails even if the values match.

An equivalent check keeps a tag and value at each location. At entry install
each used import. At a read check the location's actual tag against the
required source and compare the value. At a write install the new source and
value or invalidate the tag for a possible clobber. Check exit like a read.
Reject colliding installations at any one instant. The checks agree because
a new installation during an earlier lifetime destroys the tag needed by
a later read, and a disjoint lifetime leaves the tag intact until its last
use. This argument relies on the fixed binding and the absence of implicit
restores.

## Legal transformations

| Change | Obligation |
|---|---|
| Reorder | Choose another logical order. Recheck storage for it. To exchange adjacent steps with separate storage, it suffices that neither must precede the other by any required path. |
| Group | Represent consecutive work together. Recover the exact ordered input records and step boundaries, including all intervening writes and events. Respect required batch breaks. Bringing distant records together first needs a lawful reorder. |
| Split | Cut only at permitted record gaps. The pieces stay consecutive, use the original read snapshot and together commit exactly one step. No other step can observe partial results. |
| Reuse storage | Assign different source cells to one location only with disjoint lifetimes in the chosen order. Recheck every possible write, even if a particular run leaves the location alone. |

### Expanding a batch

For a fixed logical order concatenate its lists of records. A **batch** is
a nonempty consecutive slice of this sequence. A plan partitions the sequence
into batches. All gaps between steps allow cuts. Required breaks on live
steps force cuts at their marked ends. A break on an omitted step vanishes.
To keep two surviving steps apart, declare the break on a survivor. Order
alone does not require separate batches.

Decode a compact batch using its actual shared fields and per-record
selections. Concatenate decoded batches in execution order. Each recovered
record must carry the original operation, ordinal, labels, constants and reads.
Coalesce consecutive pieces of an operation only if its ordinals run exactly
from zero through the original last ordinal, once each, with unchanged
parameters. Check cut positions before discarding them. The recovered steps
must be exactly one legal permutation, with matching observations.

A count or a grouping key cannot reconstruct a lost selection. The original
program gives expected records for comparison. Using it to fill in missing
fields of the candidate would conceal errors. A compact encoding can imply
ordinals through a starting ordinal and length if decoding recovers them
exactly.

### Three separate decisions

```mermaid
flowchart TD
    Program[Program and entry values] --> Order[Live orders and permitted cuts]
    Order --> Safe[Plans preserving the trace and storage lifetimes]
    Binding[Allowed bindings] --> Safe
    Safe --> Feasible[Executable plans]
    Capabilities[Supported operations, batches and limits] --> Feasible
    Feasible --> Choice[Chosen plan]
    Policy[Cost and tie breaks] --> Choice
```

1. **Semantic legality** asks whether the expanded work satisfies the program
   and the chosen storage is safe. Reject invalid declarations before considering
   bindings. A valid program may have no safe order for a particular binding.
2. **Execution capabilities** specify which bindings, batches and splits the
   executor can realize with those semantics. An executor unable to preserve
   the read snapshot across a split cannot use that split.
3. **Optimization policy** ranks feasible plans. Cost, a preferred order and
   deterministic tie breaking cannot supply permission or capability.

For each fixed program, input, binding and capability profile, minimize the
number of batches over **all** safe orders and supported partitions. Count
each batch once, including a batch containing just a fragment. The empty
sequence costs zero. An empty set of feasible plans has **no minimum**.
Report which constraint failed. A correct plan above the minimum is a missed
opportunity under this metric. The minimum need not give the lowest cost
under another policy.

When the caller supplies several bindings, keep the same program, entry
values and capabilities. Charge each binding once per distinct
[location](#storage-and-lifetimes) used by a required source or clobber.
For a budget of at most `k` locations, compare the minima of all
supplied bindings that fit and admit a plan. Keep the lowest count
and a binding, order and cuts attaining it. If no binding qualifies,
the budget has no minimum. A plan above its binding's minimum can
improve without moving any cell. Beating that minimum requires a
different binding.

## Worked cases

These answers use a simple **execution profile**. Each operation has one
record unless stated. A batch supports one class and at most two records.
Within it the executor can perform the steps in sequence and carry an
unfinished step across batches. All listed bindings are expressible. There
are no extra breaks. Spaces separate steps and square brackets mark batches.
Intervals use the instants above. Unmentioned cells have separate locations.
Events shown with a read value carry the actual value read.

### Two reads across a replacement

Import `x0 = 7`. Require `x1` at exit. Declare just one explicit order pair,
`A1` before `A2`. The two observations must stay ordered. Computing the
replacement emits no event.

| Operation | Class | Action |
|---|---|---|
| A1 | A | Read `x0` and emit `seen(7)` |
| B | B | Write `x1 = 9` |
| A2 | A | Read `x1` and emit `seen(9)` |

Both readers are live for their events. B supplies A2 and the output.
The data pair B before A2 and the explicit pair put A2 last, leaving exactly
two logical orders. Both must give events `[seen(7), seen(9)]` and exit
`x1 = 9` from B.

| Order | Lifetime of x0 | Lifetime of x1 | One shared location | Separate locations | Fewest batches in this order |
|---|---|---|---|---|---|
| A1 B A2 | `[0,r1]` | `[w2,X]` | Safe | Safe | `[A1] [B] [A2]` |
| B A1 A2 | `[0,r2]` | `[w1,X]` | Unsafe | Safe | `[B] [A1 A2]` when separate |

With sharing, B at step 1 would replace 7 before A1 reads. The exit value
is still 9. Even setting both values to 9 leaves the wrong source at A1.
With separate locations the second order saves a batch, giving minima of
**three** with sharing and **two** without. Two classes force at least two
batches. A capacity of one raises the separate minimum to three. So does
requiring a break before A2. A policy choosing A1 first can spend three
even when two are feasible.

For `[A1 A2]`, store the common “read and emit seen” action once with
selections `[(A1,0,x0), (A2,0,x1)]`. Expand each tuple into its operation,
record ordinal and read of the selected scalar. Reusing the first selection
for both records gives the right count and the wrong second read.

`B A2 A1` on separate storage gets every value right and reverses the events.
It would become legal if the explicit pair were removed. The word
“replacement” alone confers no order between the readers.

### A dead step between ordered effects

Declare explicit order F before D and D before L. F writes `t = 4` and emits
`open`. D reads `t` and writes `u = t + 1`. L emits `close`. F and L have
class E and D has class U. Initially there is no exit request.

| Selection | Live steps and only legal order | Observations | Lifetimes | Minimum |
|---|---|---|---|---|
| Events alone | F L | `[open, close]`, no reads | `t [w1,w1]`, no `u` | `[F L]` |
| Also request u | F D L | D reads F's 4, same events, exit `u = 5` from D | `t [w1,r2]`, `u [w2,X]` | `[F] [D] [L]` |

In the first row F and L are roots. Following all predecessors of L would
retain D unnecessarily. Deleting D and its incident pairs before deriving
explicit order would admit `L F`, with exactly the same stored value 4 and
the wrong event list. A required break after F would give `[F] [L]`.

F precedes D for **two** reasons. Remove only the explicit F before D pair
in the first row and `L F` also becomes legal, with `t [w2,w2]` and events
`[close, open]`. The read by the omitted D cannot order F before L. In the
second row D still needs F. Here `t` and `u` can even use the same location,
since D reads 4 before replacing it with 5. Also requesting `t` extends it
through exit and makes that binding impossible.

### Partial replacement and disjoint reads

Version `x` has three cells. Version `y` inherits from `x`. Require all of
`y` at exit and use no explicit order. Bind each index of both versions to
the same location at that index.

| Operation | Class | Action |
|---|---|---|
| P | W | Write `x[0,2) = (4,5)` |
| Q | W | Write `x[2] = 6` |
| U | W | Write `y[1,3) = (8,9)` |
| R | A | Read `x[1]` and emit `old(5)` |
| L | A | Read `y[0]` and emit `left(4)` |

Exit reads `(4,8,9)` from P, U, U respectively. Both event steps read P.
L requests `y[0]` but its source is `x[0]`. Q is dead because U covers
index 2 completely. A whole-parent dependency would wrongly keep Q.
P, U, R and L are live. P must precede both readers. U cannot run before P
since P would destroy the exit value at index 1. Of the readers, only R has
to precede U on this binding.

| All safe orders | Events in order | x[0] | x[1] | y[1] and y[2] | Best partition |
|---|---|---|---|---|---|
| P R U L | old, left | `[w1,X]` | `[w1,r2]` | `[w3,X]` | `[P] [R] [U] [L]` |
| P R L U | old, left | `[w1,X]` | `[w1,r2]` | `[w4,X]` | `[P] [R L] [U]` |
| P L R U | left, old | `[w1,X]` | `[w1,r3]` | `[w4,X]` | `[P] [L R] [U]` |

The chain P before R before U forces three batches. L can go on either
side of U. In `P U R L`, R sees 8 instead of 5 despite a correct exit.
With separate locations the same order works, with `x[1] [w1,r3]`,
`y[1]` and `y[2] [w2,X]` and `x[0] [w1,X]`. Then `[P U] [R L]` achieves
the two-class lower bound.

### A possible write

Import `a = 3`. T of class T emits `tick` and may write the sole cell of
`b`, a child of `a`, with no guarantee. R of class R reads `a` into a
separate output `c`. Both steps are live for the event and exit respectively.
There is no explicit order.

* If `b` shares with `a`, only `[R] [T]` works. R reads the imported 3,
  exit sees R's 3 and the only event is `tick`. The lifetimes are
  `a [0,r1]`, `c [w1,X]` and the possible write `[w2,w2]`.
* With separate locations `[T] [R]` works too. The intervals become
  `a [0,r2]`, `c [w2,X]` and the possible write `[w1,w1]`. Both bindings
  need two batches. Ignoring the possible write would also admit this order
  with sharing, where T could destroy the 3.
* Requesting `b` instead of `a` in R is invalid under either binding.
  T need not initialize it. Inheriting 3 there is equally unsound since
  T may have changed it.

### Two writers sharing one location

P and Q of class W write `p = 1` and `q = 2` respectively. A and B of
class E read `p` and `q` respectively and emit the number read. There are
no exit requests or explicit pairs. Both events and both producers are live.

| Only safe orders with sharing | Event list | p | q |
|---|---|---|---|
| P A Q B | `[1,2]` | `[w1,r2]` | `[w3,r4]` |
| Q B P A | `[2,1]` | `[w3,r4]` | `[w1,r2]` |

Whichever writer goes first, its reader must finish before the other write.
This forces four batches. With separate locations `[P Q] [A B]` works in
two, with `p [w1,r3]` and `q [w2,r4]` and events `[1,2]`. With sharing A
would read 2.

**Why a single dependency graph can miss the answer.** The only pairs common
to both safe orders are P before A and Q before B. Any fixed partial order
admitting both therefore also admits the unsafe `P Q A B`. Reuse here
requires a choice between two orders. One can commit to a direction and
then use a graph, or check storage per order. A contract requiring a proven
direction in advance restricts this choice.

**A choice after culling can be illegal as an input edge.** Add a dead
reader D of `p` and explicit D before Q. Both shared orders remain safe.
P before D is data only. Adding explicit P before D forces P first through
the explicit path. Adding explicit Q before P to the original D before Q
instead closes Q → P → D → Q in the full union and invalidates the program.
To force Q first while keeping the dead read and D before Q, require Q
before A. If P ran first, Q would overwrite `p` before A reads it. The symmetric
constraint P before B forces P first. The [compiler checks](../vendor/vrx/WORK.md#compiler-verification)
exercise all these cases.

### Splitting a repeated input

Import `v = (4,8)`. The only operation S has class S and three input records.
Each carries the same logical label 41 and the indicated local index.
S writes their maximum to `m` and emits `max(8)` once. Require `m` at exit.
Allow both internal gaps as cut positions.

| Original ordinal | Local index | Read | Value |
|---|---|---|---|
| 0 | 0 | `v[0]` | 4 |
| 1 | 1 | `v[0]` | 4 |
| 2 | 2 | `v[1]` | 8 |

S is live and the only order is S. Both entry cells live through `[0,r1]`.
The result lives through `[w1,X]`. The only two-batch answers are
`[0] [1 2]` and `[0 1] [2]`. Three singletons work too. Three records
cannot fit in one batch at capacity two. Without split permission this
profile gives no feasible plan. Capacity three permits one batch.

Dropping record 1, replacing it with a second copy of ordinal 0, or
restarting local indices at each cut can all leave `m = 8` and the event
unchanged. Each fails expansion. Emitting one event per fragment fails even
with the correct record list.

## Checks for an independent reference

These are hand counts for the stated profile. Count an order once regardless
of its batch cuts. A partition here identifies both its order and its cuts.
Different compact encodings of the same partition count once.

| Case | Safe orders | Supported partitions | Minimum batches |
|---|---:|---:|---:|
| Replacement, shared | 1 | 1 | 3 |
| Replacement, separate | 2 | 3 | 2 |
| Ordered effects, D omitted | 1 | 2 | 1 |
| Ordered effects, u required | 1 | 1 | 3 |
| Partial replacement, shared | 3 | 5 | 3 |
| Partial replacement, separate | 8 | 22 | 2 |
| Possible write, shared | 1 | 1 | 2 |
| Possible write, separate | 2 | 2 | 2 |
| Two writers, shared | 2 | 2 | 4 |
| Two writers, separate | 6 | 18 | 2 |
| Repeated input | 1 | 3 | 2 |

For the single-record cases each adjacent same-class pair can stay together
or split. No class occurs more than twice in a live order. To check the
larger counts by hand, separate storage removes the reuse constraints.

- In the partial replacement, insert U at any of four positions in either
  `P R L` or `P L R`. For each base order the four positions allow 4, 4, 1
  and 2 partitions respectively. This gives `2 × (4 + 4 + 1 + 2) = 22`.
- With two writers, interleave `P A` and `Q B` without reversing either
  pair. Two orders alternate classes and force every cut. Four put both
  writers first and allow either pair to join, giving `2 + 4 × 4 = 18`.

Use the cases above as hand-derived expectations. Hold names, inputs, binding
and capabilities fixed while permuting declarations and worker assignments.
The set of legal answers must stay the same. Compare a submitted expansion
against that set, including the actual reads and events. Check its cuts even
if the same trace admits another partition. Report a legal but nonminimal
partition separately from a failed observation.

| Perturbation | Expected result |
|---|---|
| Remove all output requests and event declarations from a valid program | No live steps, reads, storage intervals or events. One empty plan with zero batches. |
| Add a cycle of explicit pairs among unused operations, or have each of two unused operations read the other's only definition | Invalid program before selecting roots |
| Request a missing cell, overlap two possible writes within a version, or introduce a parent cycle | Invalid program even when the offending operation would be omitted |
| Force B before A1 in the shared [replacement](#two-reads-across-a-replacement) | Valid program, no safe order for that binding |
| Set the two read values equal and select the wrong source, drop a repeated record or reverse ordered events | Reject the candidate even with identical final values |

These examples establish small expected answers. They do not prescribe a
scheduling algorithm, a storage allocator, an encoding or enumeration bounds.
