# VRX target architecture

The [roadmap](../TODO.md) assigns each migration to a milestone. The [library README](../vendor/vrx/README.md) describes the current API. The following tree shows the target layout under `vendor/vrx/`. File names illustrate where responsibilities belong. Introduce files when the implementation needs them.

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

## Frame data flow

```text
Optional T0 graph constraints or explicit pass sequence ─┐
Sealed T1 packets from worker encoders ─────────────────┴─► Compiler
                                                            │
                                                    Ordered T2 commands
                                                            │
                                                            ▼
                                                         Backend
```

1. Workers record logical packets using resource handles and slices. Joining producers publishes their writes. Sealing the frame fixes the input to compilation.
2. The compiler schedules passes using explicit order or graph constraints. It sorts only within allowed phase boundaries and combines compatible work. The graph can analyze lifetimes against the resulting schedule.
3. The compiler requests allocations for generated data, finalizes copy ranges and emits T2 commands. Resource management retains referenced allocations until execution completes.
4. The backend validates and executes T2, owns swapchain acquisition and submission, and reports completion for resource retirement.

## Dependency and header rules

- Keep application contracts under `include/vrx/` and expose the supported API through `include/vrx.h`. Keep module-private headers beside their implementation. Place shared private contracts such as `src/vrx_t2.h` outside the public include tree.
- Recording produces packets without calling the scheduler or backend. The compiler reads sealed packets and consumes graph results through data contracts. Graph analysis accepts schedule data without depending on compiler internals.
- Resource management owns handle validity, ranges and retirement policy. Backend-specific allocation, mapping and completion operations use a narrow backend interface. Keep SDL types out of portable modules.
- The compiler emits T2 using declared backend capabilities. Replay reads the same command definitions without importing compiler algorithms. This keeps ordering decisions testable without GPU execution.
