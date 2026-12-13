# VRX architecture

The [roadmap](../TODO.md) assigns each migration to a milestone. The [library README](../vendor/vrx/README.md) describes the current API.

## Target layout

The following tree shows the target layout under `vendor/vrx/`. File names illustrate where responsibilities belong. Introduce files when the implementation needs them.

```text
include/
  vrx.h
  vrx/
    vrx_frame.h       vrx_encoder.h    vrx_pass.h      vrx_phase.h
    vrx_resource.h    vrx_buffer.h     vrx_texture.h   vrx_geometry.h
    vrx_pipeline.h
src/
  recording/    encoder.c   stream.c     arena.c
  compiler/     compile.c   schedule.c   sort.c       batch.c   coalesce.c   emit.c
  resources/    registry.c  upload.c     frame_allocator.c      retirement.c   transient.c
  graph/        graph.c     dependencies.c   lifetime.c
  backend/
    sdlgpu/     submit.c    validate.c   replay.c
  vrx_t2.h
```

## Target system architecture

Arrows show data and control flow. The explicit sequence and worker path are implemented. The graph path remains a Milestone 7 target.

```mermaid
flowchart TD
    App[Application or ECS] --> Workers[Worker encoders]
    App --> Sequence[Explicit pass sequence]
    App -.-> Graph[Optional T0 render graph]
    Workers -->|Joined T1 packets| Compiler[Frame compiler seals and orders work]
    Sequence --> Compiler
    Graph -.->|Live passes and constraints| Compiler
    Workers -->|Reserve mapped spans| Resources[Resource manager]
    Resources -->|Destination slices| Workers
    Resources -->|Ordered uploads| Compiler
    Resources -->|Frozen coverage| Backend
    Compiler -->|Ordered T2 commands| Backend[GPU backend]
    Backend --> GPU[GPU]
    Backend -->|Fence completion| Resources
```

## Target module dependencies

Each arrow points from a consumer to a contract it uses. The current backend and emitter still share the public T2 definitions. The private T2 and graph dependencies below are targets. Graph analysis receives schedule data through its own interface. This keeps it independent of compiler internals.

```mermaid
flowchart LR
    Recording[recording] --> Packets[T1 packet definitions]
    Recording --> Resources[resources]
    Compiler[compiler] --> Packets
    Compiler --> Resources
    Compiler -.-> Graph[graph analysis API]
    Compiler --> T2[Private T2 definitions]
    Compiler --> Device[Backend capability and allocation API]
    Resources --> Device
    SDL[backend/sdlgpu] --> T2
    SDL -->|Validate against frozen requests| Resources
    SDL -->|implements| Device
```

## Target compilation pipeline

Join producers before gathering packets. Resolve legal pass order before sorting within phases. Strict phases still allow adjacent batches that preserve observable order. Physical pass merging, graph scheduling and full binding deduplication remain future work.

```mermaid
flowchart TD
    Gather[Gather sealed packets] --> Schedule[Schedule live passes]
    Schedule --> Partition[Partition by phase and ordering boundary]
    Partition --> Policy{Phase policy}
    Policy -->|Strict| Keep[Preserve logical sequence]
    Policy -->|Sorted| Sort[Sort by phase key]
    Policy -->|Order independent| Bin[Group by compatible state]
    Keep --> Batch[Batch compatible draws]
    Sort --> Batch
    Bin --> Batch
    Batch --> Plan[Plan physical passes and allocations]
    Plan --> GatherData[Gather instance data and freeze uploads]
    GatherData --> Copies[Coalesce dependency-safe copies]
    Copies --> Emit[Emit T2 and omit redundant bindings]
```

## Current recording and ordering

