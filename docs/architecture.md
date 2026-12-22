# VRX architecture

The [roadmap](../TODO.md) assigns each migration to a milestone. The [library README](../vendor/vrx/README.md) describes the current API.

## Repository dependencies

Arrows point to code used at build time. VRX and its tests can be built from
the package alone. Examples use the public API. Only experiments that inspect
internal state need private headers. Example pipeline setup and shader assets live
in `support/rendering/` so neither examples nor benchmarks own the other.

```mermaid
flowchart TD
    Examples[examples] --> API[VRX public API]
    Examples --> Rendering[Shared rendering assets]
    Tests[VRX tests] --> Fixtures[VRX test support]
    Tests --> API
    Tests --> Private[VRX private contracts]
    Benchmarks[benchmarks] --> Fixtures
    Benchmarks --> Rendering
    Benchmarks --> API
    Benchmarks --> Private
    Benchmarks --> Probes[Benchmark support]
```

## Target layout

The following tree shows the target layout under `vendor/vrx/`. File names illustrate where responsibilities belong. Introduce files when the implementation needs them.

```text
include/
  vrx.h
  vrx/
    vrx_frame.h       vrx_encoder.h    vrx_pass.h      vrx_phase.h
    vrx_resource.h    vrx_buffer.h     vrx_texture.h   vrx_geometry.h   vrx_logical.h   vrx_graph.h   vrx_compute.h
    vrx_renderer.h     vrx_backend.h    vrx_sdlgpu.h    vrx_vulkan.h    vrx_pipeline.h
src/
  recording/    encoder.c   logical.c   stream.c     arena.c
  compiler/     compile.c   schedule.c   graph.c   validate.c   sort.c       batch.c   instances.c   coalesce.c   emit.c
  resources/    registry.c  bindings.c  compute.c  versions.c   upload.c     frame_allocator.c      retirement.c   transient.c
  graph/        graph.c     dependencies.c   execution.h    lifetime.c
  renderer.c
  backend/      device.h    internal.h   compute.c   submit.c    validate.c
    sdlgpu/     renderer.c   submit.c     replay.c
    vulkan/     device.c     target.c     renderer.c   descriptors.c   compute.c   submit.c   replay.c
  vrx_t2.h      t2.c
```

## Target system architecture

