# VRX architecture

## Architectural goal

**A domain-independent theory of work compilation, with a domain-specific implementation optimized for rendering.**

The theory asks which changes to a program preserve its observable results.
An operation reads particular versions of its inputs, can produce new versions
and may have observable effects. A legal plan preserves the required reads,
outputs, effects and ordering, even when workers record in different orders.
Storage must remain valid through the last use of each value.

| Design question | General model | Rendering specialization |
|---|---|---|
| What must run? | Trace required outputs and effects to their producers. | Keep the draws, copies and dispatches needed for presentation, exports, readbacks and observable effects. |
| What may move? | Respect dependencies, ordering boundaries and reads before storage reuse. | Apply phase order, depth ties and attachment dependencies. |
| What may combine? | Expanding a group must recover every required observation. | Check geometry, bindings, payload selections and shader-visible IDs across batches and splits. |
| What can execute efficiently? | Restrict legal plans to those the target supports, then compare their costs. | Apply device limits and measure preparation, replay, memory, GPU time and frame delivery. |

Consider three draws of meshes A, B and A. Painter order keeps B between
the two A draws. An unordered phase can bring the A draws together.
Combining them still requires compatible bindings, batching permission and
enough device capacity. In the [bounded comparison](work-equivalence.md#batch-counts),
both modes kept A B A at equal pipeline and material. Three calls were
necessary for painter order. The unordered minimum was two.
The [private scheduling comparison](work-equivalence.md#work-scheduling-on-unordered-draws)
reached that minimum by exchanging the first two native entries.

**Current implementation.** The VRX renderer is written in C. Its [logical declarations](#current-logical-declarations)
already describe versions and dependencies alongside rendering concepts.
The [compiler](#current-recording-and-ordering) operates directly on typed
packets. The [C11 Work module](../vendor/vrx/WORK.md)
chooses a live order, resolves fixed storage and groups records. Its independent
[test reference](../vendor/vrx/WORK.md#independent-reference) enumerates
bounded executions of the [work model](work-model.md). Both build independently of the renderer.
No generic runtime representation is required for each draw.

See the [roadmap](../TODO.md), [library contracts](../vendor/vrx/README.md)
and [storage inventory](vrx-storage.md) for active work, the current API and ownership.

<a name="proposed-work-compiler"></a>

## Work compiler

**Implemented graph compilation.** Portable Work and rendering use the
same private C11 driver. [One graph compiler in Work](work-graph-compilation.md)
defines its ownership and invariants for [Milestone 23](../TODO-DONE.md#23-work-graph-compilation-consolidation).

**Work module.** [`work_prepare_schedule`](../vendor/vrx/src/work/compiler/prepare.c)
submits one root set to [`work_graph_compile`](../vendor/vrx/src/work/graph/compile.h).
The driver builds and validates the full graph before seeding outputs and
effects. Only data retains producers. Only explicit order crosses omitted
steps. [Cell storage](../vendor/vrx/src/work/compiler/storage.c) binds the survivors
and identifies the permitted directions for each overlap. The driver
keeps untried directions and restores their edge prefixes on cycles.
It stages the semantic pairs only after accepting an order.
The [plan executor](../vendor/vrx/tests/work/replay.c) tests
the chosen order, sources, observations and cuts against the independent
reference.

**Shared graph state.** Both callers instantiate the same private
[C11 state](../vendor/vrx/src/work/graph/state.h) and
[traversal](../vendor/vrx/src/work/graph/traversal.h). Work stores topology
separately from portable steps and renderer groups. Nodes, order and
queue use `size_t` ranks or 32-bit declaration indices. One-based links
and pending counts always use `size_t`. Appending a constraint preserves
both previous heads. Undoing a suffix restores them in reverse order.
Each sort counts incoming arcs between participating nodes, including
parallel arcs. The ready heap compares sorted ranks or renderer work IDs.

**One driver.** A storage retry preserves liveness and bridges. A
new root set restores the structural order, removes the entire suffix
and starts with fresh live flags. Only a single choice can compact
the structural arcs in place. The [driver checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-driver.md)
exercise both modes, including cleanup after a later choice fails.
[`vrx_build_render_projections`](../vendor/vrx/src/rendering/constraints/projection.c)
supplies the renderer's [driver hooks](work-graph-compilation.md#implemented-private-interface).
Inspection and fresh frame compilation
each submit one choice. Plan setup submits all choices in one call.
Work stages each accepted order before restoring scratch. The plan takes
ownership of every result together, then builds physical passes and
synchronization scopes. A frame using that plan bypasses graph compilation.
The [driver state transitions](work-graph-compilation.md#state-and-control-flow)
distinguish retrying one storage conflict from starting another choice.
Neither declaration callbacks nor result construction can restart a sort.

Both callers use the same in-place sort and union of dependency reasons
on their own pair type. The [specialization boundary](../vendor/vrx/WORK.md#rendering-specialization) matters
even for equal live orders. The renderer keeps parallel arcs until publication.
Changing their order can change the [reported cycle](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#graph-projections).
Rendering also keeps byte ranges and image regions, fixed storage, phase and copy
permissions, packet runs and step lifetimes. No draw is expanded into a
work program on the production path.

```mermaid
flowchart TD
    subgraph Library[libvrx.a]
        subgraph Portable[Work · C11]
            Work[Work compiler] --> Driver[Graph compilation driver]
            Driver --> Walk[Graph state, traversal and pair reduction]
            Driver <-->|Constraints and verdicts| Cells[Cell storage]
            Work -->|Score legal pairs| Exchange[Choose one adjacent exchange]
            Work -->|Operation gaps and breaks| Prefix[Schedule fixed-order batches]
        end
        subgraph Rendering
            Renderer[Rendering compiler] --> Backends[SDL GPU and Vulkan]
            Hazards[Renderer storage rules]
        end
        Renderer -->|Group facts and root sets| Driver
        Driver <-->|Live projection and proven hazards| Hazards
        Renderer -->|Packet facts and fixed intervals| Prefix
    end
    Tests[Work tests] --> Reference[Exhaustive test reference]
    Tests --> Policies[Scheduling comparisons]
    Policies -->|Public API and private stages| Work
    Policies -->|Certified ranks| Selection[Private interval selection and stable merge]
    Integration[Command tests] --> Renderer
    Integration -->|Certified native entries| Selection
    Integration -->|Score unordered pairs| Exchange
    Integration -->|Price trial orders| Prefix
    Integration --> Reference
    Reference --> Model[Work model and observations]
    Work --> Model
```

| Owner | Responsibility |
|---|---|
| Work module | Implement the [work model](work-model.md). Analyze dependencies, liveness, feasible groups and storage lifetimes. Test with standard C and small data sets. |
| Renderer | Derive accesses and permissions from draws, copies and dispatches. Apply phase rules, shader contracts and device limits. Supply run widths, class equality and mandatory isolation to Work. Keep typed packets, command emission, validation and GPU retirement here. |
| Test reference | Enumerate orders and batch cuts for bounded programs with specified storage and capabilities. Compare observations with the work compiler and with expanded VRX commands. Keep the reference out of production builds. |

In the [overwrite example](work-model.md#two-reads-across-a-replacement), explicit
order puts A1 before A2. A2 reads B's result. Only sharing storage with A1's
input forces B to wait for A1. Separate storage allows B to run first, which
can save a batch if the executor supports combining the two reads.

The [two-writer example](work-model.md#two-writers-sharing-one-location) admits
two safe reuse directions. The [current VRX contract](../vendor/vrx/README.md#dependencies-and-liveness)
requires a proven direction for overlapping live writers and rejects ambiguous
writes. Preserve that restriction when comparing VRX with the general model.
The [fixed graph criterion](research.md#contiguous-blocks-in-a-dependency-graph)
for contiguous groups applies once the directions have been resolved.

### Work within VRX

**Current implementation.** One [Bake project](../vendor/vrx/project.json)
builds `libvrx.a`. The [public Work header](../vendor/vrx/include/vrx/vrx_work.h)
and [compiler sources](../vendor/vrx/src/work/) use only standard C11.
A [Work consumer](../vendor/vrx/tests/work/consumer.c) can link that archive
without rendering libraries. The linker selects the compiler objects.
The [isolated tests](../vendor/vrx/tests/work/isolate.sh) take just this
header, these sources and the Work tests. They need no Bake installation,
renderer, SDL, Vulkan, GPU or ECS.

At the [public boundary](../vendor/vrx/WORK.md#input-and-ownership),
`work_compile` takes a program, fixed storage binding and executor profile.
The caller owns the `work_plan` object. The plan owns the arrays describing
steps, reads, outputs, dependencies, source lifetimes and batches. It borrows
declarations until `work_plan_fini` releases those arrays and clears the plan.
Compiling does not execute the program's effects.

Preparation leaves a safe order, its validated classes and its exact
batch count. The public compiler always runs one adjacent exchange search.
The [test driver](../vendor/vrx/tests/work/policies.c) compares that
entry point, the original order, class grouping and [selection without hints](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-selection.md#selection-without-hints).
It shares preparation, scoring, exchange and publication with the library.
The [Work region proof](../vendor/vrx/tests/work/regions.h) marks membership
after the final graph sort. The [private merge](../vendor/vrx/tests/work/classes.h)
borrows typed entries and returns an improvement in scratch. The
[exchange search](../vendor/vrx/src/work/scheduling/exchange.h) sees positions and
scores. Both candidates read the original order. Work installs the
winner and restores source lifetimes before emitting batch slices.

The renderer supplies group IDs, [storage admission](../vendor/vrx/README.md#dependencies-and-liveness)
and command formats. Lifetime analysis borrows the queue for inverse
positions after the live sort and before the next projection.
Both compilers instantiate [one fixed-order scheduler](../vendor/vrx/src/work/scheduling/prefix.h).
Work owns the cursor, joins, partial runs, capacity and batch ends.
The [portable reader](../vendor/vrx/src/work/compiler/batch.c) translates snapshot
support and legal gaps into widths. The [packet reader](../vendor/vrx/src/rendering/compiler/batch.h)
supplies class equality, isolation and splitting permission. Work never
imports rendering contracts. See the [production traces](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-batches.md#decision-traces).

In [private command tests](work-equivalence.md#selection-on-native-packets),
VRX supplies closed unordered intervals, a native class comparison and
device capacity. Both tests share the choice for a certified interval,
the stable merge and the adjacent exchange search.
[Trial scoring](../vendor/vrx/tests/exchange/score.c) and [production emission](../vendor/vrx/src/rendering/compiler/batch.c)
use the same packet facts and Work scan.
Only the latter can grow output or accumulate bytes across intervals.
Work breaks follow their owners. VRX cuts stay fixed even when the marked
entry moves. The [order and cut traces](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/scheduling-state.md#order-and-cut-traces)
show where the proof and the score expire.
The exhaustive reference lives in [Work tests](../vendor/vrx/tests/work/).
[Renderer fixtures](../vendor/vrx/tests/equivalence/) decode commands
before submitting observations to the reference.

## Repository dependencies

**Current implementation.** Arrows point to code used at build time.
The [command tests](../vendor/vrx/tests/equivalence/) also link the
independent test reference. The [adjacency experiment](../vendor/vrx/tests/models/adjacency.c)
links the [contiguity checks](../vendor/vrx/tests/work/blocks.c) against live VRX plans.
Examples use the public API. Only experiments that inspect
internal state need private headers. Example pipeline setup and shader assets live
in `support/rendering/` so neither examples nor benchmarks own the other.

```mermaid
flowchart TD
    Examples[examples] --> API[VRX public API]
    Examples --> Rendering[Shared rendering assets]
    Tests[VRX tests] --> Fixtures[VRX test support]
    Tests --> API
    Tests --> Private[VRX private contracts]
    Comparison[VRX work equivalence tests] --> Fixtures
    Comparison --> API
    Comparison --> Private
    subgraph Library[VRX archive]
        Private -->|Renderer graph rules| Driver
        Private -->|Edge and storage facts| Walk[src/work/graph/traversal.h]
        Private --> State[src/work/graph/state.h]
        Work --> State
        Private -->|Order intervals| Binding[src/rendering/compiler/class.h]
        Private -->|Emit batches| Batcher[src/rendering/compiler/batch.c]
        Batcher --> Native[src/rendering/compiler/batch.h]
        Native --> Binding
        Work[src/work/compiler] --> Driver[src/work/graph/compile.h]
        Driver --> Walk
        Work --> Exchange[src/work/scheduling/exchange.h]
        Exchange --> Position[src/work/scheduling/order.h]
        Work --> Prefix[src/work/scheduling/prefix.h]
        Native --> Prefix
        Prefix --> Runs[src/work/scheduling/runs.h]
        Work --> Header[vrx/vrx_work.h]
    end
    Comparison -->|Private unordered builds| Trials[tests/exchange/trials.c]
    Trials --> Exchange
    Trials -->|Count trials| Score[tests/exchange/score.c]
    Score --> Native
    Trials -->|Emit winners| Batcher
    Trials -->|Selection build| Selector[tests/exchange/select.h]
    Selector --> Classes
    Selector --> Binding
    Consumer[Work application] --> Header
    Consumer --> Work
    WorkTests[Work tests] --> Blocks[Contiguity tests]
    WorkTests --> Oracle[Exhaustive reference]
    WorkTests --> Policies[tests/work/policies.c]
    Policies --> Work
    Policies --> Regions[tests/work/regions.h]
    Policies --> Classes[tests/work/classes.h]
    Classes --> Prefix
    WorkTests --> Prefix
    Comparison --> Oracle
    Tests -->|Adjacency experiment| Blocks
    Benchmarks[benchmarks] --> Fixtures
    Benchmarks --> Rendering
    Benchmarks --> API
    Benchmarks --> Private
    Benchmarks -->|Specialization comparison| Work
    Benchmarks --> Probes[Benchmark support]
```

## Package layout

The tree below shows the current layout under `vendor/vrx/`. The
[implemented rendering modules](#current-recording-and-ordering) share one
rendering compiler. [Work](#work-within-vrx) shares the archive.
[Reusable plans](../vendor/vrx/README.md#reusable-execution-plans) compile
schedules and lifetimes at setup. Workers populate fresh draw lists against
those schedules. The compiler groups compatible renders. Plans can also request [transient storage](#current-transient-storage).

```text
project.json            one VRX package
include/vrx.h           portable umbrella header
include/vrx/            public contracts and backend-specific headers
  vrx_work.h            self-contained Work API
tests/                  rendering fixtures and integration checks
  work/                 C11 reference, policy comparisons, replay and contiguity tests
src/
  work/
    graph/              shared graph state, traversal and compilation driver
    scheduling/         order, exchange, runs and fixed-order grouping
    compiler/           portable program preparation, cell storage, batching and plan emission
  core/                 private, header-only storage and reference count utilities
  rendering/
    recording/          declarations, typed worker packets and join
    constraints/        dependencies, hazards, lifetimes and projection results
    compiler/           schedule lowering, packet facts, physical planning and T2 emission
    resources/          handles, allocation, uploads, transient pools and retirement
    backend/            common validation and submission
      sdlgpu/           SDL GPU execution
      vulkan/           Vulkan execution
    renderer.c          managed frame and registration ownership
    logical.h           shared declaration and access contracts
    attachment.h        attachment rules for recording and validation
    vrx_t2.h, t2.c      private command definitions
```

## Target system architecture

Arrows show data and control flow. Solid arrows show the implemented paths on one queue. Dashed arrows show the [temporal scheduling experiment](#target-temporal-scheduling).

```mermaid
flowchart TD
    App[Application or ECS] --> Workers[Worker encoders]
    App -->|Asset revisions and changed slots| Elements[Immutable element descriptions]
    Elements -->|Retain for each view| Workers
    App --> Sequence[Explicit pass sequence]
    App -->|Optional synchronous executor| Compiler
    Workers -->|Joined graph recording| Logical[Versioned operations and accesses]
    App -->|Standalone analysis| Logical
    Logical --> Graph[Optional render graph analysis]
    App --> Definition[Stable groups, versioned accesses and allowed roots]
    Definition -->|Compile on structural change| Plan[Immutable execution plan]
    Plan --> Instance[Retain revision and select a schedule]
    Instance --> Frame[Check current bindings and live work]
    Workers -->|Dynamic draw lists and ranges| Frame
    Resources -->|Current generation and active transient storage| Frame
    Frame -->|Instantiated schedule| Compiler
    App -.-> Requests[Persistent update requests]
    Requests -.-> Selection[Choose updates and completed versions]
    Resources -.->|Valid retained results| Selection
    Selection -.->|Producer and root choice| Instance
    Selection -.->|Retained inputs| Frame
    Selection -.->|Work to record this frame| Workers
    Workers -->|Joined T1 packets| Compiler[Frame compiler seals, orders and plans work]
    Sequence --> Compiler
    Graph -->|Live renders, copies and dispatches in dependency order| Compiler
    Workers -->|Reserve individual slices or blocks| Resources[Resource manager]
    Resources -->|Destination slices| Workers
    Resources -->|Pinned snapshot and joined requests| Compiler
    Backend -->|Device limits and material views| Compiler
    Resources -->|Frozen operations and coverage| Backend
    Compiler -->|Ordered T2 commands| Backend[Shared validation and slot lifetime]
    Backend -->|Validated T2| Native[Selected GPU backend]
    Native --> GPU[GPU]
    Native -->|Submission outcome and completion proof| Backend
    Backend -->|Retire completed references| Resources
    Backend -.->|Completion proof| Requests
```

## Target temporal scheduling

[Milestone 8C](../TODO-DONE.md#8c-evaluate-temporal-scheduling-and-frame-budgets) evaluated application priorities for spreading optional work across frames. The [comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/temporal.md#decision) kept selection experimental. The current renderer executes an explicit sequence or a render graph. Its [phase policies](../vendor/vrx/README.md#ordering-and-reference-execution) only govern ordering within that frame.

| Application permission | When the budget is tight |
|---|---|
| Required, the default | Schedule the work and every dependency needed by its readers. Report any budget overrun. |
| Skippable contribution | Omit this frame's contribution if no required reader or effect depends on it. The request expires with the frame. |
| Deferrable update | Keep the request pending. Each current reader must accept a valid retained version or receive a fresh result. |

For example, the main view can sample a completed minimap texture while its refresh waits. The composition draw still runs each frame. Skipping that draw after clearing the target would remove the minimap.

Resolve deadlines, permitted supersession and freshness for every reader before
ranking legal choices. Age starts at the source frame. Late completion and
reuse never reset it. Missing, invalidated or expired input forces fresh work
for a required reader. Count shared prerequisites once. Budget CPU and GPU
separately. Preserve order and side effects.

Retain requests, descriptions and versioned outputs across frames. Rebuild
T1, T2 and bindings for the [current generation](#current-frame-lifecycle).
Only successful, still-valid completions become reusable. Even superseded
allocations survive their last in-flight reader or writer.

The [8C experiment](../vendor/vrx/README.md#temporal-selection-experiment)
uses existing plan choices and resident geometry for the shared minimap.
Both views still draw the selected geometry after clearing. The application
keeps request state and completion records outside the renderer.

## Target module dependencies

Each arrow points from a consumer to a contract it uses. Solid arrows show implemented contracts. The emitter, shared validator and native reader use the same private opcodes and sizes. The managed renderer owns the list and publishes statistics. Low-level callers can own lists explicitly. Graph analysis accepts expanded declarations independently of compiler internals.

```mermaid
flowchart LR
    Renderer[Shared renderer] --> Recording
    Renderer --> Compiler
    Renderer --> Execution[Shared backend lifecycle and validation]
    Execution --> Resources
    Execution --> T2
    Execution --> Ops[Native operations and submission outcomes]
    Recording[rendering/recording] --> Packets[T1 packet definitions]
    Recording --> Resources[rendering/resources]
    Compiler[rendering/compiler] --> Packets
    Compiler --> Resources
    Compiler --> Graph[rendering/constraints]
    Compiler --> T2[Private T2 definitions]
    Compiler --> Device[Device limits, material views, clock and allocation API]
    Resources --> Device
    Recording --> Logical[Logical work and access contracts]
    Graph --> Logical
    Graph --> Driver
    Work[work/compiler] --> Driver[work/graph/compile.h]
    Driver --> Walk[State and traversal in work/graph]
    Work --> Scheduling[work/scheduling]
    Compiler -->|Fixed-order grouping| Scheduling
    Work --> WorkAPI[vrx/vrx_work.h]
    Graph --> Resources
    Graph --> Arrays[core/array.h]
    Compiler --> Arrays
    Recording --> Arrays
    Recording --> Layout[core/layout.h]
    Recording --> References[core/refcount.h]
    Compiler --> References
    Resources --> Arrays
    SDL[rendering/backend/sdlgpu] --> T2
    SDL -->|Setup| Renderer
    SDL -->|implements| Ops
    SDL -->|implements| Device
    Vulkan[rendering/backend/vulkan] -->|Setup| Renderer
    Vulkan -->|implements| Ops
    Vulkan -->|implements| Device
    Vulkan --> T2
```

## Target compilation pipeline

**Implemented.** [Frame-local compilation](../vendor/vrx/src/rendering/compiler/lower.c)
builds and frees a schedule for one joined recording. At setup a separate
[plan compiler](../vendor/vrx/src/rendering/compiler/execution.c) owns declarations
and shares the same [graph analysis](#current-logical-declarations). It
builds the producer edges once and projects each root set independently.
A frame selection holds one reference to its immutable revision through
release. Replacing the application reference leaves earlier selections
intact. The [public contract](../vendor/vrx/README.md#reusable-execution-plans)
defines range parameters, empty lists and ownership.

**Implemented frame execution.** Begin retains a revision and a root choice
for the current mapping. After all workers join, the compiler resolves
names with setup indices and [checks the frame](../vendor/vrx/src/rendering/compiler/instantiate.c).
It translates each slot as a unit and restricts whole operands to active
prefixes. Fixed operands must still fit. Matching lengths across replacements
preserve the coverage proved at setup. Each draw must stay within its
declared reads, even in a culled group. Only the live schedule enters
[shared lowering and emission](#current-recording-and-ordering).

| Lifetime | Owner and contents |
|---|---|
| [Element revision](../vendor/vrx/README.md#persistent-render-descriptions) | The application publishes asset keys and layouts in stable slots. Readers hold the selected revision while resolving it into view-local packets. This lifetime is independent of the graph definition and its compiled plan. |
| Graph definition | The application declares stable render groups, copies, dispatches, ordering, effects, possible roots and versioned resource slots. A render group accepts a variable-length draw list. |
| Compiled plan | Graph analysis proves dependency order and lifetimes for the declared access patterns. The compiler owns immutable scheduling, pass and synchronization decisions, including how to select live work for supported roots. |
| Frame instance | Workers supply current draw lists, bindings, active ranges and dispatch sizes. After the join, the compiler validates them against the plan, selects live work, orders and batches draws, and creates fresh tables and T2. Resources and the backend retain each submission's bindings through completion. |

Compile once for a stable definition. Resource slots describe permitted
layouts, versions, ranges and sharing. At instantiation check actual coverage
and overlaps, including older versions read across writes. A larger buffer
can replace a smaller one if it preserves those assumptions. Reject an
undeclared dependency or unsafe alias before execution. A structural change
requires an explicit new plan. In-flight frames keep their original bindings.

The [Flecs example](../examples/flecs_render_graph/src/graph.c) uses one
plan with two allowed presentation roots. The scene needs one live group.
The overlay also needs arrow generation and must follow both producers.
Population determines the instance count, active vertex range and dispatch
size each frame. The plan holds no frame pointers, handles tied to a slot,
or recorded commands. The intervening dispatch keeps the two renders
in separate passes. Grouping preserves logical steps and lifetime bounds.

## Current logical declarations

The [logical API](../vendor/vrx/README.md#logical-work-and-resources) accepts immutable descriptions independently of the explicit frame sequence. A pass names ordered phases. Each phase names ordered work groups. Each group owns a set of potential accesses and validity guarantees. Only IDs connect declarations across arrays. Group membership and explicit edges survive a permutation of the work table.

```mermaid
flowchart TD
    App[Application publication and extraction joins] --> Inputs[Initialized imports and named results]
    App --> Work[Render groups, copies and compute operations]
    Joined[Joined producer reservations] -->|Frame inputs through unmap| Inputs
    Frozen[Frozen reservations] -->|Analysis of a single compilation| Inputs
    Inputs --> Index[Index IDs and validate membership]
    Work --> Index
    Definition[Owned plan declarations and abstract slots] --> Index
    Index --> Uses[Expand ranges and stage intents per work group]
    Views[Geometry, portable material views and attachments] --> Uses
    Prefix[Capacity, count and overflow contract] --> Uses
    Uses --> Result[Logical groups, edges and roots]
    Result --> SequenceFacts[Supply explicit and phase edges]
    SequenceFacts --> Gaps[Project preserved buffer ranges onto previous versions]
    Gaps --> Coverage[Check disjoint producers and exact read coverage]
    Coverage --> Data[Supply producer edges and resolve root writers]
    Data --> Validate
    subgraph Driver[Work graph compiler]
        Validate[Order the entire graph or report a cycle] -->|Per root choice| Roots[Start with structural edges and full order]
        Roots --> Live[Follow producer edges backwards from outputs and effects]
        Live --> Sequence[Preserve order across culled groups]
        Schedule[Schedule the smallest ready work ID or report a cycle]
        Schedule --> Stage[Stage one result per choice]
        Stage -->|Every choice succeeded| Publish[Transfer all results]
        Stage -->|Failure| Discard[Discard staged choices]
    end
    Sequence --> Storage[Prove renderer storage hazards or reject]
    Storage --> Schedule
    Stage -.->|Inspection and plans| Pairs[Live groups and sorted pairs with combined reasons]
    Pairs --> UsesBySource[Split source regions by first and last live step]
    Stage -.->|Frames and plans| Steps[Live group indices and copy merge boundaries]
    Publish -->|Inspection| Inspect[Return public graph and region lifetimes]
    Publish -->|Frame-local| Execute[Lower compact steps in order]
    Publish -->|Plan| Retain[Use paired views for physical passes and synchronization scopes]
    Retain --> Bounds[Round transient slot lifetimes to physical boundaries]
```

| Implemented code under `vendor/vrx/src/` | Responsibility |
|---|---|
| [rendering/recording/elements.c](../vendor/vrx/src/rendering/recording/elements.c) | Publish immutable descriptions, generation-checked occupants and changed destination runs |
| [rendering/recording/logical.c](../vendor/vrx/src/rendering/recording/logical.c) | Index names before expanding accesses, require explicit load inputs, isolate effects and check bounded reads |
| [rendering/constraints/dependencies.c](../vendor/vrx/src/rendering/constraints/dependencies.c) | Supply phase and explicit order, trace inherited byte ranges, prove coverage per version, seed roots and constrain overlapping uses of a backing allocation |
| [work/graph/compile.h](../vendor/vrx/src/work/graph/compile.h) | Validate once, iterate root choices, project and order live work, manage storage trials and discard staged results on failure |
| [work/graph/state.h](../vendor/vrx/src/work/graph/state.h) and [work/graph/traversal.h](../vendor/vrx/src/work/graph/traversal.h) | Maintain topology and checkpoints, count pending edges, order, diagnose cycles, project live paths and test reachability |
| [rendering/constraints/projection.c](../vendor/vrx/src/rendering/constraints/projection.c) | Instantiate the Work driver, label errors and stage inspection and compact results from its accepted order |
| [rendering/constraints/definition.c](../vendor/vrx/src/rendering/constraints/definition.c) | Check supported operations, typed buffers, access bounds and root sets |
| [rendering/constraints/lifetimes.c](../vendor/vrx/src/rendering/constraints/lifetimes.c) | Sweep source bytes and texture subresources for first and last live use |
| [rendering/constraints/projection.h](../vendor/vrx/src/rendering/constraints/projection.h) | Define inspection, compact and paired plan results for a root choice |
| [rendering/compiler/execution.c](../vendor/vrx/src/rendering/compiler/execution.c) | Own plan revisions, binding indices, pass decisions, slot lifetimes and stage masks for each choice |
| [rendering/resources/transient.c](../vendor/vrx/src/rendering/resources/transient.c) | Assign compatible whole allocations, keep frame slots independent and retire aliases |
| [rendering/resources/versions.c](../vendor/vrx/src/rendering/resources/versions.c), [geometry.h](../vendor/vrx/src/rendering/resources/geometry.h) | Check containment, backing identity, subresource intersection and shared geometry layout |
| [rendering/resources/bindings.c](../vendor/vrx/src/rendering/resources/bindings.c) | Keep copied portable views with each managed registration through retirement |
| [rendering/resources/upload.c](../vendor/vrx/src/rendering/resources/upload.c) | Describe a joined host request or a frozen upload in the [original log](#current-upload-path) with its slot, generation, revision, useful bytes and initialized tail |

[Version coverage](../vendor/vrx/README.md#dependencies-and-liveness) determines
which producers survive. Only uncovered fragments of a partial update reach
the predecessor. Roots include observable effects such as the [visibility
overflow flag](../vendor/vrx/tests/support/variable_work.h). After culling,
overlapping uses of the same allocation constrain reuse. Entry values must
exist at entry and exported ranges must survive through exit.

Public inspection publishes sorted pairs with combined reasons and source
lifetimes. Frame-local compilation requests only live indices and copy cuts,
including order paths across dead groups. Reusable plans retain both
projections. Their intervals include entry values and terminal uses on the
single queue. Allocation capacity and fence retirement remain independent.
[Graph tests](../vendor/vrx/tests/graph.c) and [plan tests](../vendor/vrx/tests/plans.c)
compare these results. Explicit frames bypass analysis.

## Current recording and ordering

The [explicit frame API](../vendor/vrx/README.md#frame-lifecycle) accepts a sequence of logical passes. Array position specifies order. IDs address declarations, including out-of-order IDs. A zero-initialized phase preserves painter order. An explicit pass binds one [window handle](../vendor/vrx/README.md#recording-across-windows).
Draws carry only the pass ID. At frame begin the renderer checks each handle
and copies the resolved slot and attachment actions. Load history belongs
to each destination. Before unmapping, validation compares T2 with these
declarations and checks draw and instance boundaries per pass. Additional
windows use the same frozen draw and matrix checks as graph groups.

An arena is a concatenation of typed packets with no gaps. A direct
indexed packet uses 80 bytes. Arrays and indexed packets with argument
extensions are larger. The sealed byte count and packet count therefore
prove a direct indexed stride without a new worker flag. All other
arenas advance by decoded payload and extension size. Either traversal
publishes the same packet references and runs the same validation.

The [ordering contract](../vendor/vrx/README.md#ordering-and-reference-execution) defines depth, state and effect semantics.

```mermaid
flowchart TD
    Begin[Owner claims generation and copies passes, opens graph or retains plan choice] --> Workers[Owner selects encoders by worker index]
    Workers --> Pins[Exclusive workers pin resources and write typed packets]
    Pins -->|Frame-local graph| Names[Record arrays, draws, color actions, copies, dispatches and roots]
    Names --> Join[Application joins producers]
    Pins -->|Plan| Inputs[Bind versions and supply draw lists and dispatch dimensions]
    Inputs --> Join
    Pins -->|Explicit| Join
    Join -->|vrx_frame_compile with optional executor| Seal[Seal reservations and snapshot resources and device limits]
    Seal -->|Owned plan slots| Bind[Match active sizes to disjoint storage in this frame slot]
    Bind --> Resolve
    Seal -->|Pinned GPU tables| Occupants[Verify occupant generations and freeze typed payload owners]
    Occupants --> Resolve
    Seal -->|Graphs without owned slots| Resolve[Resolve unique names, layouts and slices with fresh or retained indices]
    Resolve --> Gather[Gather in worker order using each arena’s proven or variable stride]
    Seal -->|Explicit| Gather
    Gather --> Validate[Validate contiguous arena slices concurrently or inline]
    Validate --> Reduce[Join and compare shared geometry proofs]
    Reduce --> Spans[Prefix group counts and scatter only if interleaved]
    Spans -->|Explicit phases| Jobs[Assign disjoint phase spans to ordering jobs]
    Spans -->|Frame-local groups| Expand[Derive reads from selected packet ranges and material views]
    Spans -->|Plan groups| Bounds[Check slot sharing, active lengths and all declared read bounds]
    Bounds --> Check
    Expand --> Check[Validate sequences and pin device operations before culling]
    Check -->|Frame-local| Build[Request compact steps from Work and group compatible renders]
    Check -->|Plan| Select[Use retained steps and physical pass spans]
    Build --> Schedule[Lower live groups using current draw counts]
    Select --> Schedule
    Schedule --> Counts[Publish declared and live counts with a successful compile]
    Schedule -->|Live copies and dispatches| Device[Record each operation in schedule order]
    Device --> Copies
    Schedule -->|Live renders| Physical[Assign one phase per group within each physical pass]
    Physical --> Jobs
    Schedule -->|No live work| Empty[Freeze an empty frame and release pins on submit]
    Jobs --> Seq{Sequence per phase}
    Seq -->|Strictly increasing| Unique[Unique logical order]
    Seq -->|Dense ranks| Place[Claim one scratch slot per ID]
    Seq -->|Sparse| Radix[Stable radix on sequence and check adjacent IDs]
    Place -->|Collision| Fail[Join outstanding jobs and roll back]
    Radix -->|Duplicate| Fail
    Place -->|Distinct| Unique
    Radix -->|Distinct| Unique
    Unique --> Split[Split before boundaries and around side effects]
    Split --> Policy{Interval policy}
    Policy -->|Strict or isolated| Keep[Keep sequence]
    Policy -->|Front or back| Depth[Stable depth order]
    Policy -->|Opaque| State[Stable pipeline then material then depth]
    Policy -->|Unordered| Group[Stable pipeline then material]
    Keep --> Ordered[Store interval ends and eligibility in spent scratch]
    Depth --> Ordered
    State --> Ordered
    Group --> Ordered
    Ordered --> Batch{Packet facts for this interval}
    Batch -->|Proven unit layout| Runs[Supply cached class and one unit per packet]
    Batch -->|Otherwise| Full[Supply full class, isolation and legal unit widths]
    Runs --> PrefixScan[Work chooses joins and splits up to the device limit]
    Full --> PrefixScan
    PrefixScan --> Output[Charge host tables to the phase budget and append spans]
    Output -->|Budget or growth failure| Fail
    Output --> JoinPlans[Join batch jobs and consume plans in scheduled order]
    JoinPlans --> Allocate[Reserve a CPU suffix only for host-generated tables]
    Allocate --> Snapshot[Save indexed selections, emitted geometry, array matrices and group counts]
    Snapshot -->|CPU| Instances[Gather into disjoint table ranges]
    Snapshot -->|GPU| Command[Freeze argument and record ranges with the execution mode]
    Command --> Copies
    Instances --> Copies[Join writers, freeze operations and plan physical copies]
    Copies --> PolicyT2{Planned draws and workers}
    PolicyT2 -->|Small| Inline[Encode once with checked growth]
    PolicyT2 -->|Large| Cuts[Cut after draws and save operation cursor and inherited bindings]
    Cuts --> Size[Count exact bytes per range and join]
    Size --> Prefix[Check prefix sums and reserve once]
    Prefix --> Write[Write bounded disjoint ranges and join]
    Write --> Publish[Publish passes, group markers, draws and counts]
    Inline --> Publish
    Size -->|Failure| Fail
    Write -->|Failure| Fail
    Prefix -->|Overflow or exhaustion| Fail
    Publish --> Submit[Validate T2, geometry, effective matrices, coverage and group boundaries while mapped]
```

| Current module under `vendor/vrx/src/` | Responsibility |
|---|---|
| [core/array.h](../vendor/vrx/src/core/array.h) | Check element counts and allocation sizes for independent arrays. Owners retain typed fields, lifetimes and rollback. |
| [core/layout.h](../vendor/vrx/src/core/layout.h) | Calculate aligned column offsets and the active size of a [join block](../vendor/vrx/README.md#performance-boundaries). Recording owns the allocation and binds views after growth. |
| `rendering/recording/encoder.c`, `rendering/recording/packet.h` | Own worker arenas, explicit passes and typed packets |
| [rendering/recording/declarations.c](../vendor/vrx/src/rendering/recording/declarations.c) | Copy graph operations and selected names into each worker arena and pin resident inputs. `vrx_recording_join_inputs` resolves references into [one payload per declared group](../vendor/vrx/README.md#performance-boundaries). |
| `rendering/compiler/schedule.{c,h}` | Own compiler references, workspace and phase offsets. Partition into contiguous declaration ranges |
| [rendering/compiler/instantiate.c](../vendor/vrx/src/rendering/compiler/instantiate.c) | Check bindings, common slot translations and lengths, physical aliases, device operands and exact per-group read permissions before lowering |
| [rendering/compiler/lower.c](../vendor/vrx/src/rendering/compiler/lower.c) | `vrx_lower_graph_schedule` checks group sequences and device operands, then lowers retained steps or the result of `vrx_build_compact_schedule` into live operations, passes and phases. |
| `rendering/compiler/sort.c` | Prove uniqueness by strict increase, dense placement or sparse radix. Order legal intervals with stable radix over varying digits |
| [rendering/compiler/frame.h](../vendor/vrx/src/rendering/compiler/frame.h) | Share compile option validation and command list reset with the renderer |
| `rendering/compiler/compile.c`, `rendering/compiler/plan.h` | Seal inputs, assign separate spans, choose inline or synchronous dispatch per stage, join before assembly and roll back failed compilations |
| `rendering/compiler/validate.c` | Check immutable geometry, instance limits and producer coverage on gathered references before phase partitioning |
| [rendering/compiler/class.h](../vendor/vrx/src/rendering/compiler/class.h) | Compare state, flags, payload binding and geometry on immutable packets. Interval analysis proves the part independent of state. |
| [work/scheduling/prefix.h](../vendor/vrx/src/work/scheduling/prefix.h) | Schedule the longest legal batch on a fixed interval. Return the exact input range, skip and count. |
| [rendering/compiler/batch.h](../vendor/vrx/src/rendering/compiler/batch.h), [rendering/compiler/batch.c](../vendor/vrx/src/rendering/compiler/batch.c) | Supply packet facts and instance capacity. Map ranges to draws. The phase owns cumulative table bytes, retained output and counters. |
| `rendering/compiler/instances.c` | Reserve generated tables together, snapshot emitted graph draws, ordered indexed inputs and group boundaries, assign one request per CPU table and fill disjoint records |
| `rendering/compiler/coalesce.c`, `rendering/compiler/emit.c` | Materialize physical copies, then encode T2 with pass-local bindings and optional parallel sizing and writes |
| `rendering/vrx_t2.h`, `rendering/t2.c`, `rendering/attachment.h` | Share private opcodes, operand layouts, sizes and legal attachment operations |
| `rendering/renderer.c` | Own recording, compiler settings, commands, managed registrations and setup uploads |
| `rendering/backend/device.h`, `rendering/backend/internal.h` | Expose device limits, the host clock, allocation operations, opaque material equality keys and the native execution contract |
| `rendering/backend/submit.c`, `rendering/backend/validate.c` | Validate frozen T2, manage slots and retire references for both entry points |
| `rendering/backend/sdlgpu/` | Own or borrow the SDL device, register native resources, map transfers, replay and report completion |
| `rendering/backend/vulkan/` | Own or borrow the Vulkan device and offscreen image, manage swapchains, allocate buffers and descriptor sets, replay and fence work on one queue |

```text
Worker arena, repeated per draw
  16 B header   sequence:u32 depth:u32 group:u16 pipeline:u16 material:u16 tag:u8 flags:u8
  payload       indexed:64 B with optional 40 B argument selection, or array:120 B
  indexed       geometry:48 B | offset, bytes, count:u32 | owner:30 bits + flags:2 bits
  arguments     version:u64 | argument slice | CPU offsets or generated records slice
Compiler reference on x86-64
  16 B          packet pointer | state:u32 and sequence:u32 packed into a u64
                live key for state/depth, interval end and state proof in idle scratch
Phase plan on x86-64
  64 B          entry and scratch spans | order | result vector | combined count | table bytes and count
  20 B per draw first, end, skipped instances, emitted instances, request index:u32
  56 B per emitted graph draw   geometry | instance count | pipeline | material
  40 B per indirect draw        argument and record slices | CPU source offset or run mode | draw ordinal
  64 B per graph array draw     model matrix in emitted array order
  16 B per live indexed input   owner + ID mode | count | first byte offset | sequence
  16 B per instance in storage   payload byte offset | sequence or zero | local ID or zero | zero
```

**Resident payloads.** The upper half of the 30-bit owner space identifies
[resident GPU tables](../vendor/vrx/README.md#resident-gpu-tables) in the
pinned registry snapshot. The lower half addresses the original frame
reservations. The compiler checks payload identity in global and local
batch proofs. Each submission keeps the selected allocation alive.
Vulkan caches CPU table pairs by payload within a fenced slot. Each GPU
record binding gets an independent descriptor pair. SDL binds the two allocations independently.

**Scheduling.** After the producer join, seal packets and reservations. Check
references in arena order against a pinned snapshot. [Graph compilation](../vendor/vrx/README.md#graph-compilation)
resolves forward references after every writer joins. Each selection retains
its version across overwrites. Frame-local expansion uses the checked packet ranges.
Plan frames check these ranges against declared bounds without expanding
packets into graph accesses.
Standalone analysis still accepts application declarations. Only the
compiler publishes counts for the frame title.
The explicit path uses array order. Sequence numbers must be unique within
the applicable ordering scope. Preserve strict order, phase cuts and isolated
effects. Compatible adjacent draws can batch up to the device limit. Retain
bindings across phases only while compatible. The [pass rules](../vendor/vrx/README.md#physical-render-passes)
let consecutive non-observable renders share one pass across a stored
color load. A marker advances the work ID and checks draw and instance
boundaries without ending native rendering or resetting bindings.

**Planning.** Each batch references a half-open packet span. Its first packet
supplies immutable bindings. Assign generated tables in execution order.
Keep the [original indexed selections](../vendor/vrx/README.md#draw-contract)
on the CPU across splits and combinations. Check owner, generation, layout,
useful coverage and record alignment relative to the reservation origin even
on cache hits. See [scheduled validation](#scheduled-buffer-transfers).

**Parallel work.** The caller supplies a synchronous executor. Independent
phase jobs own ordering and batching. Validation slices follow arena order.
Instance writers split by rank for one instance per packet. Otherwise the
job owning the batch start writes its records, which can create imbalance.
Join all started jobs before consuming results or rolling back. See
[dispatch decisions](engineering-findings.md#which-optimizations-earned-their-place)
and [failure tests](../vendor/vrx/tests/planning.c).

**Emission.** One [encoding walk](../vendor/vrx/src/rendering/compiler/emit.c) supports
inline growth, exact sizing and bounded writes. Parallel ranges cut after
draws. Each starts with the binding snapshot and next operation index.
The first owns entry uploads, the next owns any transitions after a cut and
the last owns trailing operations. After sizing, reserve once and give each
writer an exclusive byte range. Publish length only after every writer
finishes at its assigned end.

## Current upload path

Explicit frames keep one upload interval before rendering. Graph frames use the same interval for entry values and generated tables. Device copies, dispatches and render groups follow the live schedule. The [allocation contract](../vendor/vrx/README.md#frame-allocation) defines the byte budgets and alignment.

```mermaid
flowchart TD
    Budget[Choose coherent mappings by writer and CPU reads within three-slot budget] --> Slot[Wait for slot fence and grant writer mappings]
    Slot --> Layout{Staging covers all GPU partitions?}
    Layout -->|Yes| Mirror[Mirror destination offsets per usage]
    Layout -->|No| Bounds{Private quota experiment with known producer bounds?}
    Bounds -->|Fits| Mirror
    Bounds -->|Unknown or rejected| Shared[Use one shared source cursor]
    Mirror --> Reserve[Claim both heads and log space for one array or a block]
    Shared --> Reserve
    Reserve --> Log[Log each request and return the owner of each instance array]
    Log --> Join[Join producers and seal reservations]
    Join -->|Revision zero| Producers[Describe host inputs through unmap]
    Join --> Validate[Check geometry coverage and instance bounds against pipeline layouts]
    Producers --> Schedule[Select explicit or live graph work]
    Validate --> Schedule
    Schedule -->|No live graph groups| Empty[Freeze zero commands and skip transfers]
    Schedule -->|Live operations| Transfers[Record exact ranges, dispatches and render identities]
    Transfers --> Freeze
    Schedule -->|No live renders| Mode
    Schedule -->|Render work| Batch[Order phases and form batches]
    Batch --> Tables[Check live table counts and bytes against remaining storage and staging]
    Tables -->|Insufficient| Sealed[Roll back compiler suffix and keep producer claims sealed]
    Tables -->|Reserve once| Inputs[Retain draw geometry, array matrices, indexed inputs and group counts]
    Inputs --> LogTables[Log each indexed table in scheduled order]
    LogTables --> Fill[Write records using assigned source spans]
    Fill --> Writers[Join all instance writers]
    Writers --> Mode{Upload policy}
    Mode -->|Reference or shared source| Original[Keep reservation order]
    Mode -->|Optimized with partitions| Group[Stable producer order by buffer then generated tables]
    Original --> Freeze[Freeze upload log, operations, draw selections, indirect sources and revision]
    Group --> Freeze
    Freeze -->|Reference| Separate[One copy per request]
    Freeze -->|Optimized| Merge[Join contiguous producer ranges including initialized tails]
    Merge --> Suffix[Use only the last contiguous table claim and check adjacency]
    Separate --> Plan[Complete T2 upload plan]
    Suffix --> Plan
    Freeze --> Device[Merge only compatible consecutive device copies in optimized mode]
    Device --> T2
    Plan --> T2[Emit upload prefix then ordered copies, dispatches and renders]
    T2 --> Check[Validate commands, stored references and complete inputs at group ends]
    Inputs -->|Independent selections, argument words and group boundaries| Check
    Freeze -->|Exact required coverage| Check
    Check -->|Valid| Unmap[End writer access and acquire a target only for frame color]
    Unmap -->|Prefix| Resolve[Resolve each upload by physical source]
    Unmap -->|No prefix| Execute
    Resolve -->|Staging| Copy[Record device copy]
    Resolve -->|Bulk| Host[Copy exact bytes from cached mapping]
    Host -->|Local staging| Copy
    Host -->|Mapped destination| Direct[Destination ready for submission]
    Resolve -->|Direct stores| Direct
    Copy --> Barrier[Synchronize transfer writes with readers]
    Barrier --> Execute[Replay the schedule with queue dependencies]
    Direct --> Execute
    Execute --> Replay[Submit and fence the slot]
```

| Implemented code under `vendor/vrx/src/` | Responsibility |
|---|---|
| `rendering/resources/frame_allocator.c` | Reserve aligned producer spans and the sealed table suffix, initialize transfer tails and index instance reservations |
| `rendering/resources/upload.c`, `rendering/resources/registry.c` | Keep the original request log, freeze a stable producer permutation when needed, check ordered coverage and retire registrations |
| `rendering/compiler/{instances,compile,coalesce,emit}.c` | Join instance writers, freeze uploads and the live schedule, merge within intervals and emit T2 |
| `rendering/backend/{submit,validate}.c` | Check frozen requests before unmapping and transfer recording pins according to submission outcome |
| `rendering/backend/sdlgpu/{submit,replay}.c` | Own SDL mappings and fences and dispatch validated commands |
| `rendering/backend/vulkan/{device,submit,descriptors,replay}.c` | Keep slot mappings resident, bind uniform and storage descriptors, and synchronize transfers with vertex, index, indirect and shader reads |
| `rendering/resources/compute.c`, `rendering/backend/compute.c`, `rendering/backend/vulkan/compute.c` | Check and pin dispatch operands, register compute pipelines, validate commands and record Vulkan descriptors and queue barriers |

The public backends use one transfer buffer per slot and one slot partition in each vertex, index and storage buffer. Source offsets are local to the mapped slot. GPU offsets include the slot's base in the selected destination. The low-level GPU smoke test covers all three partitions with its 4,096-byte mapping. In slot zero the 1,024-byte vertex and 512-byte index partitions precede storage. Instance validation uses the recorded source offset.

```text
Byte offsets      Half-open ranges
Staging vertex    [0,60) vertices
Staging index     [1024,1030) indices  [1030,1032) zeros
Staging storage   [1536,1600) matrix  [1600,1616) instance record
Vertex GPU        [0,60) vertices
Index GPU         [0,6) indices  [6,8) zeros
Storage GPU       [0,64) matrix  [64,80) instance record
```

Here the staging high water is 1,616 B for 148 occupied bytes. Gaps never
transfer. Producer reservations assign both heads and log indices. Only
the coordinator can claim the sealed table suffix. The final claim certifies
its own count and byte extent. Other joins require both addresses checked.
Preserve ordering within each destination and keep the original logical
requests for validation.

The [private Vulkan placement controls](../vendor/vrx/README.md#native-vulkan)
can use separate coherent mappings for producers and generated tables.
Split physical transfers at route changes. Only entry values can publish
directly before submission. Fences protect each slot even with no native
copies.

### Scheduled buffer transfers

Entry uploads publish initial values and generated tables. Graph compilation
freezes one operation per live group. [Copies](../vendor/vrx/README.md#scheduled-copies)
can merge only within an eligible uninterrupted interval. A dispatch can
separate two copies even when there are no draws.

Before unmapping, submission checks the frozen operations independently
against T2 and pinned resources. Render groups must match work ID, draw
count and cumulative completed indexed inputs with no partial input.
Compare each emitted draw's effective vertex and index slices, strides,
counts, pipeline and material with its frozen selection. Compare the last
model push in the current pipeline and pass with each array draw's recorded
matrix, including draws that inherit it. A valid address can select the
wrong geometry across an overwrite, and the same address can be drawn with
the wrong transform.
[Compute checks](../vendor/vrx/README.md#compute-and-synchronization)
cover pipeline generation, group counts and storage slices.

For [CPU-generated indirect draws](../vendor/vrx/README.md#cpu-generated-indexed-indirect-draws)
an indexed packet carries an optional argument range. The graph records
an indirect read and orders it between producing and replacing writes.
The join resolves all workers' copies before resolving draw arguments.
The expanded group requires indirect fetch. The compiler freezes the CPU
source offset, destination slice and physical ordinal of each indirect draw.
Submission verifies T2's effective address and reconstructs the draw from
mapped words, including when a device copy separates source and output.
An indirect command cannot be silently merged, split or replaced by a
direct draw. Native replay consumes the validated buffer and offset.

For [GPU-generated draws](../vendor/vrx/README.md#compute-generated-indexed-draws)
the plan pairs the indirect command with its bounded record stream.
The vertex shader consumes only the prefix selected by the instance count.
Both reads constrain later writes. The compiler snapshots the candidate
selection and generated bindings independently of the emitted commands.
The device determines the actual count.

For a [compatible run](../vendor/vrx/README.md#compatible-indexed-runs)
the same read covers the count pair and the full command allocation.
The application packs geometry, declares one ordered stream and chooses
its execution mode from enabled features. Neither the compiler nor replay
searches arbitrary draws for compatible state. Relative first index selects
the mesh and first instance addresses a contiguous segment of the shared
record stream. Logical IDs come from that stream. T2 holds a 32-byte run
instead of a 16-byte single fetch. Submission checks the frozen range,
mode, both offsets, packed stride and maximum width before replay.
Application shaders own the device contents. The same allocation pin and
indirect stage protect the header and every argument through overwrite
and retirement. No host count or per-frame readback drives execution.

#### Visibility producers in the application

The [measured producers](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#prefix-scaling)
use the existing plan contract. Each view has its own versions. Only the
block-total range gets a successor version in the hierarchical case.
The map below shows data dependencies for one view. Render groups retain
their declared order and attachment effects even when no object passes.

```mermaid
flowchart LR
    U[Full payload and camera] --> C[Classify and rank within blocks]
    C -->|Local ranks| S[Stable scatter]
    C -->|Original block sums| S
    C -->|Hierarchical alternative| H[Scan block totals in place]
    H -->|Previous inclusive prefix| S
    S -->|Arguments and counts| I[Indirect fetch]
    S -->|Record prefix| V[Vertex reads]
    U --> V
    I --> D[Ordered draw]
    V --> D
    D --> R[Safe overwrite or fence retirement]
    S -->|Both overflow flags| A[Post-completion audit]
```

The producer selects the scan and command layout. A run ends at a state
or effect boundary. Compiler scheduling, independent validation and
backend synchronization apply to either producer. Direct paths require
no scan work, storage or runtime strategy selection.

SDL records separate copy, compute and render passes without destination
cycling. Vulkan makes transfer writes visible to indirect command reads
at the draw-indirect stage. A later transfer waits for prior indirect
fetches. Compute barriers already include that stage. Both backends use
a single queue. Cross-queue overlap and
asynchronous compute queues remain future work.

## Current renderer ownership

The [managed renderer](../vendor/vrx/README.md#managed-renderer) owns a stable frame, reusable T2 list and selected backend. The application chooses SDL GPU or native Vulkan and supplies the target settings, explicit order or recorded graph operations, shaders, layouts, material descriptions and optional executor. The [examples](../examples/) use this path. Low-level controls own the same components separately.

| Action | Managed renderer | Caller-owned frame |
|---|---|---|
| Begin explicit passes | `vrx_renderer_begin` | `vrx_frame_begin` |
| Begin fresh graph | `vrx_renderer_begin_graph` | `vrx_frame_begin_graph` |
| Begin retained choice | `vrx_renderer_begin_plan` | `vrx_frame_begin_plan` |
| Select recording worker | `vrx_renderer_encoder` | `vrx_frame_encoder` |
| Compile joined inputs | `vrx_renderer_compile` uses configured mode and executor | `vrx_frame_compile(frame, list, mode, executor)` |
| Submit or cancel | `vrx_renderer_submit` or `vrx_renderer_cancel` | `vrx_backend_submit` or `vrx_backend_cancel` |

Low-level begin follows `vrx_backend_begin`. Managed begin owns that step.
Encoders can declare roots and record commands. The renderer owns the
decision to finish or cancel the frame. Both paths use the same compiler.
A null executor runs inline. A supplied executor must have positive worker
count and a dispatch function. [Dispatch failure](../vendor/vrx/README.md#parallel-compilation)
joins outstanding jobs before rollback.

A [plan revision](../vendor/vrx/README.md#reusable-execution-plans) owns all
choices. Inspection pairs `vrx_plan_frame_acquire` with `vrx_plan_frame_release`.
Begin retains its own choice through sealed retries until the next successful
begin or teardown. The application can drop its revision reference with
`vrx_plan_release` after begin. The submitted bindings have their own
fence lifetime.

```mermaid
flowchart TD
    Setup[SDL GPU or Vulkan factory] --> Device{Supplied device?}
    Device -->|Yes| Borrow[Borrow claimed SDL device or Vulkan graphics queue]
    Device -->|No| Own[Create device for requested target]
    Borrow --> Init[Shared capability checks, registry, slots and recording arenas]
    Own --> Init
    Init --> Ready[Ready for setup or recording]
    Ready --> Register[Check queue and format and register another window]
    Register --> Ready
    Ready --> Close[Drain presentation and release one target]
    Close -->|Success or retained for retry| Ready
    Ready --> Copy[Copy persistent data with padded final word]
    Copy -->|Setup fence completes| Ready
    Copy -->|Submit or wait failed| Idle[Retain upload and destination until idle]
    Ready --> Begin[Retire previous slot bindings and open a frame with optional plan choice]
    Begin --> Record[Select encoders and record passes, graph roots or plan inputs]
    Record --> Join[Join all producers]
    Join -->|End or compile| Compile[vrx_frame_compile into owned list]
    Compile -->|End or submit| Validate[Shared T2 validation]
    Validate -->|Commands| Submit[Native replay and submission]
    Validate -->|Empty graph, release pins| Ready
    Submit -->|Submitted or skipped| Ready
    Join -->|Cancel and keep slot| Ready
    Compile -->|Cancel after failure| Ready
    Compile -->|Sealed retry| Compile
    Ready --> Drain[Cancel recording, drain presentation and wait for fences]
    Idle --> Drain
    Drain --> Free[Free registrations and storage]
    Free --> Release[Release owned targets and device]
```

The [SDL factory](../vendor/vrx/src/rendering/backend/sdlgpu/renderer.c) or [Vulkan factory](../vendor/vrx/src/rendering/backend/vulkan/renderer.c) passes the owned or borrowed device to the [shared renderer](../vendor/vrx/src/rendering/renderer.c). The [slot owner](../vendor/vrx/src/rendering/backend/submit.c) releases acquired resources in dependency order, closing an owned device last even on partial setup. Failed teardown waits retain ownership for retry. Managed end cancels a still-mapped frame if compilation or validation fails. Explicit calls leave that decision to the caller. Both use the following slot transitions.

### Current transient storage

[Plan definitions](../vendor/vrx/include/vrx/vrx_plan.h) mark produced
slots that VRX owns. The [plan compiler](../vendor/vrx/src/rendering/compiler/execution.c)
unions all live source intervals of each slot, including preserved regions,
and expands each interval to cover its physical passes. Each pass names
one attachment. Zero selects the frame target and positive indices select
transient declarations. Loads and terminal versions are checked per target.

[Resources](../vendor/vrx/src/rendering/resources/transient.c) bind whole objects
after the join, once per compilation. A buffer can grow without moving
an earlier submission. Images require matching dimensions and format.
Logical handles stay distinct across reuse, so the existing frozen checks
still distinguish the two uses. A culled slot participates in declaration
validation but cannot be bound in T2.

```mermaid
flowchart TD
    Start[Frame slot available after successful wait] --> Sizes[Resolve declared sizes and active prefixes]
    Sizes --> Active{Any live use?}
    Active -->|No| Skip[Validate declarations without native storage]
    Active -->|Yes| Plan[Group compatible intervals with strict separation]
    Plan --> Match[Match available capacity and replace obsolete allocations]
    Match --> Logical[Bind distinct generation and slot identities]
    Logical --> Replay[Validate frozen commands and replay ordered passes]
    Logical -->|Cancel| Available[Keep pooled capacity or free independent storage]
    Replay -->|Skipped or abandoned| Available
    Replay -->|Successful submit| Publish[Expose only terminal results]
    Replay -->|Partial or unfenced| Hold[Retain without publication]
    Publish --> Done[Complete outside readers and wait for slot fence]
    Hold -->|Fenced| Done
    Hold -->|Unfenced| Drain[Block use until teardown and device idle]
    Done -->|Successful wait| Available
    Available --> Start
```

SDL orders uses of one native object through separate passes without
cycling. Vulkan reuses buffers with transfer and dispatch dependencies.
For disjoint identical images the [native allocator](../vendor/vrx/src/rendering/backend/vulkan/target.c)
binds alias-capable images to one allocation. [Replay](../vendor/vrx/src/rendering/backend/vulkan/replay.c)
orders attachment writes before the next image's initial layout transition.
Exported images finish in transfer source layout. See the [output lifetime
contract](../vendor/vrx/README.md#transient-ownership-and-pooling).

### Native Vulkan target lifecycle

The [Vulkan backend](../vendor/vrx/README.md#native-vulkan) keeps command pools, staging, dynamic uniforms and descriptor sets per slot. The [validator](../vendor/vrx/src/rendering/backend/validate.c) counts uniform writes and bounds material indices from the actual commands. The [descriptor pool](../vendor/vrx/src/rendering/backend/vulkan/descriptors.c) is reset only after slot completion. Each immutable material selects the layout for its sampler count. A pass transition orders earlier attachment writes before the next load.

```mermaid
flowchart TD
    Ready[Validated slot] --> Uses{Required destinations}
    Uses -->|Offscreen or no frame color| Render
    Uses -->|Windows| Next{More used windows?}
    Next -->|Yes| Size{Drawable extent?}
    Size -->|No| Next
    Size -->|Yes| Change{Resize or stale swapchain?}
    Change -->|Yes| Rebuild[Drain previous presents and replace this swapchain]
    Change -->|No| Acquire[Acquire with window and slot semaphore]
    Rebuild --> Acquire
    Acquire -->|Out of date| Next
    Acquire -->|Failed| Fail[Record failure and continue]
    Fail --> Next
    Acquire -->|Acquired| Save[Keep image and its present semaphore]
    Save --> Next
    Next -->|No| Any{Any acquired?}
    Any -->|No| Skip[Fence empty submission or return acquisition failure]
    Any -->|Yes| Render[Upload once and replay available passes in order]
    Render --> Submit[Submit with slot fence and signal each rendered image]
    Submit -->|Offscreen or no frame color| Done[Retain slot storage]
    Submit -->|Windows| Present[Present each image even if another present fails]
    Present -->|Stale or failed| Dirty[Recreate affected swapchains on next use]
    Present --> Done
    Submit -->|Failed| Block[Block reuse and drain all abandoned acquires at teardown]
```

## Current frame lifecycle

Each state describes one frame slot. A new recording generation begins after the previous submission for that slot completes. The [backend contract](../vendor/vrx/README.md#frame-lifecycle) covers failure handling and finalization.

```mermaid
stateDiagram-v2
    [*] --> Available
    Available --> Mapped : Wait for fence and map staging
    Mapped --> Recording : Claim generation and establish declarations or plan choice
    Mapped --> Available : Cancel
    Recording --> Available : Join and cancel
    Recording --> Recording : Reject invalid compile options before sealing
    Recording --> Sealed : Join and start compilation
    Sealed --> Sealed : Join jobs and roll back on failure
    Sealed --> Available : Cancel
    Sealed --> Frozen : Assign tables, join writers and freeze operations and draw selections
    Frozen --> Sealed : Join failed emission and roll back tables and operation order
    Frozen --> Frozen : Join writers and publish ordered commands
    Frozen --> Sealed : Recompile identical producer inputs
    Frozen --> Frozen : Validation fails while mapped
    Frozen --> Available : Cancel
    Frozen --> Validated : Check coverage and bindings then revoke writer access
    Validated --> Available : Culled graph or hard failure before submission
    Validated --> InFlight : Fence successful or partial replay and retain pins
    Validated --> InFlight : Fence empty submission and drop all skipped work pins
    InFlight --> Available : Wait for fence and retire references including table readers
    Validated --> Blocked : No completion token after submission
    Blocked --> [*] : Finalize after device idle
```

Sealing survives compilation failure. A retry preserves producer reservations
and pins, then rebuilds the schedule and tables under a new revision.
Explicit frames execute shared uploads once and skip each unavailable
window's passes. When every requested image is unavailable, the backend
fences an empty submission and reports `VRX_FRAME_SKIPPED`. A graph has
one presentation target and skips all effects and exports together in that
case. Graph submission returns false. Target-free work bypasses acquisition. Partial replay and
post-submit failures keep references until the fence. See the [native target
lifecycle](#native-vulkan-target-lifecycle) for presentation completion.

## Current buffer lifecycle

This diagram applies to persistent buffers, imported buffers and managed bindings. The [binding pools](../vendor/vrx/src/rendering/resources/bindings.c) each hold 256 live identities. Recording checks full identities before compacting pipeline and material indices into T1. The immutable backend views remain available for pinned slots and submission checks the pin bits. Each submitted slot retains the actual pipeline and copied material bindings. Texture and sampler objects remain borrowed. Release immediately invalidates the handle for new recordings. A slot can be reused with a new generation while an older submission still holds the original allocation.

```mermaid
stateDiagram-v2
    [*] --> Registered : Create or import
    Registered --> Registered : Record and pin for the frame
    Registered --> Pinned : Clear live identity and keep pinned allocation
    Registered --> Detached : Clear live identity without recording pins
    Pinned --> Detached : Submit or drop recording pins
    Detached --> Retained : Outstanding submission references
    Detached --> Retired : No outstanding references
    Retained --> Retired : Last referencing fence completes
    Retired --> [*] : Free owned storage or forget borrowed objects
```

The validator collects both copy endpoints, compute pipeline and buffer bindings, and actual graphics bindings from T2. Naming resident operands pins the buffers. Compilation checks the selected copy and compute ranges and pins compute pipelines. Only validated live bindings move to the submission fence. A culled graph releases all recording pins without target acquisition or slot rotation. The slot becomes reusable at **Detached**. Sealing and recompiling leave frame pins intact. The external owner keeps imported storage alive through completion. The [frame partitions](#current-upload-path) remain registry-owned across submissions. Dynamic slices expire with their recording generation. See [resource identity and ownership](../vendor/vrx/README.md#resource-identity-and-ownership).

The [incremental update path](../vendor/vrx/README.md#incremental-gpu-table-updates)
uses the same lifecycle for each destination. Encoder zero packs changed
pages or scatter records without a worker-side run list. The registry
associates the proposed revision with the recording. Only complete submission
of all declared writes preserves that revision. The next update needs an
exclusive allocation after retirement. Other writes invalidate the baseline.
The graph orders partial writes by address before projecting gaps. Only
guaranteed writes of a sole child can exclude the inherited reads that
were projected through that child.

## Dependency and header rules

- Keep `src/work/` independent of `rendering/` and `core/`. Its only public include is `vrx/vrx_work.h`. Rendering constraints may include `work/graph/` and the rendering compiler may include `work/scheduling/`. Keep `work/compiler/` private to the portable implementation and its tests and probes.
- Keep application contracts under `include/vrx/` and expose portable operations through `include/vrx.h` and native setup through separate headers such as `include/vrx/vrx_sdlgpu.h` and `include/vrx/vrx_vulkan.h`. Keep module-private headers beside their implementation. Place shared private contracts such as `src/rendering/vrx_t2.h` outside the public include tree.
- Recording produces packets without calling the scheduler or backend. Graph analysis accepts expanded declarations without depending on compiler internals. The compiler consumes the live order alongside sealed packets.
- Resource management owns handle validity, ranges and retirement policy. Backend-specific allocation, mapping and completion operations use a narrow backend interface. Keep SDL and Vulkan types out of portable modules.
- The compiler emits T2 using declared backend capabilities. Replay reads the same command definitions without importing compiler algorithms. This keeps ordering decisions testable without GPU execution.
