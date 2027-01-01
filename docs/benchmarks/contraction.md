# Graph contraction and incremental updates

9B.3 on `work-model`, verified 2026-12-31 following `af5e7b0`.
[Contract](../work-equivalence.md#contiguity-and-view-edits) ·
[Evidence](../data/vrx-9b3/) · [Parent review](grouping-review.md#contiguity)

The Flecs overlay admits a one-pass order at the **same work IDs**.
It extends the generated vertices' lifetime by one logical step.
The two overwrite controls cannot keep the renders together. Across
1,368 edits the two maintained views matched 2,736 fresh derivations.
Changing a view alone could invalidate the result with zero element writes.
These are feasibility and correctness results. No timings were taken.

## When blocks can stay together

Fix the live operations, a partition and **all** precedence constraints
for one resolved storage choice. Start with a DAG. In any contiguous
execution the first occurrence of each block gives a total order of
blocks. Each edge crossing a block boundary points forward in it, so
the quotient must be acyclic. Conversely, restrict any topological order
of the original graph to each block. Concatenate those subsequences in
a topological order of the quotient. Internal edges hold by restriction,
crossing edges by concatenation. This proves both directions and gives
a witness. Clearing the diagonal before checking the input DAG could
hide a cycle entirely inside a block.

The test asks about **all blocks together**. With edges 0 → 1 and 2 → 3,
either {0,3} or {1,2} can stay together with the other vertices left
as singletons. Group both pairs and one edge demands each block first.
No individual vertex path leaves a block and comes back. A local path
test would miss the conflict.

Apply this argument separately to each admissible storage direction.
The [two writers](../work-model.md#two-writers-sharing-one-location)
show why there need not be a single DAG for all safe orders. Work's
public semantic dependencies exclude temporary storage choices. VRX
requires a direction proved by its [existing rules](../../vendor/vrx/README.md#dependencies-and-liveness).
In either case, check contiguity after protecting the old readers.
Batch permissions and mandatory cuts still apply to the expansion.

### Three independent checks

The [generator](../../vendor/vrx/tests/work/partitions.c) enumerates every
subset of forward pairs in one fixed numbering. At each vertex it joins
an existing block or starts the next unused block. This names each
partition once. Multiply `2^(n(n−1)/2)` graphs by the Bell number of
partitions. Every DAG has a topological numbering. The counts cover
forward numberings only and give no estimate of workload frequency.

| Vertices | Graphs | Partitions per graph | Pairs | Feasible pairs | Topological orders | Contiguous orders |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 1 | 1 | 1 | 1 | 1 |
| 2 | 2 | 2 | 4 | 4 | 6 | 6 |
| 3 | 8 | 5 | 40 | 38 | 105 | 84 |
| 4 | 64 | 15 | 960 | 786 | 4,725 | 2,520 |
| 5 | 1,024 | 52 | 53,248 | 33,742 | 507,780 | 156,240 |
| **Total** | | | **54,253** | **34,571** | **512,617** | **158,851** |

Orders count once per graph and partition. The [C11 checks](../../vendor/vrx/tests/work/blocks.c)
agreed on every pair in the [export](../data/vrx-9b3/final-work.log.gz).

| Method | Independent decision and work |
|---|---|
| Permutations | Try all 6,413,049 permutations across pairs, including illegal ones. Compare endpoint positions for every required edge. For each block test span length against cardinality. No quotient enters this search. |
| Sparse | Index outgoing edges. Bucket one topological order by source block. Skip internal edges and mark each destination once per source. Sort the quotient by incoming counts, expand and check the permutation, edges and spans. Linear work and storage in vertices plus edges for a given partition. |
| Boolean | Build dense adjacency A and one-hot membership P. Compute A P then Pᵀ (A P) using AND and OR. Clear the diagonal. Compare every entry with the sparse result. Close positive-length reachability and reject a nonzero diagonal. For k blocks the loops take order n²k + nk² + k³, with quadratic storage. |

The sparse walk reduced 191,397 crossing edges to 141,445 distinct
block pairs across the sweep. The count excludes internal edges.
Both representations use bounded test arrays. The structural counts
give no throughput comparison and assume the live projection is available.

## Renderer counterexamples

The [fixture](../../vendor/vrx/tests/models/adjacency.c) asks for one
block containing the live renders, with each copy or dispatch separate.
It models [both Flecs roots](../../examples/flecs_render_graph/src/graph.c)
with small mesh imports and the original arrow capacity. In a separate
[check of the example itself](../data/vrx-9b3/example-roots.log), both
roots matched the fixture's order, pass count, dependency reasons, stage
masks and lifetime endpoints. The chain and overwrite cases use the [same plan definitions](../../vendor/vrx/tests/support/image_plans.h)
as the offscreen tests. For each choice, take VRX's live pairs including
storage hazards. Check the expected IDs, combined reasons and stage
masks. Rank by work ID so the first legal permutation is exactly the
smallest-ready-ID schedule. Compare the three methods and pass each
successful expansion through the [physical planner](../../vendor/vrx/src/rendering/compiler/execution.c)
on a separate step list. No plan is mutated.

| Choice | Current order | Legal orders / contiguous | Contiguous witness | Physical passes, current → witness |
|---|---|---:|---|---|
| Scene | 2 | 1 / 1 | 2 | 1 → 1 |
| Overlay | 2 3 1 | 2 / 1 | 3 2 1 | 2 → 1 |
| Observable scene | 2 3 1 | 2 / 1 | 3 2 1 | 2 → 2 |
| Explicit bridge through dead load | 2 3 1 | 1 / 0 | None | 2 |
| Data only into dead load | 2 3 1 | 2 / 1 | 3 2 1 | 2 → 1 |
| Clear and two loads | 32 20 4 | 1 / 1 | 32 20 4 | 1 → 1 |
| Red clear alone | 17 | 1 / 1 | 17 | 1 → 1 |
| Empty root | Empty | 1 / 1 | Empty | 0 → 0 |
| Vertex replacement by copy or dispatch | 8 1 12 | 1 / 0 each | None | 2 |
| Matrix replacement by copy or dispatch | 11 9 4 8 1 12 | 1 / 0 each | None | 2 |

**Culling.** The adjacent chain preserves 32 → 4 across culled 17.
That pair also carries write-after-write and the load chain already
orders the ends. Testing only the order would miss a lost reason.
In the distinguishing control, dead 4 reads the scene and has explicit
4 → 3. Adding explicit 2 → 4 forces 2 → 3 through it. Without that
first explicit edge the omitted read supplies no order. The live IDs
and current schedule are identical either way.

**Storage.** In both replacement cases 8 → 1 protects a read at the
old address. The vertex case needs 1 → 12 because the second draw reads
the new vertices. The matrix case needs it by **explicit order alone**.
The second draw never reads those matrices. Deleting either side of
the intervening path separately produced eight false positives across
the four controls. Dropping the explicit bridge yielded a ninth.
Each false witness reversed the omitted edge. Checking just the vertex
case would let a scheduler ignore pure order constraints on the second
draw. Checking just the matrix case would miss the transfer or compute
write needed by a vertex fetch.

**Physical passes and synchronization.** Only an immediate load of the
preceding stored color with neither group observable may continue here.
The clear and loads retain separate ordering, validation and indexed
boundaries. An order-only edge has zero stage masks. In both overlay
orders, generation must make writes available for vertex input. The plan
scope for 3 → 1 includes compute on the source and input plus attachment
on the destination, since it conservatively includes all reader stages.
The [log](../data/vrx-9b3/models.log) prints decimal reason bits and
hexadecimal source and destination masks per pair. A merged pass has
no in-pass barrier facility. Any required compute dependency must be
satisfied before rendering. These scopes do not count emitted barriers.

**Lifetimes.** Recompute the scene's whole-version intervals from each
order's actual accesses and selected exit. The current bounds matched
public inspection. Entry is 0 and exit is 4 for the overlay.

| Source | Current 2 3 1 | Candidate 3 2 1 |
|---|---|---|
| Mesh vertices and indices | [0,1] | [0,2] |
| Body records | [0,2] | [0,2] |
| Motion | [0,2] | [0,1] |
| Arrow vertices | [2,3] | [1,3] |
| Scene color | [1,3] | [2,3] |
| Overlay color | [3,4] | [3,4] |

The [arrows](../../support/rendering/shaders/arrow_layout.h) occupy up to
512 × 9 × 20 = 92,160 B in an application
buffer. An extra step of overlap does not imply a larger allocation.
[Transient slots](../../vendor/vrx/README.md#transient-ownership-and-pooling)
would additionally round to pass boundaries. Pins, fence retirement and
native synchronization need independent checks on any changed schedule.

## Ordered views after edits

For each camera the query selects a **multiset of draw occurrences**,
orders them inside fixed intervals and marks the start of each maximal
compatible run. A key can occur in several runs. Removing B from strict
A B A can join the A runs. Moving B by material can do so in opaque
order, but a depth and state tie still preserves sequence. Runs share
geometry, pipeline, material, layout and one typed array. Each member
keeps its own selection. The two A ranges [0,3) and [5,8) never select
the gap. Two distinct sequences also read [0,3) identically.

The [maintained lists](../../vendor/vrx/tests/models/views.c) start empty.
Each publication changes one destination. Use its changed run to retract
every prior occurrence of that slot. Resolve the new handle in the
published revision and insert each visible occurrence in order. Only
inserted rows and immediate successors can acquire a different
predecessor, so only those run starts need repair. The other rows
retain their relative order. This invariant requires a complete change
set and fixed interval boundaries. A skipped revision needs accumulated
changes or a rebuild.

The [full derivation](../../vendor/vrx/tests/models/rebuild.c) reads
the original application slots, draw requests and bindings from scratch.
It visits each interval, selects visible inputs, performs stable passes
from sequence through the more significant keys, then finds runs by
array index and original descriptions. It shares no insertion comparator,
run test, changed list or cached members. The [observation](../work-equivalence.md#contiguity-and-view-edits)
includes every ordinal, address, local ID, payload token, state and
source. Both use the declared interval policies. The unordered comparison
chooses stable pipeline and material order. No draw count is inferred.

The deterministic stream covers 70 slots spanning two element pages,
two cameras and two arrays per camera. It exercises strict, front,
back, opaque and unordered phases, an opaque interval cut and an
isolated effect. After the small cases it fills all slots, sweeps
materials and both kinds of reuse, mixes 1,024 edits from seed 73 and
drains both lists. Two readers retain the full earlier snapshot through
210 changes. The [results](../data/vrx-9b3/models.log) cover **264
insertions, 264 removals, 297 material edits and 543 replacements**.
Of those replacements, 273 deliberately change only the entity and
slot generation and two explicitly switch between equal-valued arrays.
The other 268 use generated requests. A material edit keeps its handle.

| Camera | Runs checked | Ordered members | Instance records | Retracted / inserted | Rows shifted |
|---|---:|---:|---:|---:|---:|
| 0 | 50,607 | 68,874 | 153,569 | 1,029 / 1,029 | 55,326 |
| 1 | 55,722 | 81,364 | 174,046 | 1,170 / 1,170 | 71,353 |

Counts sum the state after each edit or the work performed by that
edit. The reference checked all 2,736 view results. Thirty mutations
failed comparison, including stale identity with unchanged bytes, an
entire old array selection at equal values, reversed ties, repeated or
missing occurrences, a local ID reset and a lost cut. Separately, with
**zero description writes**, hiding one occurrence or moving an alpha
draw ahead of a depth tie invalidated camera 0 alone. Updating that
camera's affected slot restored agreement. These controls sit outside
the edit totals. Rebuilding visibility, projection and bindings for real
frames remains the [renderer contract](../../vendor/vrx/README.md#persistent-render-descriptions).

## Which comparisons warrant timing

- **Pass adjacency warrants the scheduled comparison.** Only the overlay
  among the original cases changes the physical pass count. Keep both
  roots, the chain, the observable case and both overwrite reasons.
  Compare schedules with merging off and on at fixed IDs. Any saving
  must survive actual barriers, longer overlap, frame tails and
  [complete output checks](../../TODO.md#pass-adjacency). Defer a general
  quotient representation absent a demonstrated planning bottleneck.
- **Keep the Flecs cost study independent.** The flat lists inserted
  2,199 members but shifted 126,679, sometimes moving a row twice in an
  edit. Retraction and insertion also search linearly. Contrast with
  150,238 members checked across full results. A shifted row and an
  extracted member cost different amounts. These counts give no speed
  threshold. First [isolate extraction and publication](../../TODO.md#flecs-extraction-and-revision-costs)
  at fixed grouping. Only time maintained order separately if per-view
  ordering is material and changes stay sparse after camera updates.
  Include actual movement, traversal and retained readers against full
  ordered rebuilding at equal selections. Defer timing this flat list
  as a general replacement.

## Reproduction and verification

Run from the root on x86-64 Linux. The models use only CPU code.
GCC 15.3 and Clang 19.1 passed the standalone C11 comparison. The VRX
tests use GNU C11 with warnings as errors. The offscreen and equivalence
checks also used SDL 3.5. The host CPU was a Ryzen 7 7800X3D. No GPU
performance or device-specific comparison is inferred.

```sh
bake rebuild vendor/vrx
sh vendor/vrx/tests/work/run.sh
CC=clang-19 sh vendor/vrx/tests/work/run.sh
bash vendor/vrx/tests/run.sh --models
bash vendor/vrx/tests/run.sh --equivalence
bash vendor/vrx/tests/run.sh --offscreen
```

- The [clean export procedure](../../vendor/vrx/WORK.md#build-and-test)
  gave identical source and archive output, including 7,011 compiler
  comparisons. [Work log](../data/vrx-9b3/final-work.log.gz) and
  [model output](../data/vrx-9b3/models.log) agree with the
  [instrumented executables](../data/vrx-9b3/sanitized.log). For the
  three model binaries use the same source lists in the two runners
  with `-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer`.
- [Equivalence](../data/vrx-9b3/equivalence.log.gz) reproduced 240 legal
  streams, 88 rejections and 180 faults for production and 330, 88 and
  216 for the private grouping variant. The [element test](../data/vrx-9b3/elements.log)
  passed using the runner's SDL test-device build for `tests/elements.c`.
  [Offscreen tests](../data/vrx-9b3/images.log.gz) passed with merged
  and separate passes on SDL GPU and Vulkan. They exercise the original
  schedules. No candidate schedule or maintained list went to a GPU.
- To repeat the extra example check, compile its `graph.c` with the portable
  VRX sources, SDL headers and `-I"$HOME/bake3/include/flecs"`. The
  [first include path](../data/vrx-9b3/roots.log) stopped one directory
  too early. Use `-ffunction-sections -Wl,--gc-sections` to link just
  setup. Pass `scene_plan` a zeroed `Scene` with mesh vertex and index
  byte sizes 476 and 102 and vertex stride 28 from [scene setup](../../examples/flecs_render_graph/src/main.c).
  Acquire choices 0 and 1 and compare `schedule->graph`, `pass_count`
  and `sync` with the first two current orders in the model log.
- [Exit codes](../data/vrx-9b3/status.txt) include the initial sandbox
  failures for [Bake installation](../data/vrx-9b3/isolated.log.gz),
  [SDL video](../data/vrx-9b3/offscreen.log) and
  [leak inspection](../data/vrx-9b3/instrumented.log). The
  [package build](../data/vrx-9b3/bake.log.gz), offscreen tests and
  the same sanitized binaries all passed with host access. Changed C
  files passed formatting checks and both runners passed shell syntax
  checks. The [dependency diagram](../architecture.md#repository-dependencies)
  rendered with Mermaid 11.17.2.
- Production sources and public headers match `cc82332`. The
  [early grouping controls](grouping.md#permanent-controls), variant
  and evidence remain unchanged. The [parent review](grouping-review.md#verification)
  records subsequent shared checks. Both timing studies remain separate.
