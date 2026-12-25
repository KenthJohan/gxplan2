# VRX implementation roadmap

See [completed milestones](TODO-DONE.md), [design references](docs/research.md), and the [agent workflow](AGENTS.md#vrx-roadmap-workflow).

Worker recording order can vary. Establish legal order before optimizing. Preserve declared outputs and side effects.

**Next → [8.2.1 Validate array transforms before pass merging](#821-validate-array-transforms-before-pass-merging).** Keep merging disabled until submission detects an incorrect effective model matrix. For performance work, prioritize the two [binding regressions](#follow-up-from-813) independently of pass merging.

The [Radeon image discrepancy](#follow-up-from-7h4) is independent of 8.1. After 8, complete 8B. Then 8C and 9 can proceed independently. Both 10 and 11 depend on 9.

## Architecture and module boundaries

Follow the [implemented pipeline](docs/architecture.md#current-recording-and-ordering) and [target dependencies](docs/architecture.md#target-module-dependencies). Keep packets in recording, dependencies and lifetimes in graph, physical plans and T2 in compiler, allocation and retirement in resources, validation and execution in backend.

## 8. Optimize physical passes and transient memory

Requires [7I](TODO-DONE.md#7i-readable-render-graph-api-and-flecs-example). Use [7I frame-local recording](docs/benchmarks/recording.md#execution-control-for-81) (`11be242`) as the reference for reuse. Compare both modes against [verified 7H](docs/benchmarks/compact-asteroids.md#graph-control-for-81) and historical [7F.2](TODO-DONE.md#7f2-integrated-execution) (`74f110c`). Preserve standalone analysis, explicit frames, live order and effects. Run [shared checks](#implementation-and-verification-checklist) per subsection.

**Milestone 8 is done when** all five subsections are verified. Compatible frame changes reuse one compiled plan. Overlapping lifetimes never share unsafe storage, incompatible passes stay separate, and merged and unmerged execution agree on outputs and effects on both backends.

### 8.1 Execution plans and lifetime analysis

**Verified** [8.1](TODO-DONE.md#81-execution-plans-and-lifetime-analysis) covers [compilation and lifetimes](TODO-DONE.md#811-compile-a-reusable-plan), [dynamic lists](TODO-DONE.md#812-populate-dynamic-draw-lists) and [reuse verification and cost](TODO-DONE.md#813-verify-reuse-and-measure-frame-cost). Frames that meet the [compatibility rules](TODO-DONE.md#81-execution-plans-and-lifetime-analysis) reuse the schedule. Submission checks geometry, counts, pipeline, material and indexed selections. Keep plan reuse opt-in until the [resident and distinct-producer regressions](#follow-up-from-813) are resolved.

### 8.2 Physical render-pass optimization

Requires 8.1. Use the [validation measurements](docs/benchmarks/command-validation.md#attribution) to separate validation costs from replay.

**8.2 is done when** both subsections pass and merged and separate execution enforce the same draw checks before unmap.

#### 8.2.1 Validate array transforms before pass merging

The [compiler](vendor/vrx/src/compiler/instances.c) omits array transforms from frozen draw selections. The [validator](vendor/vrx/src/backend/validate.c) checks only that a matrix was supplied. [Exchanging two valid matrices](docs/benchmarks/dynamic-lists.md#array-transform-validation) across a copy or dispatch changed the image while geometry, group IDs, counts and final buffer bytes still matched.

- [ ] Extend the [draw contract](vendor/vrx/README.md#draw-contract) to check each graph array draw's effective model matrix against its recorded value independently of T2. Cover both explicit pushes and inherited state when the [emitter](vendor/vrx/src/compiler/emit.c) omits a repeated matrix.
- [ ] Extend the [overwrite tests](vendor/vrx/tests/support/compute_images.h) with two array groups using the same geometry binding and different transforms. Swap only the matrix payloads across a copy, then repeat across a dispatch. Within one pass, test both a missing update that leaves a stale matrix and a valid repeated transform.
- [ ] Run fresh recording and plan reuse in both modes on SDL GPU and Vulkan. Measure submission cost and retained bytes per emitted draw against the [8.1 controls](docs/benchmarks/dynamic-lists.md#selection-and-memory-cost).

**Done when** each invalid stream fails with the same slot still mapped and no work submitted. Restoring the commands permits retry and reproduces the full reference image and buffer contents. Valid inherited transforms pass.

#### 8.2.2 Merge compatible render passes

Requires [8.2.1](#821-validate-array-transforms-before-pass-merging). Keep the [smallest ready work ID](vendor/vrx/README.md#dependencies-and-liveness) first in every comparison. Vary only physical grouping. Test [alternative schedules](#follow-up-from-822) separately after verification.

- [ ] Compile merge decisions for adjacent groups in each supported live schedule. Check attachments, clears, loads, stores, resolves, sampling, effects and synchronization. Merge only where the declared bindings guarantee compatibility. Vary draw counts, empty groups and roots on the same plan. Preserve intermediate results across intervening copies and dispatches.
- [ ] Use the [three-pass clear and load chain](vendor/vrx/tests/support/graph_images.h). Preserve logical draw order, identities and indexed selection boundaries. In merged and separate passes, reject missing, duplicated or swapped groups, indexed/array exchanges and incorrect inherited transforms before unmap. Keep IDs and draw counts intact in the draw exchanges.
- [ ] Before using [7F.2 view timings](docs/benchmarks/execution.md#live-work-and-entry-uploads), reverse scene, build and backend order. Compare five and 32 warm-ups, isolate submission spikes and confirm steady state before timing 101 frames. Retain evaluation samples and reproduction alongside originals. Keep four clearing views for culling and sharing controls.
- [ ] Compare merged and unmerged execution on SDL GPU and Vulkan in both modes. Check full images, buffer contents, effects and retirement. Count logical groups, physical passes and attachment loads and stores. Distinguish estimated traffic from measured device bytes.

**Done when** a compatible chain uses fewer physical passes, incompatible cases stay separate and both paths preserve outputs and corruption rejection. Report planning, submission, GPU time and completed throughput.

### 8.3 Transient resource ownership and pooling

Requires the lifetime intervals from 8.1 and physical pass boundaries from 8.2.

- [ ] Compile transient lifetime and compatibility constraints for graph-created buffers and textures. Keep borrowed images, persistent registrations and frame uploads distinct. In `resources/`, bind actual storage per frame using active sizes, physical attachment use, synchronization and outstanding submissions. Grow or replace compatible storage without recompiling. Test smaller and larger allocations with earlier frames in flight.
- [ ] Pool compatible transient buffers and textures on SDL GPU and Vulkan. Compare output and peak memory with reuse enabled and disabled on each backend. Add physical memory aliasing only on backends that expose it and only when execution guarantees nonoverlapping lifetimes. Emit required reuse barriers.
- [ ] Test simultaneous readers, overlapping and disjoint lifetimes, incompatible allocations, cancellation, failed submission and delayed slot retirement. Verify that an exported result survives its last consumer.

**Done when** compatible disjoint resources demonstrate reuse, unsafe reuse is rejected and both backends match the unpooled reference. Report peak live bytes, allocated and retained capacity, pool hits and misses separately.

### 8.4 Upload placement and staging budgets

Use the plan's access requirements from 8.1 and the memory budget of 8.3. Resolve actual upload demand from each frame's reservations and live draws. Keep entry reservations for culled branches whenever any graph work survives. Measure them separately from generated records.

- [ ] Plan [upload placement](docs/benchmarks/placement.md#fixed-asteroids) by producer and CPU read requirements. Verify compatible memory flags, mirrored offsets, alignment, host publication and completion before reuse. Budget additional staging, host copies and directly written bytes separately from GPU transfers. Exercise cancellation and partial writes across slots.
- [ ] Isolate the [6L direct matrix gains](docs/benchmarks/placement.md#placement-decisions) with prerecorded inputs and a separate live preparation control. Compare cached, matrix-local, bulk-local and matrix-direct on both GPU classes in reversed orders. Keep packing and validation timed, capture clocks and extend the run to check latency tails. Require identical images and coverage. Use completed throughput, CPU cost, tails and peak memory to decide placement.
- [ ] Compare [adaptive quotas](docs/benchmarks/staging.md#changing-source-budgets) with fixed partitions at equal capacity after culling and scheduling. Separate planning cost, unused bytes, partition rejections, actual allocation failures and frame tails. Keep the existing path for unknown demand.
- [ ] Repeat the [small-write controls](docs/benchmarks/frame-allocation.md#small-writes-and-persistent-workers) alongside allocator comparisons. For 8,192 ordinary five- and eight-byte writes after [descriptor reuse](docs/benchmarks/frame-allocation.md#ordinary-write-descriptors), vary validation and code placement independently on shared and mirrored staging. Check request independence, zero tails and coverage. Compare reservation time, retries and producer time for individual claims and blocks of 128. Identify which demand is known before producers reserve storage and which becomes known only after scheduling.

**Done when** coverage, output and slot reuse agree with the controls and repeated measurements justify retaining or deferring each placement and quota policy.

### 8.5 Integrated verification

Requires 8.1–8.4.

- [ ] Compare the combined plan with 7I, 7H and the matched 7F.2 control. Disable plan reuse, merging, pooling and any new upload policy individually. Repeat in both orders on both backends at equal useful work. Recheck the 8.1 growth and invalidation cases, compatible attachment chain, independent and shared views, partially culled and fully culled graphs.
- [ ] Verify images, buffer contents, ordering, effects and retirement. Report logical and physical pass counts, attachment traffic, actual transfers, peak transient bytes, pool reuse and retained capacity alongside planning time, aggregate CPU, device intervals, completed throughput and latency tails.
- [ ] Run the [permanent external comparisons](#permanent-external-comparisons) and shared checks. Document regressions, decisions and limits before closing 8.

**Done when** both backends match the controls and measurements isolate each retained optimization’s costs and benefits.

## 8B. Persistent render descriptions and incremental ECS updates

Requires 8. Compare persistent element descriptions with rebuilding draw lists each frame using the same compiled plan. Keep stable renderer handles independent of Flecs IDs.

- [ ] Invalidate affected element descriptions on geometry, material, pipeline or layout changes. Apply the [8.1 compatibility rules](TODO-DONE.md#81-execution-plans-and-lifetime-analysis) separately to the plan. Rebuild visibility, depth, transforms, ordering, bindings and commands per view. Test additions, removals, migration, handle reuse, cancellation and replacement while two views read an older version. Retire descriptions and outputs safely across slots.
- [ ] Repeat [resident materials](docs/benchmarks/placement.md#native-vrx-and-bgfx) at 10k inputs, 256 draws and equal uploads with the final allocator, ordinary and binned producers, persistence and bgfx. Compare IDs, images, grouping, packing, T1, compilation, replay and completed FPS.
- [ ] Replay [clustered and scattered updates](benchmarks/flecs/tools/patterns.py) including the [10–25% crossover](docs/benchmarks/flecs.md#incremental-extraction-and-replay) on both backends. Compare full rebuilds, dirty ranges and multiple page sizes at equal work. Verify unchanged records. Expose changed ranges to scheduling.

**Done when** updates and views match full rebuilds and tracking, migration, packing, rebuild cost, memory, uploads and total frame time justify retention and the table choices for 9.

## 8C. Evaluate temporal scheduling and frame budgets

Requires 8B. Keep [temporal scheduling](docs/architecture.md#target-temporal-scheduling) opt-in. Test a required main view, skippable effect and deferred minimap or reflection shared by two views.

- [ ] Select among declared producers, retained versions and roots before recording. Vary freshness and priority within the compiled choices without rebuilding dependencies each frame. Specify deadlines, per-reader age, invalidation and supersession independently of phase order. Start with fixed intervals, then stable deadline and priority selection. Test shuffled requests, starvation, bounded backlog and mandatory overruns.
- [ ] Verify versions, order, effects and images against a frame reference on both backends through first use, expiry, camera cuts, resize, replacement, cancellation, failure, late completion and fence reuse.
- [ ] Replay identical bursts and sustained overload in both orders. Compare full updates, application intervals, round-robin and VRX priorities, then isolate measured CPU/GPU estimates. Count every request outcome, queue depth, age distribution and maximum, deadline and budget misses, completed P50/P95/P99, scheduler wall, CPU, GPU and retained bytes. Measure error against full updates and disabled overhead via [permanent controls](#permanent-external-comparisons).

**Done when** required work, freshness and retirement hold under overload. Retain only repeated improvements in budget misses or tails over the best application control at comparable update rates and equal quality limits.

## 9. Add GPU-driven rendering incrementally

Requires 8B with temporal scheduling disabled. Keep indirect capabilities in backend, strategy in compiler and persistent GPU tables in resources.

- [ ] Maintain geometry, material, object and transform tables. Compare dirty ranges and pages, CPU repacking and supported compute scatter across 8B update patterns. Check unchanged records, CPU/GPU time, transfers, copy count and scratch.
- [ ] Compile dependencies from compute writes to indirect and shader reads. Bind visibility, instance-index, draw-parameter and argument buffers per frame. Verify CPU-generated indirect T2 against direct and instanced draws before compute frustum culling and argument generation, then evaluate occlusion. Vary GPU draw counts on one plan. Check [empty, partial, full and overflowing outputs](vendor/vrx/tests/support/variable_work.h) for stale records.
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

Report explicit VRX, frame-local graphs and reused plans separately against [bgfx sequential views](benchmarks/external/bgfx.c). Match physical work, images and upload bytes. Separate ordinary and producer-grouped inputs, cold compilation and steady execution.

## Independent follow-ups

### Follow-up from 8.1.3

Prioritize the two [binding regressions](docs/benchmarks/reuse.md#what-changes-each-frame) independently. Vary version count separately from draw count. Time [sharing and draw permissions](vendor/vrx/src/compiler/instantiate.c) separately and repeat throughput runs without the extra timers.

- [ ] **128 distinct producers.** Compare the 32,896-pair scan with checking each version against its slot and length parameter once. For alias detection within each backing, compare pairwise checks with a [scan in offset order](vendor/vrx/src/graph/dependencies.c) on [shared buffer reservations](benchmarks/vrx/gpu/graph/run.c). Count comparisons and include sorting in binding time. Accept disjoint and touching ranges and legal same-slot reuse. Reject inconsistent translations, conflicting lengths and all overlaps across slots, including partial and nested ranges. Preserve image subresource checks.
- [ ] **10k resident inputs, one emitted draw.** Test indexing each group's declared reads by version and role at setup. Avoid repeating range checks already proved by the join. Keep exact subrange checks for restricted reads, including culled groups and reads crossing an overwrite. Measure checks per input, binding time, setup cost and retained bytes.
- [ ] **Verify both changes separately and together.** Repeat the [paired controls](docs/benchmarks/reuse.md#paired-frame-cost) on both backends at equal physical work. Report plan versus fresh and each versus 7I, including the fresh 100k repeated-read slowdown. Keep the explicit baseline and [compact tails](docs/benchmarks/reuse.md#compact-repeat). Require matching outputs, pre-unmap rejection, zero graph rebuilds on compatible frames and no heap allocation during binding. Compare process CPU and completed FPS against fresh recording for both regressions, since GPU time can hide CPU losses.
- [ ] Investigate [shared-input losses against 7H.1](docs/benchmarks/reuse.md#attribution-and-limits) with identical owner order and exact selections. Isolate packet traversal and validation locality, preserve mixed and split table checks and compare CPU cost, completed rates and capacity on both backends.

### Follow-up from 8.2.2

After [8.2.2](#822-merge-compatible-render-passes), test whether [scheduling for pass adjacency](docs/research.md#scheduling-and-pass-merging) helps enough to justify a different policy. Keep the experiment in benchmarks and the public ordering contract unchanged. This does not block 8.3.

- [ ] With identical work IDs and inputs, compare the current order with a deterministic schedule that runs independent prerequisites of a load before its clear when legal. For example, generate arrows before drawing the scene. Run both schedules with merging off and on. Use both [Flecs roots](examples/flecs_render_graph/src/graph.c), the [already adjacent chain](vendor/vrx/tests/support/graph_images.h) and a [required intervening overwrite](vendor/vrx/tests/support/compute_images.h).
- [ ] Preserve live work, dependency reasons, strict order, draw identities and indexed boundaries under shuffled recording. Recompute lifetimes, copy boundaries, synchronization and merge decisions for each order. Check full images, buffer contents, effects and retirement on SDL GPU and Vulkan.
- [ ] Reverse run order and repeat. Report physical passes, emitted barriers where observable, peak live bytes, setup time, process CPU, GPU time, completed FPS and latency tails. Isolate the cost of reordering with merging off.

**Done when** the controls agree on outputs and effects and the report recommends pursuing or deferring a policy change. Pursue it only if frame time or throughput repeatedly improves over the current order with merging enabled and the gain justifies memory and tail costs.

### Readability after 8.1

- [ ] Name the scene and overlay root choices in the [Flecs example](examples/flecs_render_graph/src/graph.c) so the meaning of `show_arrows` is explicit at setup and selection. Repeat the [window and title checks](docs/benchmarks/dynamic-lists.md#window-and-title-checks) with both roots on one plan.
- [ ] Remove duplicate layout calculations in the [recording joins](vendor/vrx/src/recording/graph.c) and give [fresh expansion](vendor/vrx/src/recording/logical.c) and [plan validation](vendor/vrx/src/compiler/instantiate.c) one definition of each packet's reads. Preserve the separate scheduling paths, [command and table equivalence](docs/benchmarks/reuse.md#counting-builds-and-checking-execution) and [scratch bounds](docs/benchmarks/reuse.md#scratch-and-retained-capacity).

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
| CPU | Graph build count and time per definition, instantiation per frame, recording and command generation per input draw, separate stages and total elapsed time |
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
