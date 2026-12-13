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

Arrows show data and control flow. Today T0 is implicit and callers sort T1 draws. Milestone 4 moves ordering into the compiler. Milestone 7 adds the optional graph path.

```mermaid
flowchart TD
    App[Application or ECS] --> Workers[Worker encoders]
    App --> Sequence[Explicit pass sequence]
    App -.-> Graph[Optional T0 render graph]
    Workers -->|Sealed T1 packets| Compiler[Frame compiler]
    Sequence --> Compiler
    Graph -.->|Live passes and constraints| Compiler
    Resources[Resource manager] -->|Slices and upload requests| Compiler
    Compiler -->|Ordered T2 commands| Backend[GPU backend]
    Backend --> GPU[GPU]
    Backend -->|Fence completion| Resources
```

## Target module dependencies

Each arrow points from a consumer to a contract it uses. Graph analysis receives schedule data through its own interface. This keeps it independent of compiler internals.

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
    SDL -->|implements| Device
```

## Target compilation pipeline

Join producers before gathering packets. Resolve legal pass order before sorting within phases. Strict phases still allow adjacent batches that preserve observable order.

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

## Current frame lifecycle

Each state describes one frame slot. A new recording generation begins after the previous submission for that slot completes. The [backend contract](../vendor/vrx/README.md#frame-lifecycle) covers failure handling and finalization.

```mermaid
stateDiagram-v2
    [*] --> Available
    Available --> Recording : Begin and map staging
    Recording --> Sorted : Join workers and sort
    Sorted --> Recording : Record another draw
    Sorted --> Compiled : Compile while mapped
    Sorted --> Recording : Correct invalid input
    Compiled --> Recording : Correct validation failure while mapped
    Recording --> Available : Join and cancel
    Sorted --> Available : Cancel
    Compiled --> Available : Cancel
    Compiled --> InFlight : Submit and fence
    InFlight --> Available : Wait for fence and retire references
    Compiled --> Blocked : Submission fails
    Blocked --> [*] : Finalize after device idle
```

A missing swapchain texture skips replay and drops recording pins immediately. The empty submission still carries a fence. Partial replay retains its references through that fence.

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

The slot becomes reusable at **Detached**. Clearing a stream or recompiling leaves its frame pins intact. The external owner keeps imported storage alive through completion. Dynamic slices expire with their recording generation. See [resource identity and ownership](../vendor/vrx/README.md#resource-identity-and-ownership).

## Dependency and header rules

- Keep application contracts under `include/vrx/` and expose the supported API through `include/vrx.h`. Keep module-private headers beside their implementation. Place shared private contracts such as `src/vrx_t2.h` outside the public include tree.
- Recording produces packets without calling the scheduler or backend. The compiler reads sealed packets and consumes graph results through data contracts. Graph analysis accepts schedule data without depending on compiler internals.
- Resource management owns handle validity, ranges and retirement policy. Backend-specific allocation, mapping and completion operations use a narrow backend interface. Keep SDL types out of portable modules.
- The compiler emits T2 using declared backend capabilities. Replay reads the same command definitions without importing compiler algorithms. This keeps ordering decisions testable without GPU execution.
