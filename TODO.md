# VRX implementation roadmap

See [completed milestones](TODO-DONE.md), [design references](docs/research.md), and the [agent workflow](AGENTS.md#vrx-roadmap-workflow).

Worker recording order can vary. Establish legal order before optimizing. Preserve declared outputs and side effects.

**Next → [8C. Evaluate temporal scheduling and frame budgets](#8c-evaluate-temporal-scheduling-and-frame-budgets).** Start with the [retained view image checks](#retained-view-image-checks). Then [8D](#8d-consolidate-internal-data-structures) consolidates CPU storage before [9](#9-add-gpu-driven-rendering-incrementally) introduces GPU-driven rendering. Both 10 and 11 depend on 9.

The highest performance priority is [separating Flecs extraction from revision costs](#flecs-extraction-and-revision-costs). The [incremental Flecs example](#incremental-flecs-example), [remaining frame costs](#follow-up-from-8b) and [Radeon image discrepancy](#follow-up-from-7h4) can proceed independently.

## Architecture and module boundaries

Follow the [implemented pipeline](docs/architecture.md#current-recording-and-ordering) and [target dependencies](docs/architecture.md#target-module-dependencies). Keep packets in recording, dependencies and lifetimes in graph, physical plans and T2 in compiler, allocation and retirement in resources, validation and execution in backend.

## 8C. Evaluate temporal scheduling and frame budgets

Requires [8B](TODO-DONE.md#8b-persistent-render-descriptions-and-incremental-ecs-updates). Keep [temporal scheduling](docs/architecture.md#target-temporal-scheduling) opt-in. Test a required main view, skippable effect and deferred minimap or reflection shared by two views. Verify [image sensitivity to depth and camera changes](#retained-view-image-checks) before using the 8B fixture as a reference.

- [ ] Select among declared producers, retained versions and roots before recording. Vary freshness and priority within the compiled choices without rebuilding dependencies each frame. Specify deadlines, per-reader age, invalidation and supersession independently of phase order. Start with fixed intervals, then stable deadline and priority selection. Test shuffled requests, starvation, bounded backlog and mandatory overruns.
- [ ] Verify versions, order, effects and images against a frame reference on both backends through first use, expiry, camera cuts, resize, replacement, cancellation, failure, late completion and fence reuse. When a reader skips revisions, accumulate all intervening [changed runs](vendor/vrx/README.md#persistent-render-descriptions) or rebuild its inputs.
- [ ] Replay identical bursts and sustained overload in both orders. Compare full updates, application intervals, round-robin and VRX priorities, then isolate measured CPU/GPU estimates. Count every request outcome, queue depth, age distribution and maximum, deadline and budget misses, completed P50/P95/P99, scheduler wall, CPU, GPU and retained bytes. Measure error against full updates and disabled overhead via [permanent controls](#permanent-external-comparisons).

**Done when** required work, freshness and retirement hold under overload. Retain only repeated improvements in budget misses or tails over the best application control at comparable update rates and equal quality limits.

## 8D. Consolidate internal data structures

Requires [8C](#8c-evaluate-temporal-scheduling-and-frame-budgets). Keep shared storage utilities private to VRX. Preserve the public API, allocation-free worker recording, independent submission checks and fence ownership.

- [ ] Before implementation, refresh the container inventory against the verified 8C revision. Include any request queues, priority ordering, retained versions and reader state. Record owners, address stability, growth and retirement rules. Confirm or revise the scope below against actual callers and save the 8C comparison baseline.

Verify 8D.1–8D.4 separately. Compare each change with its predecessor and the combined result with 8C. Repeat in both orders with identical inputs and physical work. Track cold and warm allocation counts, occupied and retained bytes after a peak, process CPU, completed FPS and latency tails. Repeat the 8C scheduling controls for affected paths.

**Done when** 8D.1–8D.4 pass the [shared checks](#implementation-and-verification-checklist) with equivalent commands, generated tables, images, buffers, diagnostics and retirement on both backends. Record the decision on [8D.5 and 8D.6](#8d5-and-8d6-conditional-container-experiments). Neither experiment blocks 9.

### 8D.1 Share checked array growth and reservation

- [ ] Consolidate geometric growth for [batches](vendor/vrx/src/compiler/batch.c), [upload commands](vendor/vrx/src/compiler/coalesce.c), [arcs](vendor/vrx/src/graph/graph.c), [conflicts](vendor/vrx/src/graph/dependencies.c), [spans and lifetimes](vendor/vrx/src/graph/lifetimes.c). Preserve typed access and initial capacities. Share exact reservation where counts are known, including [frozen inputs](vendor/vrx/src/compiler/instances.c). Test empty arrays, growth boundaries, overflow, allocation failure and retry. Failed growth must preserve the previous contents, count and capacity.

### 8D.2 Unify graph join layout calculations

- [ ] After 8D.1, use one layout builder with checked arithmetic to derive aligned offsets and total bytes for both [recording joins](vendor/vrx/src/recording/graph.c). Reserve once and bind views after growth. Preserve existing column layouts and scratch reuse. Verify [command and table equivalence](docs/benchmarks/reuse.md#counting-builds-and-checking-execution), [scratch bounds](docs/benchmarks/reuse.md#scratch-and-retained-capacity) and zero heap allocations during [plan binding](docs/benchmarks/elements.md#binding).

### 8D.3 Evaluate one payload per joined operation

- [ ] Against 8D.2, compare the separate [render and device arrays](vendor/vrx/src/recording/graph.h) with a union selected by the existing work kind. Verify the estimated 88 B saving per declared operation on x86-64. Vary group count independently of draw count, including device-only, mixed, empty and culled work. Check fresh and reused plans, shuffled recording and sealed retries. Retain the union only if memory savings justify any traversal and frame costs.

### 8D.4 Share atomic reference counting

- [ ] Share checked acquisition and last-release detection across [element revisions and pages](vendor/vrx/src/recording/elements.c) and [execution plans](vendor/vrx/src/compiler/execution.c). Keep publication and destruction with each owner. Verify overflow rejection, cancellation, replacement with two older readers, concurrent releases and exactly one final destruction.

## 9. Add GPU-driven rendering incrementally

Requires [8D](#8d-consolidate-internal-data-structures). Keep [8B persistent descriptions](TODO-DONE.md#8b-persistent-render-descriptions-and-incremental-ecs-updates) optional and temporal scheduling disabled. Keep indirect capabilities in backend, strategy in compiler and persistent GPU tables in resources.

- [ ] Maintain geometry, material, object and transform tables. Replay the [8B update patterns](docs/benchmarks/elements.md#flecs-updates) against a full repack and upload. Compare exact ranges, several page sizes and supported compute scatter on persistent GPU storage. Verify unchanged records and full images through slot reuse. Choose granularity from measured CPU and GPU time, useful and transferred bytes, copy count, scratch and completed frame time. Keep CPU extraction thresholds separate.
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

### Retained view image checks

- [ ] Keep the [three-slot geometry and lifetime checks](vendor/vrx/tests/support/element_images.h). Add overlapping draws with distinct materials on replacement and make the [shader](vendor/vrx/tests/ids.vert) move geometry using the changing camera coefficient. Match full rebuilds pixel for pixel. On the persistent path alone, reverse the depths and reuse the previous camera matrix in separate runs. Each fault must cause an image mismatch in reference and optimized modes on SDL GPU and native Vulkan. Repeat on RTX and Radeon.
- [ ] Exercise real pipeline and instance layout changes across [published revisions](docs/benchmarks/elements.md#correctness-and-lifetime). Reuse the plan for a compatible pipeline replacement. Reject an incompatible layout before unmap, render with a new plan and verify both older views against their original references.

### Flecs extraction and revision costs

Keep [persistent descriptions](vendor/vrx/README.md#persistent-render-descriptions) optional. Preserve the [binding optimizations](docs/benchmarks/elements.md#binding) and group known opaque materials only where order permits.

- [ ] Extend the [8B comparison](benchmarks/external/elements.py) for one current view. Compare a full gather, [exact updates to the existing Flecs cache](benchmarks/flecs/src/Vrx.c) and the same updates with [immutable publication](benchmarks/external/elements.c). Replay all clustered and scattered rates at 100k slots on both backends. Hold the plan, allocator, grouping and draws fixed. Upload 8 MB in one region per frame.
- [ ] Separately retain two readers of the old revision across replacement. Compare immutable publication with full snapshots at equal lifetimes. Preserve each reader's handles, asset definitions and transforms through its last use. In both workloads audit generations, exact changed runs, unchanged records, draw order and full images outside timing.
- [ ] Separate tracking and extraction from directory and page copies, publication, retirement and changed-run traversal. Time per-view resolution separately from projection and packing. Against [8B](vendor/vrx/src/recording/elements.c), vary copy-on-write page size at fixed dirty destinations, then isolate batched handle lookup with identical generation and layout checks. Repeat in both orders without probes. Report process CPU, GPU time, completed FPS, latency tails and peak retained bytes by reader count.

**Done when** the report identifies which costs dominate at each change rate and reader count. Adopt an optimization only if repeated frame gains justify CPU, memory and tail costs at equivalent outputs and lifetimes. Keep full rebuilding available.

### Incremental Flecs example

- [ ] Add one example in `examples/flecs_incremental` using the [public element API](vendor/vrx/include/vrx/vrx_elements.h). Show the previous revision of a mostly static scene beside the current one. Keep a stable handle across a Flecs table move, replace a material, delete an entity and reuse its slot with a new generation. Cancel an edit without changing the published table or handle mapping.
- [ ] Display changed ranges separately from frame uploads. Toggle incremental extraction and full rebuilding with matching output for each view. Document controls and build commands. Extend [example smoke runs](examples/smoke.sh) to cover both modes on both backends. Keep correctness tests in `vendor/vrx/tests/` and timings in `benchmarks/`.

### Follow-up from 8B

- [ ] Isolate the [remaining 10k resident loss](docs/benchmarks/elements.md#paired-results) against fresh recording. Measure the extra permission candidate, packet traversal and validation costs separately. Preserve whole-buffer proofs and exact restricted and sampled reads, including culled groups.
- [ ] Isolate the [96-body scene throughput loss](docs/benchmarks/elements.md#compact-tails) with fresh recording and reused plans in both orders. Split slot acquisition, submission and waits from frame work. Check whether completed FPS still falls at equal GPU work with lower process CPU on both backends. Keep the 512-body and overlay controls.

### Shared inputs after 8.1.3

- [ ] Investigate [shared-input losses against 7H.1](docs/benchmarks/reuse.md#attribution-and-limits) with identical owner order and exact selections. Isolate packet traversal and validation locality, preserve mixed and split table checks and compare CPU cost, completed rates and capacity on both backends.

### Follow-up from 8.2.1

- [ ] Investigate the [100k repeated-matrix cost](docs/benchmarks/transforms.md#submission-cost) separately from pass merging. Compare storing one matrix per draw with storing runs of byte-identical matrices derived from ordered packets. Vary repetition through all-distinct transforms. Keep exact pre-unmap checks per draw, including inherited state and group boundaries. Measure allocation, validation, submission, retained bytes, process CPU and completed FPS on both backends against 8.2.1.

### Follow-up from 8.3

- [ ] Isolate the [optimized 16 MiB mixed upload recording slowdown](docs/benchmarks/transients.md#mixed-upload-timing) against `062eee9`. Alternate run order, repeat with fixed allocation alignment and separate memory writes from reservation and compilation time. Keep reference mode, explicit commands and transferred bytes equal across builds.

### Follow-up from 8.4

- [ ] Isolate the [remaining cost of individual small writes](docs/benchmarks/upload-budgets.md#small-writes). Compare 7G and the current allocator with matched call sites, CPU affinity and code placement. Separate uncontended checks from failed exchanges, including the eight-worker mirrored five-byte result against 8.3. Preserve independent requests, zero tails and coverage. Keep the 128-write blocks as the known-count control.

### Follow-up from 8.2.2

With [8.2.2](TODO-DONE.md#822-merge-compatible-render-passes) verified, test whether [scheduling for pass adjacency](docs/research.md#scheduling-and-pass-merging) helps enough to justify a different policy. Keep the experiment in benchmarks and the public ordering contract unchanged.

- [ ] With identical work IDs and inputs, compare the current order with a deterministic schedule that runs independent prerequisites of a load before its clear when legal. For example, generate arrows before drawing the scene. Run both schedules with merging off and on. Use both [Flecs roots](examples/flecs_render_graph/src/graph.c), the [already adjacent chain](vendor/vrx/tests/support/graph_images.h) and a [required intervening overwrite](vendor/vrx/tests/support/compute_images.h).
- [ ] Preserve live work, dependency reasons, strict order, draw identities and indexed boundaries under shuffled recording. Recompute lifetimes, copy boundaries, synchronization and merge decisions for each order. Check full images, buffer contents, effects and retirement on SDL GPU and Vulkan.
- [ ] Reverse run order and repeat. Report physical passes, emitted barriers where observable, peak live bytes, setup time, process CPU, GPU time, completed FPS and latency tails. Isolate the cost of reordering with merging off.

**Done when** the controls agree on outputs and effects and the report recommends pursuing or deferring a policy change. Pursue it only if frame time or throughput repeatedly improves over the current order with merging enabled and the gain justifies memory and tail costs.

### Readability after 8.1

- [ ] Name the scene and overlay root choices in the [Flecs example](examples/flecs_render_graph/src/graph.c) so the meaning of `show_arrows` is explicit at setup and selection. Repeat the [window and title checks](docs/benchmarks/dynamic-lists.md#window-and-title-checks) with both roots on one plan.
- [ ] Give [fresh expansion](vendor/vrx/src/recording/logical.c) and [plan validation](vendor/vrx/src/compiler/instantiate.c) one definition of each packet's reads. Preserve the separate scheduling paths, [command and table equivalence](docs/benchmarks/reuse.md#counting-builds-and-checking-execution) and [scratch bounds](docs/benchmarks/reuse.md#scratch-and-retained-capacity).

### Follow-up from 7H.4

The [Radeon discrepancy](docs/benchmarks/compact-asteroids.md#cross-device-projection) leaves the [8.1 matrix shader](benchmarks/vrx/gpu/graph/scene.vert) unaffected.

- [ ] Rebuild the [compact shader](support/rendering/shaders/asteroids.vert) matrix from separately rounded projected columns. Match the final matrix-vector multiply, retain 16 B bodies and references and preserve draw order. [Regenerate and validate](support/rendering/README.md).
- [ ] Reproduce `33e85b4` on affected RADV. Require byte-identical same-device offscreen BGRA against the matrix control across [seven cases](docs/data/vrx-7h4/asteroids/paused.csv), both roots and modes, Vulkan on Radeon and RTX and SDL on RTX. Check [RTX windows](benchmarks/vrx/gpu/asteroids/run.sh) for resize, arrows, skips and slot reuse. Track [Radeon presentation](#follow-ups-from-6k) separately.
- [ ] Repeat [paired matrix runs](docs/benchmarks/compact-asteroids.md#paired-frame-cost) on both RTX backends and roots at 96 and 512 bodies (3,848 and 20,488 compact bytes). Disable inspection. Alternate four rounds of 32 warm-ups and 3,001 frames. Separate CPU stages and tails, GPU intervals and completed FPS from image validation.

## Conditional research

### 8D.5 and 8D.6 Conditional container experiments

Reassess after 8D.1–8D.4. Defer either experiment if its trigger is absent.

- [ ] **8D.5 Scoped allocation.** If allocation cost is significant, compare stable pages with individual allocations for [inherited fragments and roots](vendor/vrx/src/graph/dependencies.c) and separately for [copied plan declarations](vendor/vrx/src/compiler/execution.c). Keep graph-build and plan-revision lifetimes separate. Extend the [7F.1 controls](docs/benchmarks/graph.md#scratch-ownership) with partial updates, many roots and retained readers. Require stable addresses, correct cleanup on failure and repeatable time savings that justify peak and retained bytes.
- [ ] **8D.6 In-place heaps.** If 8C or another workload adds a compatible consumer, compare shared typed heap operations with the [ready queue](vendor/vrx/src/graph/graph.c) and [lifetime sweep](vendor/vrx/src/graph/lifetimes.c). Preserve smallest-ready-ID order, latest-reader intervals, scheduler tie breaks and scratch reuse. Require identical results, no extra allocations and no repeatable scheduling regression.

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
