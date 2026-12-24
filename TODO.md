# VRX implementation roadmap

See [completed milestones](TODO-DONE.md), [design references](docs/research.md), and the [agent workflow](AGENTS.md#vrx-roadmap-workflow).

Worker recording order can vary. Establish legal order before optimizing. Preserve declared outputs and side effects.

**Next → [7I. Readable render graph API and Flecs example](#7i-readable-render-graph-api-and-flecs-example).** Start with [7I.1](#7i1-publish-graph-counts-from-compilation), then 7I.2 and 7I.3. Resume [8.1](#81-execution-plans-and-lifetime-analysis) with the verified recording path.

The [Radeon image discrepancy](#follow-up-from-7h4) is independent of 7I and 8.1. After 8, complete 8B. Then 8C and 9 can proceed independently. Both 10 and 11 depend on 9.

## Architecture and module boundaries

Follow the [implemented pipeline](docs/architecture.md#current-recording-and-ordering) and [target dependencies](docs/architecture.md#target-module-dependencies). Keep packets in recording, dependencies and lifetimes in graph, physical plans and T2 in compiler, allocation and retirement in resources, validation and execution in backend.

## 7I. Readable render graph API and Flecs example

Requires [7H](TODO-DONE.md#7h-generic-instance-data-and-unified-frame-allocation). The [current example](examples/flecs_render_graph/src/graph.c) and [graph benchmark](benchmarks/vrx/gpu/graph/run.c) repeat draw bindings in packets and logical declarations. These copies can disagree. Give each operation one application-authored description and derive its graph accesses from the recorded data. Keep [independent submission checks](docs/benchmarks/instance-addressing.md#group-verification). Run [shared checks](#implementation-and-verification-checklist) per subsection.

**Milestone 7I is done when** a reader can trace extraction, both draws, the dispatch and presentation in `render_frame()` without following positional table updates or example-specific graph wrappers. All three subsections must pass before moving on to physical planning.

<details>
<summary>Target C example for render_frame() · proposed API</summary>

The names illustrate the intended public contract. Preserve the existing work and version IDs for comparison. The mesh carries its initialized vertex and index inputs from setup.

```c
enum { OVERLAY = 1, SCENE, GENERATE };
enum {
    MESH_VERTICES = 1, MESH_INDICES, BODIES, MOTION,
    ARROWS, SCENE_COLOR, OVERLAY_COLOR
};

vrx_frame_outcome_t render_frame(
    const Scene *scene, const Field *field, bool show_arrows)
{
    const uint32_t count = field->count;
    vrx_graph_frame_t *frame = vrx_graph_begin(scene->renderer, scene->target);
    if (!frame)
        return VRX_FRAME_FAILED;

    Asteroid *bodies = vrx_graph_alloc(frame, BODIES, &(vrx_allocation_t){
        .kind = VRX_ALLOC_INSTANCE,
        .count = count,
        .layout = asteroid_layout,
    });
    if (!bodies)
        goto cancel;

    Vec2 *motion = vrx_graph_alloc(frame, MOTION, &(vrx_allocation_t){
        .kind = VRX_ALLOC_STORAGE,
        .count = count + 1,
        .layout = { .stride = sizeof(Vec2), .alignment = 8 },
    });
    if (!motion)
        goto cancel;

    motion[0] = scene->projection;
    field_extract(field, bodies, motion + 1);

    // Only the active prefix of the resident buffer is produced this frame.
    if (!vrx_graph_vertices(frame, ARROWS, &(vrx_vertex_range_t){
        .buffer = scene->arrows,
        .count = count * ARROW_VERTICES,
        .stride = sizeof(vertex_t),
    }))
        goto cancel;

    // Record the overlay before either producer.
    if (!vrx_graph_draw_array(frame, &(vrx_graph_array_t){
        .id = OVERLAY,
        .pipeline = scene->overlay,
        .material = scene->material,
        .vertices = ARROWS,
        .model = VRX_IDENTITY_MATRIX,
        .color = {
            .load = VRX_LOAD, .store = VRX_STORE,
            .input = SCENE_COLOR, .output = OVERLAY_COLOR,
        },
    }))
        goto cancel;

    if (!vrx_graph_draw_indexed(frame, &(vrx_graph_indexed_t){
        .id = SCENE,
        .pipeline = scene->scene,
        .material = scene->material,
        .mesh = scene->mesh,
        .instances = BODIES,
        .color = {
            .load = VRX_CLEAR, .store = VRX_STORE,
            .clear = { 0.025f, 0.045f, 0.09f, 1.0f },
            .output = SCENE_COLOR,
        },
    }))
        goto cancel;

    if (!vrx_graph_dispatch(frame, &(vrx_graph_dispatch_t){
        .id = GENERATE,
        .pipeline = scene->generate,
        .groups = { (count + ARROW_THREADS - 1) / ARROW_THREADS, 1, 1 },
        .reads = { BODIES, MOTION },
        .writes = { ARROWS },
    }))
        goto cancel;

    return vrx_graph_present(frame, show_arrows ? OVERLAY_COLOR : SCENE_COLOR);

cancel:
    vrx_graph_cancel(frame);
    return VRX_FRAME_FAILED;
}
```

</details>

### 7I.1 Publish graph counts from compilation

- [ ] Capture unchanged `92c15e2` controls for [7I.3](#7i3-verify-the-example-and-graph-workloads) before changing the API. Keep the shader, projection, physical grouping and upload policy fixed throughout 7I.
- [ ] Define `declared_groups` and `live_groups` in the [statistics contract](vendor/vrx/README.md#measurements) and [compile statistics](vendor/vrx/include/vrx/vrx_t2.h). Count logical operations of every kind before culling and in the [final schedule](vendor/vrx/src/compiler/graph.c), independently of physical passes, merged copies or draw counts.
- [ ] Make **G** read `vrx_renderer_stats()` after frame end. Remove `inspect()` and the example's `FrameStats` in [graph.c](examples/flecs_render_graph/src/graph.c), [graph.h](examples/flecs_render_graph/src/graph.h) and [main.c](examples/flecs_render_graph/src/main.c). Update the [example guide](examples/flecs_render_graph/README.md) and [asteroid probes](benchmarks/vrx/gpu/asteroids/). Have the probe check schedule and dependencies independently of **G**, outside timing. Preserve the [standalone inspection API](vendor/vrx/README.md#dependencies-and-liveness).
- [ ] Compare counters with public schedules in both modes. Cover clear-only, copy-only, compute-only, partially and fully culled graphs, recompilation, failure and skipped acquisition. Explicit frames and failed compiles report zero graph counts. Skips retain the compiled counts and execute no work.

**Done when** toggling **G** adds no graph build and changes no commands or uploads. The title shows three declared groups and either one or three live groups.

### 7I.2 Record each graph operation once

Requires 7I.1. Start with the [graph contract](vendor/vrx/README.md#graph-compilation), [public types](vendor/vrx/include/vrx/) and [recording diagram](docs/architecture.md#current-recording-and-ordering). Keep Flecs outside VRX.

- [ ] Bind named frame arrays to their original request, layout, count, slice, owner and generation. Publish only after writers join. Support subranges and explicit version selection across overwrites. Distinguish initialized mesh inputs, produced vertex ranges and attachment versions sharing one target. Never infer a version from a buffer handle.
- [ ] In [recording](vendor/vrx/src/recording/), capture each draw once with its selected reads and inline attachment actions. Derive accesses from recorded bindings and layouts. Default a standalone draw to one independent strict group. Retain multi-draw groups, ordered phases, sequence, effects and explicit edges. Derive compute storage accesses from ordered reads and complete writes, preserving ranges and in-place reads.
- [ ] Define when work IDs and kinds become fixed, how concurrent encoders publish unique names and how forward references resolve at the join. Keep recording free of heap allocation. Validate all groups before culling, including missing producers, duplicate IDs and sequences, stale bindings, invalid layouts and uncovered reads. Preserve diagnostic work and version IDs.
- [ ] Replace duplicate packet/declaration matching in the [compiler](vendor/vrx/src/compiler/graph.c). Preserve standalone logical analysis, explicit frames, sealed retries, pinning and [frozen group and instance checks](vendor/vrx/src/backend/validate.c). Define cancellation and presentation outcomes in the [managed renderer](vendor/vrx/src/renderer.c). Keep submitted, skipped, empty and failed frames distinguishable.
- [ ] Migrate graph callers in the [Flecs example](examples/flecs_render_graph/), [tests](vendor/vrx/tests/), [graph workloads](benchmarks/vrx/gpu/graph/) and [asteroid probes](benchmarks/vrx/gpu/asteroids/). Remove obsolete execution declarations and positional edits. Keep the [historical matrix control](benchmarks/vrx/gpu/asteroids/build.sh) reproducible from its pinned sources. Exercise shuffled workers, dead branches, split and combined draws, substitutions across copies and dispatches, cancellation and fence reuse.

**Done when** the example expresses each draw and dispatch once using public APIs. The overlay records first, both producers precede it in the live schedule, and **V** changes only the presentation root. Invalid inputs still fail before culling and corrupted selections fail before unmap.

### 7I.3 Verify the example and graph workloads

Requires 7I.2. Compare against the controls captured in 7I.1.

- [ ] Repeat the [paused image and window checks](docs/benchmarks/compact-asteroids.md#images-and-live-work) on SDL GPU and Vulkan in both modes, including resize, population changes, arrows, skips and all three slots. Both roots record two draws. Scene emits one draw and no dispatch. Overlay emits two draws and one dispatch. Check both dependencies, the active arrow range and `40N + 8` transferred bytes per submitted frame.
- [ ] Reproduce the [7H graph audit](docs/benchmarks/compact-asteroids.md#graph-control-for-81) across both backends and modes. Compare schedules, reasons, outputs, retirement and byte-identical T2 and generated tables within each mode. Preserve the control for 8.1.
- [ ] Compare old and new recording in alternating order at [96 and 512 bodies](docs/benchmarks/compact-asteroids.md#paired-frame-cost) and on the [10k resident graph and explicit control](docs/benchmarks/execution.md#live-work-and-entry-uploads). Disable inspection. Separate extraction, recording, access expansion, scheduling, validation, CPU and GPU intervals, completed FPS, tails and peak and retained storage. Investigate repeatable regressions before adoption.

**Done when** both roots and the graph controls preserve observable results, work and lifetime guarantees. Document the before and after application code, performance tradeoffs and the verified baseline for 8.1.

## 8. Optimize physical passes and transient memory

Requires [7I](#7i-readable-render-graph-api-and-flecs-example). Isolate planning costs against 7I. Compare both modes against [verified 7H](docs/benchmarks/compact-asteroids.md#graph-control-for-81) and historical [7F.2](TODO-DONE.md#7f2-integrated-execution) (`74f110c`). Preserve live order, effects and explicit frames. Run [shared checks](#implementation-and-verification-checklist) per subsection.

**Milestone 8 is done when** all five subsections are verified, overlapping lifetimes never share unsafe storage, incompatible passes stay separate, and merged and unmerged execution agree on outputs and effects on both backends.

### 8.1 Execution plans and lifetime analysis

[Disable inspection](docs/benchmarks/asteroids.md#public-api-observations-for-81) during timing. Separate active ranges, entry uploads and registered capacity.

- [ ] In `compiler/`, plan one pass per live render group in [operation order](vendor/vrx/src/compiler/graph.c). Preserve work IDs, phases, attachment actions, draw counts and [indexed selection boundaries](docs/benchmarks/instance-addressing.md#group-verification) for independent submission checks.
- [ ] In `graph/`, compute first and last use from the final schedule while expanded accesses are available. Reuse [compact publication](vendor/vrx/src/graph/execution.h). Cover inherited byte ranges, texture subresources, entry values, shared readers, dead branches and roots consumed at exit. Distinguish graph lifetimes from frame allocations and fence retirement. Account for all queues in use, currently one.
- [ ] Check intervals against independent expectations using [partial updates and overlaps](vendor/vrx/tests/graph.c) and [interleaved views](vendor/vrx/tests/integration.c). Compare both compile modes with 7F.2, including parallel emission, sealed retries and rejection of swapped group identities. Rerun the 7H.3 exchanges with group IDs intact.
- [ ] Before comparing memory, strengthen the [execution checker](benchmarks/vrx/gpu/graph/check.py) with independent capacity and peak checks. Reject zero retained span or graph capacity after the 100k peak and a tenfold inflated builder reservation even when both backend rows agree.
- [ ] Measure added planning time, concurrent scratch and retained capacity on [100k repeated reads and 128 unique pairs](docs/benchmarks/execution.md#publication-and-frame-cost). Keep the [10k resident graph versus explicit](docs/benchmarks/execution.md#live-work-and-entry-uploads) control. Separate input resolution, access expansion and lifetime analysis within partition time. Account for work moved from compilation into recording since 7H.
- [ ] Repeat the [7H.3 shared-input comparison](docs/benchmarks/instance-addressing.md#independent-selection-cost) for 10k ordered and permuted reads across 1, 100 and 10k arrays. Match 7H against 7H.1, [7H.2 binary search and checked owners alone](docs/benchmarks/instance-addressing.md#lookup-choice) at equal physical work on both backends. Vary order, validator placement and counters. Separate owner locality, selection allocation and traversal from submission validation. Preserve exact pre-unmap checks, split and combined draws. Report stage times, GPU intervals, completed FPS, live and retained bytes after large and mixed frames. Account for losses against 7H.1 and flag residual uncertainty.

**Done when** intervals match the reference and outputs, diagnostics and retirement remain unchanged. Within each mode, require byte-identical T2 and generated tables against 7H. Compare unchanged encodings byte for byte with 7F.2 and changed encodings by decoded operands and references on the matched matrix workload. Leave merging and pooling disabled.

### 8.2 Physical render-pass optimization

Requires 8.1. Use the [validation measurements](docs/benchmarks/command-validation.md#attribution) to separate validation costs from replay.

- [ ] Merge compatible adjacent render groups after scheduling. Check attachments, clears, loads, stores, resolves, sampling, side effects and synchronization. Preserve required intermediate results. Test intervening copies and dispatches, empty groups and incompatible attachment actions.
- [ ] Vary only physical grouping in the [three-pass clear and load chain](vendor/vrx/tests/support/graph_images.h). Preserve logical draw order, identities and indexed selection boundaries. In merged and separate passes, reject missing, duplicated or swapped groups and indexed/array exchanges with IDs and draw counts intact before replay.
- [ ] Before using [7F.2 view timings](docs/benchmarks/execution.md#live-work-and-entry-uploads), reverse scene, build and backend order. Compare five and 32 warm-ups, isolate submission spikes and confirm steady state before timing 101 frames. Retain evaluation samples and reproduction alongside originals. Keep four clearing views for culling and sharing controls.
- [ ] Compare merged and unmerged execution on SDL GPU and Vulkan in both modes. Check full images, buffer contents, effects and retirement. Count logical groups, physical passes and attachment loads and stores. Distinguish estimated traffic from measured device bytes.

**Done when** a compatible chain uses fewer physical passes, incompatible cases stay separate and both paths preserve outputs and corruption rejection. Report planning, submission, GPU time and completed throughput.

### 8.3 Transient resource ownership and pooling

Requires the lifetime intervals from 8.1 and physical pass boundaries from 8.2.

- [ ] Define ownership and allocation requirements for graph-created buffers and textures separately from borrowed images, persistent registrations and frame uploads. In `resources/`, assign compatible storage only after accounting for physical attachment use, synchronization and outstanding submissions.
- [ ] Pool compatible transient buffers and textures on SDL GPU and Vulkan. Compare output and peak memory with reuse enabled and disabled on each backend. Add physical memory aliasing only on backends that expose it and only when execution guarantees nonoverlapping lifetimes. Emit required reuse barriers.
- [ ] Test simultaneous readers, overlapping and disjoint lifetimes, incompatible allocations, cancellation, failed submission and delayed slot retirement. Verify that an exported result survives its last consumer.

**Done when** compatible disjoint resources demonstrate reuse, unsafe reuse is rejected and both backends match the unpooled reference. Report peak live bytes, allocated and retained capacity, pool hits and misses separately.

### 8.4 Upload placement and staging budgets

Use the scheduled demand from 8.1 and account for the memory budget of 8.3. Keep entry reservations for culled branches whenever any graph work survives. Measure them separately from generated records.

- [ ] Plan [upload placement](docs/benchmarks/placement.md#fixed-asteroids) by producer and CPU read requirements. Verify compatible memory flags, mirrored offsets, alignment, host publication and completion before reuse. Budget additional staging, host copies and directly written bytes separately from GPU transfers. Exercise cancellation and partial writes across slots.
- [ ] Isolate the [6L direct matrix gains](docs/benchmarks/placement.md#placement-decisions) with prerecorded inputs and a separate live preparation control. Compare cached, matrix-local, bulk-local and matrix-direct on both GPU classes in reversed orders. Keep packing and validation timed, capture clocks and extend the run to check latency tails. Require identical images and coverage. Use completed throughput, CPU cost, tails and peak memory to decide placement.
- [ ] Compare [adaptive quotas](docs/benchmarks/staging.md#changing-source-budgets) with fixed partitions at equal capacity after culling and scheduling. Separate planning cost, unused bytes, partition rejections, actual allocation failures and frame tails. Keep the existing path for unknown demand.
- [ ] Repeat the [small-write controls](docs/benchmarks/frame-allocation.md#small-writes-and-persistent-workers) alongside allocator comparisons. For 8,192 ordinary five- and eight-byte writes after [descriptor reuse](docs/benchmarks/frame-allocation.md#ordinary-write-descriptors), vary validation and code placement independently on shared and mirrored staging. Check request independence, zero tails and coverage. Compare reservation time, retries and producer time for individual claims and blocks of 128. Identify which demand is known before producers reserve storage and which becomes known only after scheduling.

**Done when** coverage, output and slot reuse agree with the controls and repeated measurements justify retaining or deferring each placement and quota policy.

### 8.5 Integrated verification

Requires 8.1–8.4.

- [ ] Compare the combined plan with 7H and the matched 7F.2 control. Disable merging, pooling and any new upload policy individually. Repeat in both orders on both backends at equal useful work. Recheck the 8.1 workloads, compatible attachment chain, independent and shared views, partially culled and fully culled graphs.
- [ ] Verify images, buffer contents, ordering, effects and retirement. Report logical and physical pass counts, attachment traffic, actual transfers, peak transient bytes, pool reuse and retained capacity alongside planning time, aggregate CPU, device intervals, completed throughput and latency tails.
- [ ] Run the [permanent external comparisons](#permanent-external-comparisons) and shared checks. Document regressions, decisions and limits before closing 8.

**Done when** both backends match the controls and measurements isolate each retained optimization’s costs and benefits.

## 8B. Persistent render descriptions and incremental ECS updates

Requires 8. Compare persistent descriptions with frame-local recording. Keep stable renderer handles independent of Flecs IDs.

- [ ] Invalidate geometry, material, pipeline and layout changes. Rebuild view visibility, depth, transforms, ordering, bindings and commands from current inputs. Test migration, handle reuse, cancellation and replacement while two views read an older version. Retire descriptions and outputs safely across slots.
- [ ] Repeat [resident materials](docs/benchmarks/placement.md#native-vrx-and-bgfx) at 10k inputs, 256 draws and equal uploads with the final allocator, ordinary and binned producers, persistence and bgfx. Compare IDs, images, grouping, packing, T1, compilation, replay and completed FPS.
- [ ] Replay [clustered and scattered updates](benchmarks/flecs/tools/patterns.py) including the [10–25% crossover](docs/benchmarks/flecs.md#incremental-extraction-and-replay) on both backends. Compare full rebuilds, dirty ranges and multiple page sizes at equal work. Verify unchanged records. Expose changed ranges to scheduling.

**Done when** updates and views match full rebuilds and tracking, migration, packing, rebuild cost, memory, uploads and total frame time justify retention and the table choices for 9.

## 8C. Evaluate temporal scheduling and frame budgets

Requires 8B. Keep [temporal scheduling](docs/architecture.md#target-temporal-scheduling) opt-in. Test a required main view, skippable effect and deferred minimap or reflection shared by two views.

- [ ] Select versions and dependencies before recording. Specify deadlines, per-reader age, invalidation, supersession and priorities independent of phase order. Start with fixed intervals, then stable deadline and priority selection. Test shuffled requests, starvation, bounded backlog and mandatory overruns.
- [ ] Verify versions, order, effects and images against a frame reference on both backends through first use, expiry, camera cuts, resize, replacement, cancellation, failure, late completion and fence reuse.
- [ ] Replay identical bursts and sustained overload in both orders. Compare full updates, application intervals, round-robin and VRX priorities, then isolate measured CPU/GPU estimates. Count every request outcome, queue depth, age distribution and maximum, deadline and budget misses, completed P50/P95/P99, scheduler wall, CPU, GPU and retained bytes. Measure error against full updates and disabled overhead via [permanent controls](#permanent-external-comparisons).

**Done when** required work, freshness and retirement hold under overload. Retain only repeated improvements in budget misses or tails over the best application control at comparable update rates and equal quality limits.

## 9. Add GPU-driven rendering incrementally

Requires 8B with temporal scheduling disabled. Keep indirect capabilities in backend, strategy in compiler and persistent GPU tables in resources.

- [ ] Maintain geometry, material, object and transform tables. Compare dirty ranges and pages, CPU repacking and supported compute scatter across 8B update patterns. Check unchanged records, CPU/GPU time, transfers, copy count and scratch.
- [ ] Allocate frame visibility, instance-index, draw-parameter and argument buffers. Verify CPU-generated indirect T2 against direct and instanced draws before compute frustum culling and argument generation, then evaluate occlusion. Declare indirect and shader reads after writes. Check [empty, partial, full and overflowing outputs](vendor/vrx/tests/support/variable_work.h) for stale records.
- [ ] Extend [direct Vulkan](TODO-DONE.md#6k1-direct-vulkan-reference) and permanent comparisons with supported multi-draw indirect and GPU counts. Match [CPU visibility](docs/benchmarks/flecs.md#visibility-and-reuse). Evaluate bindless resources and meshlets separately.

**Done when** generated work matches reference scenes and improves measured frame time. Select strategies by capability and workload. Keep the best verified compute and indirect controls for 10 and 11.

## 10. Evaluate GPU-generated commands and dynamic state selection

Requires 9. Compare [Vulkan device-generated commands](docs/research.md#gpu-generated-work) with CPU-grouped indirect draws on a supported device. Match visibility, packed geometry and shaders. Vary pipeline and geometry bindings independently after fixed state on mixed and unique scenes.

- [ ] Check limits, empty/full/overflow sequences, preprocessing dependencies and scratch reuse in flight. Audit pipelines, ranges, shader IDs, order and full images.
- [ ] Measure CPU grouping and replay, GPU generation, preprocessing and execution, temporary bytes and completed frame time.

**Done when** matched repeats establish benefits and limits. Retain both existing backend paths. Adopt only repeatable gains preserving behavior.

## 11. Evaluate GPU Work Graphs and dynamic work expansion

Requires 9. Include 10 where supported. Compare [GPU Work Graphs](docs/research.md#gpu-generated-work) inside one operation with optimized compute and indirect hierarchical visibility and LOD on the same supported device and toolchain. Keep external dependencies, synchronization, retirement and strict order outside unordered nodes.

- [ ] Match scenes, cameras, rules, equivalent shaders and memory budgets. Vary expansion against simple frustum culling. Check IDs, LODs, counts, effects, images, empty and maximum expansion, overflow, backing retirement and later readers.
- [ ] Separate initialization from steady CPU submission, GPU time, latency, throughput, traffic, peak scratch, backing memory and observable occupancy.

**Done when** repeated equivalent runs justify adoption or deferral. Keep compute and indirect execution. Record unsupported cases and leave unmeasured comparisons open.

## Permanent external comparisons

Run the [five-path core, threading and scaling controls](benchmarks/external/README.md#integrated-controls) at 8, 8B, 8C and 9 and after replay, synchronization or strategy changes. Keep temporal scheduling off. Use [6K.4](docs/benchmarks/backends.md), [6L](docs/benchmarks/placement.md) and direct Vulkan throughout. From 9, match useful work to compute and indirect controls on the same device.

## Independent follow-ups

### Follow-up from 7H.4

The [Radeon discrepancy](docs/benchmarks/compact-asteroids.md#cross-device-projection) leaves the [8.1 matrix shader](benchmarks/vrx/gpu/graph/scene.vert) unaffected.

- [ ] Rebuild the [compact shader](support/rendering/shaders/asteroids.vert) matrix from separately rounded projected columns. Match the final matrix-vector multiply, retain 16 B bodies and references and preserve draw order. [Regenerate and validate](support/rendering/README.md).
- [ ] Reproduce `33e85b4` on affected RADV. Require byte-identical same-device offscreen BGRA against the matrix control across [seven cases](docs/data/vrx-7h4/asteroids/paused.csv), both roots and modes, Vulkan on Radeon and RTX and SDL on RTX. Check [RTX windows](benchmarks/vrx/gpu/asteroids/run.sh) for resize, arrows, skips and slot reuse. Track [Radeon presentation](#follow-ups-from-6k) separately.
- [ ] Repeat [paired matrix runs](docs/benchmarks/compact-asteroids.md#paired-frame-cost) on both RTX backends and roots at 96 and 512 bodies (3,848 and 20,488 compact bytes). Disable inspection. Alternate four rounds of 32 warm-ups and 3,001 frames. Separate CPU stages and tails, GPU intervals and completed FPS from image validation.

## Conditional research

### Follow-up from 7F.2

- [ ] Before reconsidering [combined-pair insertion](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/pair.patch), add a rejection fixture with ordered edges B → A, C → A, A → B, A → C and a read by A of B's output. With declarations A, B, C, 7E reports A/B and insertion reports A/C. Require matching cycle diagnostics across the control and candidate, including public and compiler schedules.

### Follow-up from 7D

- [ ] Test [SDL buffer tracking](docs/benchmarks/scheduled-copies.md#scaling-and-sdl-tracking) at 100k and 1M unique draws through direct SDL and VRX. Change only per-command-buffer lookup against stock SDL. Match commands, bindings, placement, addresses, full images and retention. Audit separately, time both orders and report wall, process CPU, FPS and added memory before pursuing upstream changes. Keep stock SDL controls.

### Follow-ups from 6K

- [ ] Before enabling [first index or changing the indexed draw](docs/benchmarks/backends.md#addressing-and-t2), isolate the asteroid wall-time variation with fixed bins, alternating handles and widths, dynamic slices and both counter settings. Preserve the current slice control.
- [ ] Recheck [secondary GPU presentation](docs/benchmarks/native-execution.md#reproduction-and-limits) when a Radeon-driven display is available. Both backends passed offscreen and failed presentation on the NVIDIA desktop with forced RADV.

### Follow-ups from 6L

- [ ] Before selecting a native push-constant path, repeat the [binding controls](docs/benchmarks/placement.md#shader-binding-and-synchronization-controls) in VRX on both devices. Capture clocks and isolate the Radeon 50k-draw timestamp sensitivity before attributing changes to shaders or barriers.

## Performance and regression tracking

For each milestone, update the relevant [benchmark report](docs/benchmarks.md) and link the raw snapshot under the [retention policy](AGENTS.md#vrx-benchmark-retention). Compare matching workloads with both the preceding milestone and Milestone 1. Document changed measurement boundaries and missing data.

| Area | Report as instrumentation becomes available |
|---|---|
| CPU | Recording and compilation time per input draw, separate stage timings and total elapsed time |
| Commands | T1 bytes per input draw, T2 bytes per emitted draw, input draws per emitted draw |
| Memory | Peak working bytes and metadata bytes per allocation |
| Uploads | Useful bytes divided by transferred bytes, requested copies per emitted copy |
| Parallelism | Single-worker recording time divided by recording time with N workers |
| GPU | Command-buffer time, isolated copy throughput and CPU submission and wait times |
| Variability | Sample count, median, P95 and P99 where supported by raw samples |

## Implementation and verification checklist

- Update [contracts](vendor/vrx/README.md) and types first, then implementation, consumers, examples and tests. Verify [dependency direction](docs/architecture.md) and public-only includes for consumers. Remove obsolete files, contracts and build inputs.
- Keep [test commands](vendor/vrx/README.md#tests) and [benchmarks](benchmarks/README.md) current. Run the full warnings-as-errors suite with `bash vendor/vrx/tests/run.sh --gpu` including portable, graph, image and Vulkan lifetime checks. Run `--placement` on compatible devices.
- Run `bake rebuild` after public header changes, `bake rebuild -r`, [example rebuilds on both backends](examples/smoke.sh) via `bash examples/smoke.sh`, configured lint and type checks, and `bash benchmarks/run.sh --gpu` for CPU, images and timestamps.
- Complete the [performance comparison](#performance-and-regression-tracking) and link unresolved regressions before closure.
