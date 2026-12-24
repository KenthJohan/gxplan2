# VRX implementation roadmap

See [completed milestones](TODO-DONE.md), [design references](docs/research.md), and the [agent workflow](AGENTS.md#vrx-roadmap-workflow).

Worker recording order can vary. Establish legal order before optimizing. Preserve declared outputs and side effects.

**Next → [8.1 Execution plans and lifetime analysis](#81-execution-plans-and-lifetime-analysis).** Start with [8.1.1](#811-compile-a-reusable-plan). Compile a stable graph once and let each render group accept a changing draw list every frame.

The [Radeon image discrepancy](#follow-up-from-7h4) is independent of 8.1. After 8, complete 8B. Then 8C and 9 can proceed independently. Both 10 and 11 depend on 9.

## Architecture and module boundaries

Follow the [implemented pipeline](docs/architecture.md#current-recording-and-ordering) and [target dependencies](docs/architecture.md#target-module-dependencies). Keep packets in recording, dependencies and lifetimes in graph, physical plans and T2 in compiler, allocation and retirement in resources, validation and execution in backend.

## 8. Optimize physical passes and transient memory

Requires [7I](TODO-DONE.md#7i-readable-render-graph-api-and-flecs-example). Use [7I frame-local recording](docs/benchmarks/recording.md#execution-control-for-81) (`11be242`) as the reference for reuse. Compare both modes against [verified 7H](docs/benchmarks/compact-asteroids.md#graph-control-for-81) and historical [7F.2](TODO-DONE.md#7f2-integrated-execution) (`74f110c`). Preserve standalone analysis, explicit frames, live order and effects. Run [shared checks](#implementation-and-verification-checklist) per subsection.

**Milestone 8 is done when** all five subsections are verified. Compatible frame changes reuse one compiled plan. Overlapping lifetimes never share unsafe storage, incompatible passes stay separate, and merged and unmerged execution agree on outputs and effects on both backends.

### 8.1 Execution plans and lifetime analysis

Implement the [target compilation pipeline](docs/architecture.md#target-compilation-pipeline) before pass merging or pooling. A group is a scheduling boundary. Adding elements to its draw list must not add graph nodes or repeat dependency analysis.

| Change | Required behavior |
|---|---|
| Add, remove or hide objects, change camera, transforms, draw or instance counts, depth or dispatch dimensions | Populate the current frame within declared groups, ordering rules and access bounds. Reuse the plan. |
| Switch declared outputs, including scene and overlay | Select the corresponding live work and lifetimes, preserving observable effects. Reuse the plan. |
| Replace compatible meshes, materials or pipelines, resize a compatible target or grow a buffer | Rebind or reallocate as needed. Recheck layout, coverage, sharing and synchronization assumptions. Reuse the plan when they hold. |
| Change graph operations, ordering rules, effects or dependencies, or require a different layout or sharing contract | Reject use of the old plan for that change. Compile a new definition explicitly. Invalid frame data and budget failures remain errors. |

#### 8.1.1 Compile a reusable plan

- [ ] Define public contracts for a graph definition, immutable execution plan and frame instance. Declare stable work and version IDs, phases, attachment actions, access roles, range relationships, allowed sharing, effects and roots once. Allow variable-length draw lists and parameterized copy and dispatch ranges. Keep each concrete draw selection in one place.
- [ ] In `graph/`, validate every branch before culling. Reject imported color loads whether selected or dead, with work and version IDs. Compile dependencies and legal order for supported root choices. Preserve order paths through dead groups and distinguish guaranteed writes from potential writes. Define which producers remain necessary when a draw list becomes empty.
- [ ] Derive first and last use from each live schedule on the current single queue. Check inherited byte ranges, texture subresources, entry values, shared readers and exit roots against independent expectations for [partial updates](vendor/vrx/tests/graph.c) and [interleaved views](vendor/vrx/tests/integration.c). Keep these intervals separate from allocation capacity and fence retirement.
- [ ] In `compiler/`, retain the [compact schedule](vendor/vrx/src/graph/execution.h), synchronization requirements and one physical pass per live render group. Own all plan metadata after the definition is released. Exclude worker pointers, frame handles, command bytes and generated tables. Define plan replacement and release while frames still reference an earlier revision.

**Done when** one build produces a self-contained plan whose supported schedules, dependencies, diagnostics and lifetimes agree with fresh analysis. Releasing the definition and reusing compiler scratch leave the plan valid.

#### 8.1.2 Populate dynamic draw lists

Requires 8.1.1.

- [ ] Bind each frame to a plan revision and a fresh slot generation. Let exclusive workers append zero or more draws per group without heap allocation. After joining, check all selections, generations, layouts, active ranges, initialized coverage, overlap and alias constraints before selecting live work. Test a growing range that crosses a write boundary. Reject new hazards explicitly. Preserve live clears and effects even with empty draw lists.
- [ ] Share ordering, batching, table generation, T2 emission and submission with frame-local recording. Freeze actual draw counts, work IDs, geometry ranges and [indexed selections](docs/benchmarks/instance-addressing.md#group-verification) per frame. Reject swapped group IDs before unmap. Separately exchange valid vertex offsets across a copy or dispatch with IDs and counts intact. Require rejection before unmap and successful retry with restored commands. Repeat the 7H.3 exchanges, split and combined draws and parallel emission.
- [ ] Exercise cancellation, skip, empty and failed frames, stale handles, compatible growth, replacement and delayed fences across all three slots. Preserve the old frame's bindings until completion. Verify that a rejected frame leaves the plan usable and that the [example](examples/flecs_render_graph/) reports recording errors after cancellation.
- [ ] Move the Flecs example's stable declarations to setup. Vary population, projection, active arrow range and dispatch size per frame. Switch **V** between both roots and read **G** from frame statistics. Repeat the [7I window and title checks](docs/benchmarks/recording.md#window-and-title-checks) with one plan through resize, population changes and slot reuse. Keep Flecs outside VRX.

**Done when** both backends and modes match fresh recording across compatible changes and reject out-of-contract accesses before execution. Changing the population or selecting either root never rebuilds the graph.

#### 8.1.3 Verify reuse and measure frame cost

Requires 8.1.2. Keep standalone inspection outside timing. Track the [small-frame compile cost and Vulkan variation](docs/benchmarks/recording.md#regression-investigation).

- [ ] Count definition compilations, dependency builds, schedule builds and frame instantiations independently. With fixed dependencies, grow a draw list from zero to 10k elements, shrink it and refill it with different compatible bindings. Vary instance count independently. Require one initial plan build and zero graph rebuilds across the sequence, including buffer growth. Introduce a new dependency and verify rejection, explicit replacement and reuse of the replacement.
- [ ] Alternate fresh graph compilation and plan reuse at equal work on the [7I compact and 10k resident controls](docs/benchmarks/recording.md#paired-frame-cost). Retain the 10k explicit baseline. Report cold build cost, steady frame cost, rebuild reasons, frames to recover setup cost and retained plan bytes. Time preparation, binding, validation, sorting, batching and emission separately from graph compilation.
- [ ] Before comparing memory, strengthen the [execution checker](benchmarks/vrx/gpu/graph/check.py) with independent capacity and peak checks. Reject zero retained span or graph capacity after the 100k peak and a tenfold inflated builder reservation even when both backend rows agree.
- [ ] Measure planning time, concurrent scratch and retained capacity on [100k repeated reads and 128 unique pairs](docs/benchmarks/execution.md#publication-and-frame-cost). Separate input resolution, access expansion, scheduling and lifetime analysis. Account for work moved from compilation into recording since 7H.
- [ ] Repeat the [7H.3 shared-input comparison](docs/benchmarks/instance-addressing.md#independent-selection-cost) for 10k ordered and permuted reads across 1, 100 and 10k arrays. Match 7H against 7H.1, [7H.2 binary search and checked owners alone](docs/benchmarks/instance-addressing.md#lookup-choice) at equal physical work on both backends. Vary order, validator placement and counters. Separate owner locality, selection allocation and traversal from submission validation. Preserve exact pre-unmap checks, split and combined draws. Report stage times, GPU intervals, completed FPS, live and retained bytes after large and mixed frames. Account for losses against 7H.1 and flag residual uncertainty.

**Done when** build counters prove reuse, measurements isolate its costs and the [7I audit](docs/benchmarks/recording.md#execution-control-for-81) preserves outputs and retirement. Within each mode, require byte-identical T2 and generated tables against 7H for matching inputs and generations. Compare unchanged encodings byte for byte with 7F.2 and changed encodings by decoded operands and references on the matched matrix workload.

**8.1 is done when** 8.1.1–8.1.3 pass with merging and pooling disabled. Compatible changes perform zero further graph compilations and each submitted frame has independently validated current commands.

### 8.2 Physical render-pass optimization

Requires 8.1. Use the [validation measurements](docs/benchmarks/command-validation.md#attribution) to separate validation costs from replay.

- [ ] Compile merge decisions for adjacent groups in each supported live schedule. Check attachments, clears, loads, stores, resolves, sampling, effects and synchronization. Merge only where the declared bindings guarantee compatibility. Vary draw counts, empty groups and roots on the same plan. Preserve intermediate results across intervening copies and dispatches.
- [ ] Vary only physical grouping in the [three-pass clear and load chain](vendor/vrx/tests/support/graph_images.h). Preserve logical draw order, identities and indexed selection boundaries. In merged and separate passes, reject missing, duplicated or swapped groups and indexed/array exchanges with IDs and draw counts intact before replay.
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

- [ ] Invalidate affected element descriptions on geometry, material, pipeline or layout changes. Apply the [8.1 compatibility rules](#81-execution-plans-and-lifetime-analysis) separately to the plan. Rebuild visibility, depth, transforms, ordering, bindings and commands per view. Test additions, removals, migration, handle reuse, cancellation and replacement while two views read an older version. Retire descriptions and outputs safely across slots.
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
