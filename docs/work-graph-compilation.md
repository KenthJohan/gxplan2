# One graph compiler in Work

**Authoritative design for [Milestone 23](../TODO-DONE.md#23-work-graph-compilation-consolidation).**
This document defines the ownership, invariants, required removals
and exit conditions. The [closure report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-closure.md)
traces the implemented paths and their cumulative costs. The [current architecture](architecture.md#work-compiler)
describes implemented behavior. Preserve the [Work](../vendor/vrx/WORK.md#plan-and-rejection)
and [renderer](../vendor/vrx/README.md#dependencies-and-liveness) contracts.

Start with the shared rules, the assigned [migration step](#migration-order)
and its [verification](#evidence-and-stopping-rule). Implement directly.
If evidence contradicts an ownership rule, record the smallest
counterexample and resolve the conflict here before changing direction.
Keep the affected step open in the meantime.

## What unification means

Given declarations, required outputs, effects and a storage policy, produce
a deterministic legal schedule for each requested root set or reject the
build. Every live read must still see its defining write. Outputs and effects
must survive, and storage must remain valid through the last observation.

At the starting revision `ea437e3`, portable Work and rendering shared
traversal functions. Each owned adjacency, initiated sorts and managed
rollback. The portable storage search started new sorts itself. A change
to graph state could therefore require two implementations.

**Make Work the sole owner of graph compilation.** Both callers submit facts
to one private C11 implementation in `vendor/vrx/src/work/graph/`. Work controls
every transition from graph construction through acceptance or failure.
Changing how a projection is restored must require editing one algorithm.
Different index widths, storage rules and result formats are legitimate.

Do not expand draws into portable cells or route rendering through the
public `work_compile` API. That API chooses a storage order and runs an
adjacent exchange. Rendering has different permissions. Both consumers
enter the same graph stage inside [one VRX library](architecture.md#work-within-vrx).

## Target ownership

```mermaid
flowchart TD
    P[Portable operations and cells] --> W[Resolve definitions and reads]
    R[Joined recording or plan definition] --> V[Resolve ranges, phases and effects]
    W -->|Semantic edges and roots| G
    V -->|Semantic edges and root choices| G
    subgraph Core[Work graph compiler]
        G[Build and validate once] --> L[Project each root set]
        L --> S[Order live work and resolve storage]
        S --> A[Accepted schedule for this choice]
    end
    S <-->|Constraints and verdicts| D[Cell search or renderer hazard rules]
    A -->|Portable| B[Check support, exchange and batch]
    A -->|Inspection| I[Groups, reasons and region lifetimes]
    A -->|Execution| E[Group indices and copy boundaries]
```

| Work owns once | Domain supplies or consumes |
|---|---|
| Dense indices, adjacency, capacities, edge insertion and rollback | Payloads, endpoints and reason bits |
| Ready heap, pending counts, cycle walk, liveness, bridges and reachability | Scheduling keys, declaration order, root writers, effects and diagnostic labels |
| Structural checkpoint, choice loop, storage checkpoints and retries | Overlap tests, permitted directions, reader protections and rejection reasons |
| Live order, projected edges, reason reduction and result lifetime | Portable operands and batches, renderer inspection or compact execution, physical passes and retirement |

Use the [existing typed C11 pattern](research.md#sharing-an-algorithm-across-layouts).
Define the state and driver once. Instantiate them with portable `size_t`
ranks and renderer `uint32_t` declaration indices. Keep adjacency links
wide enough for the edge count. Store domain payloads separately by dense
index. Keep one definition of each algorithm even if the compiler emits
two typed versions. Work imports no renderer header, allocator or device type.

## Rules the shared compiler must enforce

Use the [work model](work-model.md#what-must-run). Let D be producer edges,
O explicit order including renderer phase order, and R the writers of the
selected outputs plus observable operations.

1. Validate all declarations, reads and the full union of D and O before
   culling. Reject cycles even in dead work. Choose the smallest stable ID
   among ready nodes. Preserve the domain's exact cycle witness.
2. The live set L is the smallest set containing R and every data predecessor
   of a member. Storage and order edges cannot make an operation live.
3. Keep direct live data edges. Bridge explicit paths through dead nodes
   to the nearest live endpoints. This preserves explicit reachability
   without materializing the transitive closure. Keep both reasons on a
   pair that carries data and order.
4. Apply storage constraints only to L. Every retry restores a previously
   valid graph prefix and adds a different permitted constraint. A failed
   full sort is a declaration error. A failed storage trial can exhaust
   one alternative. An allocation failure aborts the build immediately.
5. Accept only if every choice succeeds. Preserve an empty live schedule,
   including outputs supplied by imports. A later failure discards all
   staged results and leaves previously published plans usable.

**Why this preserves behavior.** Closing L over D keeps the source of every
live read. Every explicit path between survivors decomposes into segments
whose interiors are dead. Bridging those segments preserves the path, and
every bridge has an original path as its witness. Storage rules then
exclude unsafe schedules. Exact tie breaking and diagnostic order still
need separate checks because several legal schedules can exist.

### Counterexamples that decide the boundary

| Input | Required consequence |
|---|---|
| B → A → C are explicit, A also reads B | Keeping A retains B. With only B and C live, bridge B → C and end the copy interval if B is a copy. If B → A is data only, that bridge is illegal. |
| Parallel order and data edges on a cycle | Rendering follows the newest blocked predecessor from the first blocked declaration. Early reduction changes the [witness from A/B to A/C](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#graph-projections). Reduce the publication copy only. Portable Work retains its sorted, combined semantic pairs. |
| Two live writers share a location and neither direction is proven | [Portable Work](work-model.md#two-writers-sharing-one-location) may try both directions. [Rendering](../vendor/vrx/README.md#dependencies-and-liveness) must reject ambiguity. A stable ID never proves storage ownership. |

## State and control flow

The structural checkpoint holds the full order and the end of the structural
edges. A choice adds bridges and hazards. A storage trial may add further
edges. Undo suffixes in reverse insertion order or rebuild adjacency from
the retained prefix. A new choice resets live flags and restores the full
order. A storage retry keeps the choice's live set and bridges. Reset pending
counts and traversal marks before reuse. Only indices survive edge growth.

```mermaid
flowchart TD
    F[Validate full graph once] --> C[Save structure if multiple choices]
    C --> R[Seed one choice]
    R --> P[Compute live set and explicit bridges]
    P --> H[Prepare domain storage constraints]
    H --> O{Order active edges}
    O -->|Ordered| D{Storage verdict}
    O -->|Blocked trial with alternative| B[Pop and restore saved prefix]
    B --> T[Add permitted constraint]
    D -->|One direction| T
    D -->|Two directions| K[Save prefix and other direction]
    K --> T
    T --> O
    D -->|Reject| X[Discard all staged results]
    O -->|Blocked without alternative| X
    D -->|Accept| S[Stage requested outputs]
    S --> M{More choices}
    M -->|Yes| U[Restore structure and clear liveness]
    U --> R
    M -->|No| A[Return results and keep scratch through its last use]
    F -->|Invalid| X
    S -->|Failure| X
```

### Implemented private interface

[`work_graph_compile`](../vendor/vrx/src/work/graph/compile.h) owns both
loops. The domain supplies roots and constraints through checked Work
operations. It can inspect an order but cannot invoke the sort, change
adjacency directly or start another projection. Allocation failure at
any stage aborts the build. The current stage releases partial products
and the driver discards completed choices in reverse order.

The driver calls `declare_dependencies` once per build. For each root set,
`work_graph_project` asks the domain to seed roots, computes the live set
and explicit bridges, then asks the domain to prepare storage.
`work_graph_solve` orders the survivors and manages any retries. Only an
accepted order reaches `stage_projection`.

| Driver hook | [Portable Work](../vendor/vrx/src/work/compiler/prepare.c) | [Rendering](../vendor/vrx/src/rendering/constraints/projection.c) |
|---|---|---|
| `declare_dependencies` | [`work_declare_dependencies`](../vendor/vrx/src/work/compiler/compile.c) | [`vrx_declare_render_dependencies`](../vendor/vrx/src/rendering/constraints/dependencies.c) |
| `combine_edges` | `work_combine_edges` | Preserve parallel edges until inspection |
| `seed_roots` | `seed_roots` | `vrx_seed_render_roots` |
| `prepare_storage` | [`work_bind_live_cells`](../vendor/vrx/src/work/compiler/storage.c) | `vrx_resolve_storage_hazards` |
| Optional storage search | `work_assess_storage_order`, `work_add_storage_constraint`, `work_report_storage_cycle` | Fixed storage with proven directions only |
| `stage_projection` | `stage_dependencies` | `stage_projection` |
| `discard_projection` | Single choice with no earlier result | `discard_projection` |

Portable Work binds live sources and checks inclusive cell lifetimes.
On overlap it supplies legal alternatives, including protection of readers.
Work records which alternatives remain. Each direction orders a conflicting
pair and its readers, excluding that overlap in all descendants. The finite
set of pairs bounds search depth. On a cycle, pop the last untried direction
or report unsafe storage. Preserve semantic edges separately from trial edges.
The first safe order feeds the [existing scheduling policy](../vendor/vrx/WORK.md#how-a-plan-is-chosen).
Keep its graph and order alive through scheduling and final lifetime repair.

Rendering supplies proven write-after-read and write-after-write hazards
before the live sort. A blocked order rejects that choice. Inspection needs
sorted pairs and region lifetimes. Frame compilation needs only compact
steps and copy cuts. A [reusable plan](../vendor/vrx/README.md#reusable-execution-plans)
needs both per choice. Stage owned results before reusing scratch. Reusing
a plan at frame time must never rebuild the graph.

## Migration order

Replace each old owner in the change that moves its responsibility. Stop
at the assigned boundary. Apply the [caller audit](#4-close-the-migration)
and relevant [checks](#evidence-and-stopping-rule) during each step.

### 1. Move graph state into Work

[Verification and implementation record](../TODO-DONE.md#231-move-graph-state-into-work)

Define the private state contract first. Replace topology fields in
[work/compiler/internal.h](../vendor/vrx/src/work/compiler/internal.h) and
[rendering/constraints/internal.h](../vendor/vrx/src/rendering/constraints/internal.h) with that state.
Move checked growth, linking, pending counts, reachability and undo next
to [the shared traversal](../vendor/vrx/src/work/graph/traversal.h). Replace the
independent edge managers in `work_link` and `vrx_graph_link`. Migrate
[their callers](#4-close-the-migration) in the same step.

**Exit** — Both callers use the same state operations. Exercise growth,
failed growth, parallel edges, exact cycle witnesses and rollback. Ensure
queue reuse for classes and lifetime positions starts only after its last
graph use in that phase.

### 2. Make portable Work use the complete driver

[Verification and implementation record](../TODO-DONE.md#232-make-portable-work-use-the-complete-driver)

Move the full sort, projection, live sort and retry loop from
[work/compiler/prepare.c](../vendor/vrx/src/work/compiler/prepare.c) and
[work/compiler/storage.c](../vendor/vrx/src/work/compiler/storage.c) into the shared driver.
Keep cell binding and overlap decisions in storage. Update
[preparation and release](../vendor/vrx/src/work/compiler/compile.c) and
[batching](../vendor/vrx/src/work/compiler/batch.c) to consume the accepted order.
Retire `work_schedule`, the orchestration in `work_project` and the retry
loop in `work_store`. No second driver may remain behind the new entry point.

**Exit** — The portable caller owns no sort or retry loop. Verify nested
backtracking, terminal collisions, empty plans on failure and unchanged
public results against the independent reference.

### 3. Replace the renderer graph compiler

[Verification and implementation record](../TODO-DONE.md#233-replace-the-renderer-graph-compiler)

Route fresh inspection, compact frame compilation and every plan choice
through the same driver. Split [dependency analysis](../vendor/vrx/src/rendering/constraints/dependencies.c)
into input facts, root selection and hazard rules. Remove the renderer's
choice loop and the call to culling from root selection.
`vrx_build_render_projections` submits all choices to Work together.
Delete renderer-owned sort, cull and reachability in
[rendering/constraints/projection.c](../vendor/vrx/src/rendering/constraints/projection.c).
Retain only renderer input handling and result construction. Update
[region lifetimes](../vendor/vrx/src/rendering/constraints/lifetimes.c), [execution views](../vendor/vrx/src/rendering/constraints/projection.h)
and [plan ownership](../vendor/vrx/src/rendering/compiler/execution.c).
[Recording](../vendor/vrx/src/rendering/recording/declarations.c) and [lowering](../vendor/vrx/src/rendering/compiler/lower.c)
remain renderer responsibilities.

**Exit** — Trace all three callers to one driver. Compare a sequence of
root choices A, B, empty, A with fresh builds. Fail a later choice
and verify cleanup, unchanged diagnostics and reuse of the
previous plan. Preserve command order and rejection on both backends.

### 4. Close the migration

[Verification and implementation record](../TODO-DONE.md#234-close-the-migration)

Remove obsolete private types, duplicate helpers, temporary switches and
stale build inputs. Reconcile the [architecture](architecture.md#work-compiler),
package contracts and diagrams with the verified implementation. Keep the
ownership rules here and link completed steps to their archive entries.

| Caller to audit | What must survive |
|---|---|
| [Policies](../vendor/vrx/tests/work/policies.c), [regions](../vendor/vrx/tests/work/regions.h), [batch](../benchmarks/vrx/cpu/work-batches.c) and [specialization](../benchmarks/vrx/cpu/specialization.c) probes | Dense index access, private policy checks and comparable workloads |
| [Arrays](../vendor/vrx/tests/arrays.c), [reuse](../vendor/vrx/tests/reuse.c), [renderer runner](../vendor/vrx/tests/run.sh) | Failure injection, one structural build, one projection per choice and no frame-time rebuild |
| [Projection timing](../benchmarks/vrx/cpu/projection-times.c), [graph setup](../benchmarks/vrx/gpu/graph/setup.h), [temporal replay](../benchmarks/vrx/gpu/temporal/replay.c) and their scripts | Move measurement boundaries with the code. Remove obsolete probes only after preserving unique controls and historical reproduction. |

**Exit** — In the closure record, trace portable compilation, renderer
inspection, frame compilation and plan setup to the same Work source.
Identify the deleted state and loops, cite each remaining domain rule and
its reason, and link the matched results. A wrapper around either old
driver or a second lifecycle hidden in a callback fails this check.

## Evidence and stopping rule

Record the unchanged revision when step 1 starts. Use it for the final
comparison even when individual steps also use a nearer control. Keep the
old implementation in Git history. Do not start a prototype, competing
implementation, benchmark family, policy selector or public API for this
migration.

- Use the [isolated C11 and archive checks](../vendor/vrx/WORK.md#build-and-test).
  Compare public plans and diagnostics with the [existing probe](../benchmarks/vrx/cpu/selection.sh).
  Compare observations and allocation costs separately. If fixtures change,
  run the [original driver too](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-comparisons.md#matched-outcomes).
  Keep the exhaustive reference, replay, decoding and faults independent.
- Compare [graph and plan projections](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#graph-projections)
  with `VRX_TRACE_PROJECTIONS=1`. Run the affected portable, reuse and
  [headless checks](../vendor/vrx/README.md#tests). Match each backend and
  policy to its own control. Explain every added or removed case.
- Apply [verification by change](../TODO.md#verification-by-change) and
  [package checks](../TODO.md#package-checks). Report the deleted owners,
  source and linked size, traversals, allocations and peak scratch separately
  for production and tests. Extra costs belong in Work. They do not justify
  a second graph compiler. Preserve required renderer closure checks.

**Stop when both production paths use the same lifecycle and the checks
pass.** If a rule cannot be shared, give the smallest input that requires
different behavior and isolate only that decision. If a check fails, fix the
cause or leave one precise blocker. Keep scheduling research, new heuristics
and FPS tuning outside this refactoring.
