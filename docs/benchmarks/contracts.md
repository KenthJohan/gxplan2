# 6K.2 Shared renderer and backend contracts

Verified 2026-12-19 against `c5954ef`. [Public contracts](../../vendor/vrx/README.md#backend-selection-and-capabilities) · [Ownership](../architecture.md#current-renderer-ownership) · [Measurements](../data/vrx-6k2/)

## API review

The previous renderer descriptor required SDL types even for compiler users. Its SDL owner also controlled registration retirement, so another backend would have had to duplicate the failure and reuse rules. The unversioned setup API now separates the following responsibilities. The examples, shared triangle setup, tests, CPU and GPU workloads, Flecs app, external SDL control and instrumentation use the new entry points directly.

| Caller | Migration |
|---|---|
| Portable producers | Include `<vrx.h>`. Frame, draw, allocation, compile and release calls stay common. |
| Managed SDL setup | Include `<vrx/vrx_sdlgpu.h>`. Use `vrx_sdlgpu_create` with native fields on `vrx_sdlgpu_desc_t` and portable fields under `.renderer`. Use the SDL entry points for the borrowed device, pipelines, materials and imports. |
| Explicit SDL setup | Initialize `vrx_backend_t` with `vrx_sdlgpu_init`. Set borrowed tables and target through `vrx_sdlgpu_views`. Use `vrx_backend_begin`, `vrx_backend_submit`, `vrx_backend_cancel` and `vrx_backend_fini` with caller-owned frame and T2 storage. |
| Native implementation | Supply the [device view](../../vendor/vrx/src/rendering/backend/device.h) and [execution operations](../../vendor/vrx/src/rendering/backend/internal.h). Report whether work referenced resources and whether a completion token exists. The shared lifecycle decides rotation, blocking and retirement. |

## Private T2 decisions

Keep the [stream](../../vendor/vrx/src/rendering/vrx_t2.h) unchanged for the first native implementation. Sizes below describe the current x86-64 ABI and hypothetical encodings. The [6K.1 offset](vulkan.md#geometry-addressing) and [descriptor](vulkan.md#descriptors-and-instance-base) experiments measured direct commands outside VRX. They cannot establish emission, validation or end-to-end costs of a new encoding. The two-backend comparison belongs to 6K.4.

| Independent alternative | Decision and reason |
|---|---|
| First index | Keep the 24 B index binding with full slice, generation and element size. After validation, replay can bind the same buffer at zero and derive first index by exact division of byte offset by element size. Index format changes still require rebinding. Adding a 4 B draw operand duplicates that information. In 10k resident meshes, first index alone reduced wall in 7/8 SDL and 8/8 Vulkan pairs. Test this backend optimization first. |
| Base vertex or first vertex | Keep the 24 B vertex binding and zero draw offsets. Only whole strides relative to the chosen binding are representable. Check signed base and effective address bounds. A legal four-byte offset need not be stride aligned. Both offsets together cut direct wall from 918 to 616 µs on SDL and 690 to 495 µs on Vulkan, but even equal addresses can change raw IDs. No current shader declaration authorizes that change. A future opt-in would need proof of identical observable output as well as divisibility. |
| Instance record base in the indexed draw | The current 8 B push plus 12 B draw could become a 16 B draw with distinct layout opcodes, saving 4 B per indexed draw. Keep the explicit push. Its opcode carries layout and its base addresses exactly one generated table. Replay can already select a uniform page or a compatible push-constant pipeline. Direct Vulkan push increased recording from 69 to 80 µs with little GPU change. Substituting first instance changes the raw ID and can double-count the base. Batching permission alone does not permit this. |
| Material set replacing sampler deltas | Keep the 8 B selection and 16 B per changed run. Removing ranges would require SDL to reconstruct them or bind unchanged slots. A backend can cache a native set from the existing selection, layout and pinned material identity. Direct Vulkan material caching reduced recording from 69 to 51 µs on mesh-ordered asteroids. Reusable table indices alone cannot identify cached objects across submissions. |
| Frame set replacing paired storage binds | Keep both 16 B binds on layout entry. They identify slots 0 and 1 and the same frame buffer. A single set could remove a repeated identity but saves nothing on subsequent compatible draws. Replay already has enough information to combine them or use slot-owned descriptors. Frame caching reduced writes with mixed recording results. Preserve the independent checks of both slots and completion before reuse. |

All choices retain full useful ranges, immutable sampler pair equality, and invalidation on a new pass, pipeline or record layout. The [portable test](../../vendor/vrx/tests/portable.c) rejects a one-byte overrun even when the draw fits. The [resource suite](../../vendor/vrx/tests/resources.c) deletes each required sampler range in turn and retries the original stream. The [GPU test](../../vendor/vrx/tests/ids.c) uses vertex offsets 4, 40 and 76 relative to the reservation at stride 8, U16 and U32 index offsets 2 and 16, then an array draw. Its [shader](../../vendor/vrx/tests/ids.vert) observes vertex and instance IDs, each instance's matrix, default zero words and logical sequence and local ID. Six expected centers and a background pixel passed for four frames per mode, covering all slots and reuse. This is a focused check on SDL Vulkan.

## Verification and reproduction

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0, SDL 3.5.0, GeForce RTX 5080, NVIDIA 620.73.04. Desktop active, no fixed clocks or thread pinning. Run from the repository root in fresh output paths.

```sh
bash vendor/vrx/tests/run.sh --portable
bash vendor/vrx/tests/run.sh --gpu
bash benchmarks/run.sh --gpu
VRX_REPLAY_AUDIT=1 bash benchmarks/run.sh --gpu-replay /tmp/vrx-contract-audit
cmp docs/data/vrx-6g3a/bindings.csv /tmp/vrx-contract-audit/bindings.csv
```

The portable suite and nine SDL suites passed with warnings as errors. Portable, renderer, resources and backend dispatch passed address, undefined behavior and leak sanitizers. The timer-disabled CPU harness also passed. Library and recursive Bake rebuilds, both example rebuilds and the Flecs benchmark rebuild passed. Clang 19 checked individual installed headers and example sources without private headers. Benchmark caller syntax, formatting, shell syntax, strict mypy 2.5.0 by benchmark directory, six Python tests, SPIR-V validation, Doxygen and nine Mermaid renders passed.

The [first audit](../data/vrx-6k2/mixed-clocks.log.gz) failed the cadence check. Frame 18 measured 51,217,531 ns within 51,217,199 ns. Mixing a separate POSIX clock with the SDL host clock invalidated nested timing. The device now supplies one clock for the frame, compiler and validation probes. The [repeat](../data/vrx-6k2/audit.log.gz) passed the unchanged checker across 53 groups of six frames and reproduced the [native binding table](../data/vrx-6g3a/bindings.csv) byte for byte. The audit checks work and excludes the initial reference frame from native pairing. Its instrumentation is unsuitable for performance comparisons.

The [smoke run](../data/vrx-6k2/demo.log) matched 480,000 pixels across compile modes and produced 12 timestamped frames with median GPU time 9.23 µs. Following the [example commands](ownership.md#shared-checks), [triangle](../data/vrx-6k2/triangle.log) and [Flecs](../data/vrx-6k2/flecs_instancing.log) each recorded 12 frames with one copy per frame, 80 and 960 bytes respectively. GPU intervals include uploads and rendering, excluding CPU preparation and presentation waits. These short runs verify execution only.

### CPU controls

Use `bash benchmarks/run.sh` for each revision. The [standard harness](../benchmarks.md#sources-and-measurement-boundaries) uses GCC `-O2`, SDL doubles and one warm-up followed by five trials (101 for pair cases). The median CPU trial covers begin through compilation, excluding validation of emitted T2 and GPU submission. Compiler timing now starts after checking the frame and fetching the clock. Gathering is timed around the call in the compiler. Treat small timer differences cautiously.

All 32 [before](../data/vrx-6k2/before.csv), [after](../data/vrx-6k2/after.csv) and [6K.1](../data/vrx-6k1/after.csv) rows match on input, draw, batch, instance, binding, request and copy counts and on useful, transferred, peak, T1 and T2 bytes. Median row CPU change was −0.5% vs before and −2.0% vs 6K.1. All 22 shared [M1](../data/vrx-baseline.csv) rows retain inputs, draws, instances and useful bytes with one third the traffic on nonempty rows. Optimized 100k unique took 7.35 / 4.18 / 4.13 ms for M1 / 6K.1 / 6K.2. Empty optimized took 160 / 641 / 511 ns. M1 omitted backend begin and later validation and ownership work.

The largest increases against the local control occurred in optimized uploads. In the 16 MiB scene recording accounted for 192 of 194 µs, up from 152 of 154 µs. Repeating in [old](../data/vrx-6k2/old-1.csv), [new](../data/vrx-6k2/new-1.csv), [new](../data/vrx-6k2/new-2.csv), [old](../data/vrx-6k2/old-2.csv) order yielded 163 / 150 / 140 / 138 µs. The 8,192-write upload row rose from 49 to 55 µs and repeated at 47 / 52 / 52 / 57 µs. Both rankings reversed with order. No repeatable regression or speedup follows from these short runs.