The [frame API](../vendor/vrx/README.md#frame-lifecycle) accepts a sequence of logical passes. Array position specifies order. IDs address declarations, including out-of-order IDs. A zero-initialized phase preserves painter order. The [ordering contract](../vendor/vrx/README.md#ordering-and-reference-execution) defines depth, state and effect semantics.

```mermaid
flowchart TD
    Begin[Claim generation and copy passes and phases] --> Workers[Exclusive worker arenas]
    Workers --> Join[Application joins producers]
    Join --> Seal[Compiler seals packets and producer reservations]
    Seal --> Gather[Gather references in worker order]
    Gather --> Spans[Partition by declared pass and phase]
    Spans --> Seq[Order by unique logical sequence within phase]
    Seq --> Split[Split before boundaries and around side effects]
    Split --> Policy{Interval policy}
    Policy -->|Strict or isolated| Keep[Keep sequence]
    Policy -->|Front or back| Depth[Stable depth order]
    Policy -->|Opaque| State[Stable pipeline then material then depth]
    Policy -->|Unordered| Group[Stable pipeline then material]
    Keep --> Validate[Validate bindings and form adjacent batches within intervals]
    Depth --> Validate
    State --> Validate
    Group --> Validate
    Validate --> Emit[Gather instance tables and emit copies]
    Emit --> Render[Emit one render pass per declaration including empty passes]
```

| Current module under `vendor/vrx/src/` | Responsibility |
|---|---|
| `recording/encoder.c`, `recording/packet.h` | Copy pass and phase declarations, translate logical IDs to dense phase indices, pin buffers and copy typed packets |
| `compiler/schedule.{c,h}` | Own compiler references, workspace and phase offsets. Partition into contiguous ranges following the explicit sequence |
| `compiler/sort.c` | Reject duplicate logical IDs and order each interval using stable radix passes over varying digits only |
| `vrx_t2.c` | Coordinate frame compilation, enforce interval limits on batching, translate logical passes into physical boundaries and invalidate bindings on pass or layout changes |
| `attachment.h`, `vrx_t2_sdlgpu.c` | Share legal attachment operations with declaration validation. Check the T2 sequence independently and map each pass to SDL load, store and clear values |

```text
Worker arena, repeated per draw
  16 B header   sequence:u32 depth:u32 phase:u16 pipeline:u16 material:u16 tag:u8 flags:u8
  payload       indexed:72 B or array:120 B
Compiler reference on x86-64
  16 B          packet pointer | temporary radix key, then interval start
```

The compiler establishes sequence before sorting each interval so that a boundary stays in effect even if its first draw moves. Keys never appear in T1. A phase transition stops batching and can retain compatible bindings. The current backend supports one frame color target. All phases of one declaration share its attachment operations. A later load requires a stored result.

## Current upload path

Uploads share one dependency interval before the first render pass. The [allocation contract](../vendor/vrx/README.md#frame-allocation) defines the byte budgets and alignment.

```mermaid
flowchart TD
    Slot[Wait for slot fence and map staging] --> Reserve[Reserve source and one GPU slice]
    Reserve --> Log[Append request and write payload]
    Log --> Join[Join producers then seal and order phases in the compiler]
    Join --> Validate[Check draw ranges and form batches]
    Validate --> Tables[Reserve and fill storage for instance indices]
    Tables --> Freeze[Freeze ordered requests]
    Freeze --> Mode{Upload policy}
    Mode -->|Reference| Separate[One copy per request]
    Mode -->|Optimized| Merge[Join adjacent contiguous pairs]
    Separate --> T2[Emit optional copy pass then rendering]
    Merge --> T2
    T2 --> Check[Validate T2 while mapped]
    Freeze -->|Exact required coverage| Check
    Check -->|Valid| Unmap[Unmap and acquire target]
    Unmap -->|Target available| Replay[Replay copies then draws and fence]
```

| Implemented code under `vendor/vrx/src/` | Responsibility |
|---|---|
| `resources/frame_allocator.c`, `resources/transforms.c` | Reserve aligned staging and independent GPU ranges, initialize transfer tails and mark allocated matrix slots |
| `resources/upload.c`, `resources/registry.c` | Track producer ranges, compiler reservations and plan revisions, validate identity and exact coverage, retire registrations |
| `vrx_t2.c`, `compiler/coalesce.c` | Gather instance indices, freeze uploads, scan forward within the interval and emit T2 |
| `vrx_t2_sdlgpu.c` | Own SDL mappings and fences, check T2 against the frozen requests, and dispatch validated commands |

The slot owns one transfer buffer and one partition in each single-usage GPU buffer. Source offsets are local to the mapped slot. GPU offsets include the slot's base in the selected destination. The demo's first slot illustrates why instance validation uses the recorded source offset.

```text
Byte offsets      Half-open ranges
Staging           [0,60) vertices  [60,66) indices  [66,68) zeros  [68,128) gap
                  [128,192) matrix  [192,208) instance record
Vertex GPU        [0,60) vertices
Index GPU         [0,6) indices  [6,8) zeros
Storage GPU       [0,64) matrix  [64,80) instance record
```

## Current frame lifecycle

Each state describes one frame slot. A new recording generation begins after the previous submission for that slot completes. The [backend contract](../vendor/vrx/README.md#frame-lifecycle) covers failure handling and finalization.

```mermaid
stateDiagram-v2
    [*] --> Available
    Available --> Mapped : Wait for fence and map staging
    Mapped --> Recording : Claim generation and copy declarations
    Mapped --> Available : Cancel
    Recording --> Available : Join and cancel
    Recording --> Sealed : Join and start compilation
    Sealed --> Sealed : Failure rolls back compiler reservations
    Sealed --> Available : Cancel
    Sealed --> Frozen : Order and validate then freeze requests and emit T2
    Frozen --> Sealed : Recompile identical producer inputs
    Frozen --> Frozen : Validation fails while mapped
    Frozen --> Available : Cancel
    Frozen --> Validated : Check coverage and bindings then unmap
    Validated --> Available : Acquisition fails
    Validated --> InFlight : Submit and fence
    InFlight --> Available : Wait for fence and retire references
    Validated --> Blocked : Submission fails
    Blocked --> [*] : Finalize after device idle
```

Sealing rejects new packets and producer allocations even after a failed compile. Compiler reservations are legal only while sealed. Recompilation replaces only the generated requests and gives the plan a new revision. A missing swapchain texture skips replay and drops recording pins immediately. The empty submission still carries a fence. Partial replay retains its references through that fence.

## Current buffer lifecycle

This diagram tracks a persistent or imported buffer registration and the allocation it references. Release immediately invalidates the handle for new recordings. A slot can be reused with a new generation while an older submission still holds the original allocation.

```mermaid
stateDiagram-v2
    [*] --> Registered : Create or import
    Registered --> Registered : Record and pin for the frame
    Registered --> Pinned : Release with recording pins
    Registered --> Detached : Release without recording pins
    Pinned --> Detached : Submit or drop recording pins
    Detached --> Retained : Outstanding submission references
    Detached --> Retired : No outstanding references
    Retained --> Retired : Last referencing fence completes
    Retired --> [*] : Free owned storage or forget import
```

The slot becomes reusable at **Detached**. Sealing and recompiling leave frame pins intact. The external owner keeps imported storage alive through completion. The [frame partitions](#current-upload-path) remain registry-owned across submissions. Dynamic slices expire with their recording generation. See [resource identity and ownership](../vendor/vrx/README.md#resource-identity-and-ownership).

## Dependency and header rules

- Keep application contracts under `include/vrx/` and expose the supported API through `include/vrx.h`. Keep module-private headers beside their implementation. Place shared private contracts such as `src/vrx_t2.h` outside the public include tree.
- Recording produces packets without calling the scheduler or backend. The compiler reads sealed packets and consumes graph results through data contracts. Graph analysis accepts schedule data without depending on compiler internals.
- Resource management owns handle validity, ranges and retirement policy. Backend-specific allocation, mapping and completion operations use a narrow backend interface. Keep SDL types out of portable modules.
- The compiler emits T2 using declared backend capabilities. Replay reads the same command definitions without importing compiler algorithms. This keeps ordering decisions testable without GPU execution.