Arrows show data and control flow. The explicit sequence, worker path and [logical declarations and graph analysis](#current-logical-declarations) are implemented. The compiler executes scheduled render groups, device copies and buffer compute dispatches on one queue. [Temporal scheduling](#target-temporal-scheduling) is an optional experiment after persistent descriptions.

```mermaid
flowchart TD
    App[Application or ECS] --> Workers[Worker encoders]
    App --> Sequence[Explicit pass sequence]
    App -->|Optional synchronous executor| Compiler
    App --> Logical[Versioned T0 declarations]
    Logical --> Graph[Optional render graph analysis]
    App -.-> Requests[Persistent update requests]
    Requests -.-> Selection[Choose updates and completed versions]
    Resources -.->|Valid retained results| Selection
    Selection -.->|Selected producers and inputs| Logical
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
```

## Target temporal scheduling

[Milestone 8C](../TODO.md#8c-evaluate-temporal-scheduling-and-frame-budgets) evaluates whether VRX can use application priorities to spread optional work across frames. The current renderer executes an explicit sequence or a render graph. Its [phase policies](../vendor/vrx/README.md#ordering-and-reference-execution) only govern ordering within that frame.

| Application permission | When the budget is tight |
|---|---|
| Required, the default | Schedule the work and every dependency needed by its readers. Report any budget overrun. |
| Skippable contribution | Omit this frame's contribution if no required reader or effect depends on it. The request expires with the frame. |
| Deferrable update | Keep the request pending. Each current reader must accept a valid retained version or receive a fresh result. |

For example, the main view can sample a completed minimap texture while its refresh waits. The composition draw still runs each frame. Skipping that draw after clearing the target would remove the minimap.

**Selection.** The application identifies a logical update and declares which newer requests can supersede it. A deadline limits how long the request may wait. Each reader independently bounds the age of its input, measured from the frame whose data produced it. Reuse and late completion do not reset age. A missing, invalidated or expired result forces a fresh producer for a required reader. If execution fails, report failure and leave the invalid result unavailable.

Resolve these requirements across all readers before spending the remaining budget. Include the cost of prerequisites and count shared producers once. Priority only ranks legal choices. It cannot change painter order, cross a side effect or discard a required write. Use the selected versions to determine live work and verify the resulting accesses against recorded bindings. Compare estimated CPU and GPU demand separately because execution can overlap.

**Ownership.** Retain logical descriptions, pending request identities and versioned outputs. Record fresh T1 packets and compile fresh T2 commands using the current frame's inputs, slots and pins. Only successful completion makes a produced version eligible for reuse in later frames. Reject obsolete completions after invalidation or replacement. Keep each allocation alive until its last in-flight reader or writer retires, even after a newer version becomes available. See the [current frame lifecycle](#current-frame-lifecycle).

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
    Recording[recording] --> Packets[T1 packet definitions]
    Recording --> Resources[resources]
    Compiler[compiler] --> Packets
    Compiler --> Resources
    Compiler --> Graph[graph analysis API]
    Compiler --> T2[Private T2 definitions]
    Compiler --> Device[Device limits, material views, clock and allocation API]
    Resources --> Device
    Recording --> Logical[Logical work and access contracts]
    Graph --> Logical
    Graph --> Resources
    SDL[backend/sdlgpu] --> T2
    SDL -->|Setup| Renderer
    SDL -->|implements| Ops
    SDL -->|implements| Device
    Vulkan[backend/vulkan] -->|Setup| Renderer
    Vulkan -->|implements| Ops
    Vulkan -->|implements| Device
    Vulkan --> T2
```

## Target compilation pipeline

Join producers before gathering packets. Resolve legal pass order before sorting within phases. Strict phases still allow adjacent batches that preserve observable order. The compiler uses the explicit sequence or the live graph schedule. Physical pass merging remains future work.

```mermaid
flowchart TD
    Gather[Gather keys and phase counts in worker order] --> Validate[Validate contiguous ranges against one pinned snapshot and join]
    Validate --> Schedule[Schedule live work]
    Schedule -->|Copies and compute| Positions[Pin buffers and pipelines at each operation index]
    Positions --> Copies
    Schedule -->|Render work| Partition[Partition by phase and ordering boundary]
    Partition --> Policy{Phase policy}
    Policy -->|Strict| Keep[Preserve logical sequence]
    Policy -->|Sorted| Sort[Sort by phase key]
    Policy -->|Order independent| Bin[Group by compatible state]
    Keep --> Batch[Batch compatible draws]
    Sort --> Batch
    Bin --> Batch
    Batch --> Plan[Join phase jobs and reserve ordered table storage]
    Plan --> Selections[Snapshot ordered indexed inputs and render group boundaries]
    Selections --> GatherData[Fill disjoint instance ranges and join before freeze]
    GatherData --> Copies[Coalesce dependency-safe copies]
    Copies --> Emit[Encode ordered T2 inline or in disjoint byte ranges]
```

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
    Index --> Uses[Expand ranges and stage intents per work group]
    Views[Geometry, portable material views and attachments] --> Uses
    Prefix[Capacity, count and overflow contract] --> Uses
    Uses --> Result[Logical groups, edges and roots]
    Result --> Gaps[Project preserved buffer ranges onto previous versions]
    Gaps --> Coverage[Check disjoint producers and exact read coverage]
    Coverage --> Data[Add producer edges and required order]
    Data --> Validate[Check the entire logical graph for cycles]
    Validate --> Live[Follow producer edges backwards from outputs and effects]
    Live --> Sequence[Preserve order across culled groups]
    Sequence --> Storage[Constrain live writers and readers of shared storage]
    Storage --> Schedule[Schedule the smallest ready work ID or report a cycle]
    Schedule -->|Public analysis| Pairs[Live groups and sorted pairs with combined reasons]
    Schedule -->|Compilation| Steps[Live group indices and copy merge boundaries]
    Steps --> Execute[Lower live renders, copies and dispatches in order]
```

| Implemented code under `vendor/vrx/src/` | Responsibility |
|---|---|
| [recording/logical.c](../vendor/vrx/src/recording/logical.c) | Index names before expanding accesses, require explicit load inputs, isolate effects and check bounded reads |
| [graph/dependencies.c](../vendor/vrx/src/graph/dependencies.c) | Trace inherited byte ranges, prove coverage per version, identify roots and order overlapping uses of a backing allocation |
| [graph/graph.c](../vendor/vrx/src/graph/graph.c) | Validate cycles, retain required producers, preserve group order and compute one deterministic live schedule |
| [graph/execution.h](../vendor/vrx/src/graph/execution.h) | Give the compiler the scheduled group indices and explicit copy boundaries without publishing dependency pairs |
| [resources/versions.c](../vendor/vrx/src/resources/versions.c), [geometry.h](../vendor/vrx/src/resources/geometry.h) | Check containment, backing identity, subresource intersection and shared geometry layout |
| [resources/bindings.c](../vendor/vrx/src/resources/bindings.c) | Keep copied portable views with each managed registration through retirement |
| [resources/upload.c](../vendor/vrx/src/resources/upload.c) | Describe a joined host request or a frozen upload in the [original log](#current-upload-path) with its slot, generation, revision, useful bytes and initialized tail |

The [graph API](../vendor/vrx/README.md#dependencies-and-liveness) first matches accesses by version, even before allocation. Disjoint producers let the graph sum their intersections with each read. A complete image read requires coverage of the mip and layer rectangle for each selected aspect. The [visibility fixture](../vendor/vrx/tests/support/variable_work.h) selects both a count and a guarded prefix. Their producer stays live even without a draw because the overflow flag is observable.

A [partial update](../vendor/vrx/README.md#scheduled-copies) names the previous version of the same buffer extent. Analysis visits descendants before their parents. For each read or root it intersects the requested range with the new writes in offset order. Only uncovered fragments propagate to the parent. This preserves the dependencies of untouched bytes and allows a completely superseded producer to disappear.

Different versions can share backing storage. The graph compares live uses by allocation and subrange after culling. An earlier writer and each reader of the overwritten region must precede reuse. An initialized input is available at entry and a rooted output must survive through exit. Ambiguous overwrites fail. A second topological traversal includes the storage constraints. The result retains logical pass, phase and group identities.

The public query sorts live dependencies and combines reason bits per pair. The [compiler](#current-recording-and-ordering) takes the same live order. Before releasing adjacency, analysis marks each copy with an outgoing order edge to live work, including paths across culled groups. Lowering uses those marks to end copy merges. Explicit frames skip analysis.

## Current recording and ordering

The [explicit frame API](../vendor/vrx/README.md#frame-lifecycle) accepts a sequence of logical passes. Array position specifies order. IDs address declarations, including out-of-order IDs. A zero-initialized phase preserves painter order. The [ordering contract](../vendor/vrx/README.md#ordering-and-reference-execution) defines depth, state and effect semantics.

```mermaid
flowchart TD
    Begin[Claim generation and copy explicit passes or index graph work IDs] --> Pin[Check live identities and pin buffers and managed bindings]
    Pin --> Workers[Write typed packets into exclusive arenas]
    Workers --> Join[Application joins producers]
    Join --> Seal[Compiler seals packets and producer reservations]
    Seal --> Gather[Gather references, state keys, group counts and layout facts in worker order]
    Gather --> Resolve[Snapshot resources, device limits and typed coverage once]
    Resolve --> Validate[Validate contiguous arena slices concurrently or inline]
    Validate --> Reduce[Join and compare shared geometry proofs]
    Reduce --> Spans[Prefix group counts and scatter only if interleaved]
    Spans -->|Explicit phases| Jobs[Assign disjoint phase spans to ordering jobs]
    Spans -->|Graph groups| Match[Match each packet to its sequence, bindings and selected instance read]
    Match --> Schedule[Build live schedule and check selected attachment versions]
    Schedule -->|Live copies and dispatches| Device[Pin operands and record each operation in schedule order]
    Device --> Copies
    Schedule -->|Live render groups| Physical[Give each group one physical pass and phase]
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
    Ordered --> Batch{Join ordering and batch by interval proof}
    Batch -->|Optimized and eligible| Runs[Cut adjacent state runs at the instance limit]
    Batch -->|Otherwise| Full[Check compatibility and plan individual or split draws]
    Runs --> JoinPlans[Join batch jobs and consume plans in scheduled order]
    Full --> JoinPlans
    JoinPlans --> Allocate[Reserve one aligned suffix and assign ordered table requests]
    Allocate --> Snapshot[Save ordered indexed inputs and cumulative counts per graph group]
    Snapshot --> Instances[Gather into disjoint table ranges]
    Instances --> Copies[Join writers, freeze operations and plan physical copies]
    Copies --> PolicyT2{Planned draws and workers}
    PolicyT2 -->|Small| Inline[Encode once with checked growth]
    PolicyT2 -->|Large| Cuts[Cut after draws and save operation cursor and inherited bindings]
    Cuts --> Size[Count exact bytes per range and join]
    Size --> Prefix[Check prefix sums and reserve once]
    Prefix --> Write[Write bounded disjoint ranges and join]
    Write --> Publish[Publish ordered bytes and counts]
    Inline --> Publish
    Size -->|Failure| Fail
    Write -->|Failure| Fail
    Prefix -->|Overflow or exhaustion| Fail
    Publish --> Check[Validate T2, coverage and group boundaries while mapped]
```

| Current module under `vendor/vrx/src/` | Responsibility |
|---|---|
| `recording/encoder.c`, `recording/packet.h` | Index graph names or copy explicit passes, pin resources and write declaration indices in typed packets |
| `compiler/schedule.{c,h}` | Own compiler references, workspace and phase offsets. Partition into contiguous declaration ranges |
| [compiler/graph.c](../vendor/vrx/src/compiler/graph.c) | Match group sequences, selections and effect declarations. Resolve color loads, assign live spans and place pinned copies and dispatches in dependency order |
| `compiler/sort.c` | Prove uniqueness by strict increase, dense placement or sparse radix. Order legal intervals with stable radix over varying digits |
| `compiler/compile.c`, `compiler/plan.h` | Seal inputs, assign separate spans, choose inline or synchronous dispatch per stage, join before assembly and roll back failed compilations |
| `compiler/validate.c` | Check immutable geometry, instance limits and producer coverage on gathered references before phase partitioning |
| `compiler/batch.c` | Cut adjacent runs at the device limit using proven state keys or complete packet comparisons |
| `compiler/instances.c` | Reserve generated tables together, snapshot ordered inputs and group boundaries, assign one request per indexed draw and fill disjoint records |
| `compiler/coalesce.c`, `compiler/emit.c` | Materialize physical copies, then encode T2 with pass-local bindings and optional parallel sizing and writes |
| `vrx_t2.h`, `t2.c`, `attachment.h` | Share private opcodes, operand layouts, sizes and legal attachment operations |
| `renderer.c` | Own recording, compiler settings, commands, managed registrations and setup uploads |
| `backend/device.h`, `backend/internal.h` | Expose device limits, the host clock, allocation operations, opaque material equality keys and the native execution contract |
| `backend/submit.c`, `backend/validate.c` | Validate frozen T2, manage slots and retire references for both entry points |
| `backend/sdlgpu/` | Own or borrow the SDL device, register native resources, map transfers, replay and report completion |
| `backend/vulkan/` | Own or borrow the Vulkan device and offscreen image, manage swapchains, allocate buffers and descriptor sets, replay and fence work on one queue |

```text
Worker arena, repeated per draw
  16 B header   sequence:u32 depth:u32 group:u16 pipeline:u16 material:u16 tag:u8 flags:u8
  payload       indexed:64 B or array:120 B
  indexed       geometry:48 B | offset, bytes, count:u32 | owner:30 bits + flags:2 bits
Compiler reference on x86-64
  16 B          packet pointer | state:u32 and sequence:u32 packed into a u64
                live key for state/depth, interval end and state proof in idle scratch
Phase plan on x86-64
  64 B          entry and scratch spans | order | result vector | combined count | table bytes and count
  20 B per draw first, end, skipped instances, emitted instances, request index:u32
  16 B per live indexed input   owner + ID mode | count | first byte offset | sequence
  16 B per instance in storage   payload byte offset | sequence or zero | local ID or zero | zero
```

For [graph frames](../vendor/vrx/README.md#graph-compilation) the header indexes the work table. At producer join the compiler checks the complete recording in logical sequence, including culled groups. The [graph schedule](#current-logical-declarations) fixes live order before physical phase assignment. The compiler copies only live references to the other span and rebuilds offsets. An intervening pass, copy or dispatch can separate two groups belonging to the same phase. They can never sort or batch together. Each load names the version currently stored on the single frame color target.

Each plan references an ordered half-open packet range. Its first packet supplies immutable bindings. The skip and count select a subrange of the expanded instances. This lets a split start partway through a packet. [Shader permissions](../vendor/vrx/README.md#draw-contract) govern both splitting and combining. Only ordered assembly writes shared allocation heads or publishes the T2 list. A phase job writes exclusively to its own span and result vector. The [executor contract](../vendor/vrx/README.md#parallel-compilation) lets applications reuse joined producer threads. The [planning tests](../vendor/vrx/tests/planning.c) rotate assignments and delay a worker, including on failure. There is no process-global pool. The coordinator joins the entire dispatch before reading results or reclaiming reservations.

Validation and instance jobs divide the packet count into up to eight contiguous slices. Validation reads the original arena order. Instance generation uses the same range arithmetic on the ordered phase spans after allocation. When all packets are indexed and have one validated instance, ordered packet rank gives the exact output rank. Jobs write from the first request of each nonempty phase and can cut through a long batch even with depth sorting or different meshes. Otherwise the job containing a batch’s first packet owns all its records, including splits. This can leave imbalance on variable-size inputs. The first owned general batch is found by binary search. No shared cursor advances during gathering.

The [emitter](../vendor/vrx/src/compiler/emit.c) uses one encoding walk for inline growth, exact counting and bounded writes. The [measured policy](benchmarks/emission.md#parallel-emission) selects by planned draw count and worker budget. Each interior cut is immediately after a draw, before any following pass transitions. Its cursor points to the next batch in that phase, possibly one past the end. The previous packet and immutable sampler count fully describe the established bindings. A change of pipeline or layout invalidates the snapshot. The first range owns the upload prefix and all operations through the first pass begin. Each cut saves the next operation index. The range after a pass’s last draw owns that pass end, following device copies, dispatches and any empty passes up to the next draw. The last range emits all trailing operations.

Each sizing job counts exactly the same opcodes it will write. After the join, the coordinator computes checked exclusive byte offsets and reserves once. Writers have private counters and no authority to grow the list. Each must finish at its assigned end. The coordinator joins, reduces counts and publishes the length. Any failed dispatch joins all started jobs before rollback. The inline path can grow at any command and requires no counting pass.

Ordering and batching stripe whole phases by physical index. The [measured thresholds](benchmarks/parallelism.md#dispatch-thresholds) use packets outside the largest stripe as an estimate of work that can overlap. A batch job builds counters in a local copy of the plan and publishes the vector and its ownership even on failure. The scheduler, validation reduction and allocation heads stay on the calling thread.

The buffer registry keeps 32 live identities for recording. A released handle disappears from that table immediately, even when a pin retains the allocation. The registry snapshots the original handles and immutable descriptors of frame buffers and pinned allocations at compilation and again at submission. The encoder checks the sole legal instance buffer before replacing its handle with the frame identity implicit in T1.

The compiler validates each gathered reference once in worker arena order. Each worker can reuse an exact geometry match, including both generations and both slice lengths. Dynamic geometry needs useful producer coverage. For indexed inputs the worker resolves the pipeline and checks the full instance slice within a single reservation. An allocation supplies a one-based owner index into the sealed layout and request log. The storage handle supplies the generation. The compiler and submission validator each cache the last owner's bounds until the pipeline changes. Both check every address relative to the reservation origin, including cache hits. The graph selects the count times the declared stride and compilation checks that stride against the pipeline.

A separate traversal of the ordered live packets retains the intended selections on the CPU. Submission advances through them across combined and split draws, checking actual payload offsets, sequence, local ID and zero fields before unmap. A valid record elsewhere in the same reservation cannot replace a selected one. Copy and compute operations can replace the selected bytes without changing their owner.

Gathering also counts phases when there are several. It records whether the original order already follows the schedule. Validation always sees the unpermuted references. Interleaved inputs need one stable backward scatter using the prefix ends. Each phase owns two equal, disjoint slices of the reference arrays. The phase plan selects the live slice after placement and radix passes. A sorted subinterval must stay in the phase’s live slice.

The low 32 bits of the gathered key establish unique sequence across all workers in a phase. A strict increase proves uniqueness immediately. Otherwise the compiler removes common low bits to compute an exact rank relative to the minimum ID. When the span fits exactly, a cleared slot per rank detects collisions. Sparse ranges use stable radix and adjacent comparisons. The upper 32 bits hold pipeline and material. With zero depth the compiler can use them directly. A boundary stays in effect even if its first draw moves.

Optimized state runs require identical indexed geometry and batchable flags, one instance per packet and zero depth within the ordered interval. Validation proves geometry within each slice by tracking the last cache miss. Reduction compares the first geometry of each uniform slice. Gather supplies layout and depth facts. If the frame proof fails, a phase without cuts can check its own packets before sorting. With cuts, check the individual logical intervals after sequence ordering. Effects stay isolated even when the frame proof succeeds.

Each ordered interval publishes its exclusive end and eligibility at its first offset in the unused span. Radix scratch for subsequent intervals starts at their own offsets. The batch job consumes these descriptors and compares adjacent state keys or the full packet fields up to each end. Both paths enforce the instance limit. Keys never appear in T1. A phase transition stops batching and can retain compatible bindings. The current backend supports one frame color target. All phases of one explicit pass share its attachment operations. An explicit load requires a stored result.

## Current upload path

Explicit frames keep one upload interval before rendering. Graph frames use the same interval for entry values and generated tables. Device copies, dispatches and render groups follow the live schedule. The [allocation contract](../vendor/vrx/README.md#frame-allocation) defines the byte budgets and alignment.

```mermaid
flowchart TD
    Slot[Wait for slot fence and grant writer mappings] --> Layout{Staging covers all GPU partitions?}
    Layout -->|Yes| Mirror[Mirror destination offsets per usage]
    Layout -->|No| Shared[Use one shared source cursor]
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
    Batch --> Tables[Check counts and bytes then reserve the aligned suffix once]
    Tables --> Inputs[Retain ordered indexed inputs and cumulative counts per graph group]
    Inputs --> LogTables[Log each indexed table in scheduled order]
    LogTables --> Fill[Write records using assigned source spans]
    Fill --> Writers[Join all instance writers]
    Writers --> Mode{Upload policy}
    Mode -->|Reference or shared source| Original[Keep reservation order]
    Mode -->|Optimized with partitions| Group[Stable producer order by buffer then generated tables]
    Original --> Freeze[Freeze upload log, operation order and revision]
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
    Inputs -->|Independent selections and group boundaries| Check
    Freeze -->|Exact required coverage| Check
    Check -->|Valid| Unmap[End writer access and acquire a target only for rendering]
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
| `resources/frame_allocator.c` | Reserve aligned producer spans and the sealed table suffix, initialize transfer tails and index instance reservations |
| `resources/upload.c`, `resources/registry.c` | Keep the original request log, freeze a stable producer permutation when needed, check ordered coverage and retire registrations |
| `compiler/{instances,compile,coalesce,emit}.c` | Join instance writers, freeze uploads and the live schedule, merge within intervals and emit T2 |
| `backend/{submit,validate}.c` | Check frozen requests before unmapping and transfer recording pins according to submission outcome |
| `backend/sdlgpu/{submit,replay}.c` | Own SDL mappings and fences and dispatch validated commands |
| `backend/vulkan/{device,submit,descriptors,replay}.c` | Keep slot mappings resident, bind uniform and storage descriptors, and synchronize transfers with vertex, index and shader reads |
| `resources/compute.c`, `backend/compute.c`, `backend/vulkan/compute.c` | Check and pin dispatch operands, register compute pipelines, validate commands and record Vulkan descriptors and queue barriers |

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

The [private Vulkan experiment](../vendor/vrx/README.md#native-vulkan) also supports different writer mappings for storage producers and the generated suffix. Setup requires mirrored source partitions and selects coherent memory for each mapped allocation. The resource plan records slot-relative pointers while Vulkan owns their buffers. Only frame storage can select a mapped GPU destination. Publication follows successful validation. A T2 upload crossing the producer high water splits there when the routes differ. No validated span crosses an unowned gap. Direct writes use the selected slot in the destination and finish before queue submission. Cancellation discards their logical contents. Slot fences cover every source and destination, including submissions with zero native copies.

The staging high water in this example is 1,616 B. Occupied staging is 148 B. Unused partition space never enters a transfer. Each block element owns its four-byte-rounded transfer extent. A stride gap is outside that extent. The producer lock assigns both heads and log indices. After sealing, only the coordinator can claim capacity. It checks the combined table count and byte extent before advancing either aligned head. The compiler records each table separately, advancing source and destination by whole 16-byte records. The allocator records the final claim's request count and length. Only that claim can use its first table offsets and exact total length. Earlier reservations need both addresses checked at every join. This excludes the gap before the first record. The backend still consumes the whole logical log and checks each table against its draw. Producer join publishes the disjoint writes. The compiler can change transfer order between distinct buffers because the three frame resources cannot alias and share one pre-render interval. It preserves order inside each buffer, including overlapping writes. The storage suffix follows scheduled draw order. The backend checks the frozen mapping while separately looking up tables in the original log.

### Scheduled buffer transfers

The entry log publishes initial values and generated tables. A separate frozen array holds one entry per live group in graph order. Each [copy](../vendor/vrx/README.md#scheduled-copies) keeps its exact operands. The first request of a merged run records the emitted length and the others keep their original ranges for validation. Only consecutive eligible copies can join. A dispatch between adjacent updates prevents merging even with no renders. A graph pass begin carries the work ID so the validator can distinguish groups with equal attachment actions and draw counts.

Each scheduled render also stores the exclusive end of its [indexed selections](../vendor/vrx/README.md#draw-contract). The compiler walks the ordered live packets and counts each indexed input once, regardless of how many physical draws consume it. At group end the validator checks the planned draw count and the number of completed inputs and requires the local instance counter to be zero. A valid address can refer to a different version across a copy or dispatch, so these checks run before unmap.

Each [dispatch](../vendor/vrx/README.md#compute-and-synchronization) freezes a pipeline generation, group counts and storage slices. Submission walks the frozen sequence independently of T2, checks the operands against pinned resources and rejects missing, moved or extra operations before unmapping. The plan needs no application declarations after compilation. The explicit frame path retains its upload prefix and ordinary pass encoding.

SDL GPU uses distinct copy, compute and render passes in one command buffer with destination cycling disabled. Vulkan orders transfers against preceding transfers and graphics fetches. Before each dispatch, a queue barrier waits for earlier readers and makes transfer and shader writes visible to compute. Afterward, shader writes become visible to transfers, indirect reads and graphics fetches. The next dispatch supplies the compute-to-compute barrier. These dependencies cover earlier submissions and also serialize independent operations. Only entry uploads may take a mapped route. Native indirect commands and cross-queue execution remain future work.

## Current renderer ownership

The [managed renderer](../vendor/vrx/README.md#managed-renderer) owns a stable frame, reusable T2 list and selected backend. The application chooses SDL GPU or native Vulkan and supplies the target settings, explicit order or graph declarations, shaders, layouts, material descriptions and optional executor. The [examples](../examples/) use this path. Low-level controls own the same components separately.

```mermaid
flowchart TD
    Setup[SDL GPU or Vulkan factory] --> Device{Supplied device?}
    Device -->|Yes| Borrow[Borrow claimed SDL device or Vulkan graphics queue]
    Device -->|No| Own[Create device for requested target]
    Borrow --> Init[Shared capability checks, registry, slots and recording arenas]
    Own --> Init
    Init --> Ready[Ready for setup or recording]
    Ready --> Copy[Copy persistent data with padded final word]
    Copy -->|Setup fence completes| Ready
    Copy -->|Submit or wait failed| Idle[Retain upload and destination until idle]
    Ready --> Begin[Acquire slot and establish declarations]
    Begin --> Record[Record and join workers]
    Record -->|End or explicit compile| Compile[Compile into owned list]
    Compile -->|End or explicit submit| Validate[Shared T2 validation]
    Validate -->|Commands| Submit[Native replay and submission]
    Validate -->|Culled graph, release pins| Ready
    Submit --> Ready
    Record -->|Cancel| Ready
    Ready --> Drain[Cancel recording, drain presentation and wait for fences]
    Idle --> Drain
    Drain --> Free[Free registrations and storage]
    Free --> Release[Release owned targets and device]
```

The [SDL factory](../vendor/vrx/src/backend/sdlgpu/renderer.c) or [Vulkan factory](../vendor/vrx/src/backend/vulkan/renderer.c) passes the owned or borrowed device to the [shared renderer](../vendor/vrx/src/renderer.c). The [slot owner](../vendor/vrx/src/backend/submit.c) releases acquired resources in dependency order, closing an owned device last even on partial setup. Failed teardown waits retain ownership for retry. Managed end cancels a still-mapped frame if compilation or validation fails. Explicit calls leave that decision to the caller. Both use the following slot transitions.

### Native Vulkan target lifecycle

The [Vulkan backend](../vendor/vrx/README.md#native-vulkan) keeps command pools, staging, dynamic uniforms and descriptor sets per slot. The [validator](../vendor/vrx/src/backend/validate.c) counts uniform writes and bounds material indices from the actual commands. The [descriptor pool](../vendor/vrx/src/backend/vulkan/descriptors.c) is reset only after slot completion. Each immutable material selects the layout for its sampler count. A pass transition orders earlier attachment writes before the next load.

```mermaid
flowchart TD
    Ready[Validated slot] --> Draw{Render passes?}
    Draw -->|No| Transfers[Replay copies and dispatches without a target]
    Transfers --> Submit
    Draw -->|Yes| Surface{Window?}
    Surface -->|No| Target[Owned or borrowed RGBA8 image]
    Surface -->|Yes| Size{Drawable extent?}
    Size -->|No| Skip[Report entire list skipped and fence empty submission]
    Size -->|Yes| Change{Resize or stale swapchain?}
    Change -->|Yes| Rebuild[Drain queue and replace swapchain and image semaphores]
    Change -->|No| Acquire[Acquire with slot semaphore]
    Rebuild --> Acquire
    Acquire -->|Out of date| Skip
    Acquire -->|Acquired| TargetImage[Use acquired image and its present semaphore]
    Target --> Render[Publish uploads, replay ordered work and transition]
    TargetImage --> Render
    Render --> Submit[Submit with slot fence]
    Submit -->|No rendering| Done[Retain buffers and pipelines until completion]
    Submit -->|Rendered offscreen| Read[Transfer source layout]
    Submit -->|Window| Present[Present waits for image semaphore]
    Present -->|Stale or failed| Dirty[Recreate on next drawable frame]
    Submit -->|Failed| Block[Block reuse and drain at teardown]
```

## Current frame lifecycle

Each state describes one frame slot. A new recording generation begins after the previous submission for that slot completes. The [backend contract](../vendor/vrx/README.md#frame-lifecycle) covers failure handling and finalization.

```mermaid
stateDiagram-v2
    [*] --> Available
    Available --> Mapped : Wait for fence and map staging
    Mapped --> Recording : Claim generation and establish declarations
    Mapped --> Available : Cancel
    Recording --> Available : Join and cancel
    Recording --> Sealed : Join and start compilation
    Sealed --> Sealed : Join jobs and roll back on failure
    Sealed --> Available : Cancel
    Sealed --> Frozen : Assign tables, join writers and freeze operation order
    Frozen --> Sealed : Join failed emission and roll back tables and operation order
    Frozen --> Frozen : Join writers and publish ordered commands
    Frozen --> Sealed : Recompile identical producer inputs
    Frozen --> Frozen : Validation fails while mapped
    Frozen --> Available : Cancel
    Frozen --> Validated : Check coverage and bindings then revoke writer access
    Validated --> Available : Culled graph or failed acquisition
    Validated --> InFlight : Fence successful or partial replay and retain pins
    Validated --> InFlight : Fence empty submission and drop all skipped work pins
    InFlight --> Available : Wait for fence and retire references
    Validated --> Blocked : No completion token after submission
    Blocked --> [*] : Finalize after device idle
```

Sealing rejects new packets and producer allocations even after a failed compile. Compiler reservations are legal only while sealed. Recompilation retains producer reservations, rebuilds the schedule and generated requests, and gives the plan a new revision. A missing swapchain texture skips the entire list, including independent exports and effects. The backend drops all recording pins, fences an empty submission and advances the slot. Both APIs report `VRX_FRAME_SKIPPED`. Graph submission returns false so a caller cannot publish a skipped result. Explicit frames retain their successful skip convention. Live schedules without renders bypass acquisition. Partial replay and failed presentation after submission retain references through the slot fence. A successful present can still be waiting on its semaphore after that fence signals. See the [native target lifecycle](#native-vulkan-target-lifecycle).

## Current buffer lifecycle

This diagram applies to persistent buffers, imported buffers and managed bindings. The [binding pools](../vendor/vrx/src/resources/bindings.c) each hold 256 live identities. Recording checks full identities before compacting pipeline and material indices into T1. The immutable backend views remain available for pinned slots and submission checks the pin bits. Each submitted slot retains the actual pipeline and copied material bindings. Texture and sampler objects remain borrowed. Release immediately invalidates the handle for new recordings. A slot can be reused with a new generation while an older submission still holds the original allocation.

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

The validator collects both copy endpoints, compute pipeline and buffer bindings, and actual graphics bindings from T2. Compilation pins copy and dispatch operands after the application finishes declarations. On submission only these pins move to the fence. A culled graph releases all recording pins without target acquisition or slot rotation. The slot becomes reusable at **Detached**. Sealing and recompiling leave frame pins intact. The external owner keeps imported storage alive through completion. The [frame partitions](#current-upload-path) remain registry-owned across submissions. Dynamic slices expire with their recording generation. See [resource identity and ownership](../vendor/vrx/README.md#resource-identity-and-ownership).

## Dependency and header rules

- Keep application contracts under `include/vrx/` and expose portable operations through `include/vrx.h` and native setup through separate headers such as `include/vrx/vrx_sdlgpu.h` and `include/vrx/vrx_vulkan.h`. Keep module-private headers beside their implementation. Place shared private contracts such as `src/vrx_t2.h` outside the public include tree.
- Recording produces packets without calling the scheduler or backend. Graph analysis accepts expanded declarations without depending on compiler internals. The compiler consumes the live order alongside sealed packets.
- Resource management owns handle validity, ranges and retirement policy. Backend-specific allocation, mapping and completion operations use a narrow backend interface. Keep SDL and Vulkan types out of portable modules.
- The compiler emits T2 using declared backend capabilities. Replay reads the same command definitions without importing compiler algorithms. This keeps ordering decisions testable without GPU execution.
