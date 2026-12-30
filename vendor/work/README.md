# Work reference

The [work model](../../docs/work-model.md) defines a finite invocation. This
directory contains only its test oracle. From the repository root, run

```sh
cc -std=c11 -pedantic-errors -Wall -Wextra -Werror vendor/work/tests/reference.c vendor/work/tests/cases.c -o /tmp/work-reference
/tmp/work-reference
```

The two C files and [reference.h](tests/reference.h) suffice in isolation.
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

Use static storage for `RefAnswers`. [The interpreter](tests/reference.c)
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

The [cases](tests/cases.c) encode the [eleven hand-derived answers](../../docs/work-model.md#checks-for-an-independent-reference)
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
