# VRX implementation roadmap

See [completed milestones](TODO-DONE.md), [design references](docs/research.md), and the [agent workflow](AGENTS.md#vrx-roadmap-workflow).

Worker recording order can vary. Establish legal order before optimizing. Preserve declared outputs and side effects.

**Next → [9.1 Persistent GPU tables and resident instance addressing](#91-persistent-gpu-tables-and-resident-instance-addressing).** [8D](TODO-DONE.md#8d-consolidate-internal-data-structures) is verified. After [9](#9-add-gpu-driven-rendering-incrementally), [9A](#9a-evaluate-gpu-bound-temporal-scheduling) revisits temporal scheduling independently of [10](#10-evaluate-gpu-generated-commands-and-dynamic-state-selection) and [11](#11-evaluate-gpu-work-graphs-and-dynamic-work-expansion).

The highest independent performance priority is [separating Flecs extraction from revision costs](#flecs-extraction-and-revision-costs). The [incremental Flecs example](TODO-DONE.md#incremental-flecs-example) and [recording across windows](TODO-DONE.md#proposed-api-for-out-of-order-recording-across-windows) are verified. The [remaining frame costs](#follow-up-from-8b) and [Radeon image discrepancy](#follow-up-from-7h4) can proceed independently.

## Architecture and module boundaries

Follow the [implemented pipeline](docs/architecture.md#current-recording-and-ordering) and [target dependencies](docs/architecture.md#target-module-dependencies). Keep packets in recording, dependencies and lifetimes in graph, physical plans and T2 in compiler, allocation and retirement in resources, validation and execution in backend.

## 9. Add GPU-driven rendering incrementally

Requires [8D](TODO-DONE.md#8d-consolidate-internal-data-structures). Keep [8B persistent descriptions](TODO-DONE.md#8b-persistent-render-descriptions-and-incremental-ecs-updates) optional and temporal scheduling disabled. Resources own persistent GPU tables and retirement. Backends report capabilities and limits. The compiler selects strategies. Preserve direct rendering on SDL GPU and native Vulkan.

**Done when** 9.1–9.6 and the [shared checks](#implementation-and-verification-checklist) pass. Generated work must match the reference scenes. Adopt a strategy for a given device and workload only when it repeatedly reduces completed frame time enough to justify CPU, memory and latency costs. Document measured deferrals and unsupported cases separately. Keep the best verified compute and indirect controls for 9A, 10 and 11.

### 9.1 Persistent GPU tables and resident instance addressing

- [ ] Define geometry, material, object and transform table layouts, occupant generations and versioned reads. Keep visibility and ordering per view. Let direct indexed draws select resident payloads while preserving [ownership checks for frame uploads](vendor/vrx/README.md#draw-contract). Start with full table uploads.
- [ ] Freeze the selected bindings, layouts and ranges independently of T2. Reject stale generations and substituted bindings before unmap. Exercise sealed retries, cancellation, skipped frames, replacement with earlier readers in flight and failed fence waits. Retire each allocation after its last use.

**Done when** direct and instanced draws match full frame repacking for shader-visible IDs, order, effects, selected records and full images across all three slots on both backends in both compile modes. Record setup cost, retained bytes and steady frame time. Leave incremental updates and indirect draws to later subsections.

### 9.2 Incremental GPU table updates

Requires 9.1. Hold CPU extraction, grouping, draw order and shaders fixed.

- [ ] Replay all [8B clustered and scattered rates](docs/benchmarks/elements.md#flecs-updates) at 100k slots. Compare full repacking and full table uploads with exact ranges, several page sizes and supported compute scatter. Time [graph coverage and overlap checks](vendor/vrx/src/graph/dependencies.c) separately from recording and executing copies, including the 7,919 runs at 10% scattered.
- [ ] Track changes since each destination's last valid revision, including [transform-only changes](examples/flecs_incremental/README.md#what-to-watch), removal and reuse. Accumulate missed edits or rebuild. With the [1% trace](benchmarks/flecs/tools/patterns.py), advancing a table from step 2 to 5 touches 1,274 slots. Applying step 5 alone misses 274. Test skipped and failed updates with older readers still in flight.

**Done when** changed and unchanged records and full images match a rebuild through slot reuse on both backends. Report useful and transferred bytes, copy counts, scratch, CPU and GPU times and completed frame time by pattern and rate. Choose update granularity independently of CPU extraction thresholds.

### 9.3 CPU-generated indirect draws

Requires 9.1. Use full uploads to isolate command generation and replay.

- [ ] Describe indirect buffer usage, supported commands, limits and addressing rules per backend. Emit T2 draws referencing CPU-generated arguments. Validate argument ranges, CPU-written bytes, bindings and group boundaries against frozen selections before unmap. Cover upload and copy writes, indirect reads and subsequent overwrites.
- [ ] Extend the independent [direct Vulkan reference](TODO-DONE.md#6k1-direct-vulkan-reference). Compare direct, instanced and indirect draws at fixed visibility, packed geometry, state and shaders. Check unsupported requests, corrupted commands, retries and retirement.

**Done when** supported paths agree on geometry, shader-visible IDs, order, effects and full images, and invalid streams fail before replay. Record native command counts, CPU generation and replay, GPU time and completed frame time before moving visibility to compute.

### 9.4 Compute visibility and argument generation

Requires 9.3. Start with frustum culling and a fixed number of indirect commands. Vary the visible instance count on one reused plan.

- [ ] Extend [bounded output analysis](vendor/vrx/tests/support/variable_work.h) to execution. Bind visibility, instance-index, draw-parameter and argument buffers per frame. Compile compute writes, indirect fetches, shader reads and later overwrites into the live schedule. Check actual backend synchronization and fence retirement.
- [ ] Match [CPU visibility](docs/benchmarks/flecs.md#visibility-and-reuse) per view and the CPU-generated arguments from 9.3. Validate bindings and bounds before replay. Audit generated records after completion outside timing. Exercise full, empty, partial and overflowing outputs in succession through slot reuse.

**Done when** counts clamp to capacity, overflow remains observable, no reader consumes stale records and visible IDs, order, effects and images match the bounded reference without rebuilding the plan.

### 9.5 Multi-draw indirect, GPU counts and occlusion

Requires 9.4.

- [ ] Extend direct Vulkan and VRX with supported [multi-draw indirect](docs/research.md#gpu-generated-work) and GPU-supplied draw counts. Vary draw counts on one plan. Compare single draws, fixed command counts and device counts at equal visibility. Repeat the bounded output and overwrite checks at device limits.
- [ ] Evaluate occlusion separately against frustum culling with identical cameras and scenes. Verify full images and required effects against a reference with culling disabled. Isolate bindless resources and meshlets in separate comparisons.

**Done when** matched repeats establish the cost and benefit of each supported strategy by workload. Report submitted commands, executed draws, visible instances, generation and replay costs, GPU time, scratch and completed frame time.

### 9.6 Integrated verification and strategy selection

Requires 9.1–9.5.

- [ ] Run the [permanent comparisons](#permanent-external-comparisons) in both orders. Include repeated, mixed and unique geometry. Compare direct, instanced, CPU-generated indirect and compute-generated work on the same device. Measure the direct path with GPU-driven strategies disabled against unchanged controls.
- [ ] Verify outputs, ordering, effects, rejection and retirement on both backends. Separate cold setup from steady execution. Report completed FPS, P50/P95/P99 latency, process CPU, GPU time, transfers and peak retained memory. Link raw results and unresolved regressions.

**Done when** the integrated report records adoption or deferral by workload and capability, identifies unsupported cases and provides reproducible baselines for subsequent milestones.

## 9A. Evaluate GPU-bound temporal scheduling

Requires [9](#9-add-gpu-driven-rendering-incrementally). Neither 10 nor 11 depends on 9A. [8C](docs/benchmarks/temporal.md#decision) found that measured costs left the selected work unchanged. Test whether accounting for shared dependencies improves frame delivery when optional jobs have different costs. Keep selection experimental. The application declares priorities, deadlines, acceptable age, invalidations and quality limits.

- [ ] Reuse the persistent GPU tables and visibility results from 9 in dynamic 1440p and 4K scenes with multiple shadow maps, reflections, secondary cameras and optional post-processing. Vary how many views share a producer. Use GPU timestamps and vary shader cost at fixed draw counts to verify that GPU work limits completed FPS.
- [ ] Replay identical bursts and sustained overload at 8.33 ms and 16.67 ms budgets on SDL GPU and native Vulkan. Keep multiple frames in flight without waiting for device idle each frame. Compare full updates, application intervals, round-robin and application priorities with VRX selection before recording. Isolate the effect of counting each shared prerequisite once by repeating the same policy with independent job costs. Record which decisions changed.
- [ ] Preserve [required work and retirement](docs/benchmarks/temporal.md#required-work-and-retirement). Verify each selected frame against a full rebuild of the selected versions. Measure image error against full updates, per-reader age, update rates, skipped and deferred work, deadline misses and mandatory overruns. Exercise camera cuts, resize, failed updates and late completion with readers still in flight.
- [ ] Repeat in both orders. Report completed frame budget misses, FPS, P50/P95/P99 latency, scheduler time, process CPU, GPU time and peak retained memory. Establish run-to-run variation with the unchanged 9 controls and measure disabled overhead using the [permanent comparisons](#permanent-external-comparisons).

**Done when** the [shared checks](#implementation-and-verification-checklist) pass and matched runs support an adoption or deferral decision. Adopt only if VRX repeatedly reduces budget misses or tail latency against the best application policy at comparable update rates and equivalent quality and freshness, with disabled overhead within measured noise. Otherwise keep selection with the application.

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

Report explicit VRX, frame-local graphs and reused plans separately against [bgfx sequential views](benchmarks/external/bgfx.c). Match physical work, images and upload bytes when isolating backend costs. When a strategy changes work or transfers, match logical inputs, images and effects and report the physical differences. Separate ordinary and producer-grouped inputs, cold compilation and steady execution.

## Independent follow-ups

### Flecs extraction and revision costs

Keep [persistent descriptions](vendor/vrx/README.md#persistent-render-descriptions) optional. Preserve the [binding optimizations](docs/benchmarks/elements.md#binding) and group known opaque materials only where order permits.

- [ ] Extend the [8B comparison](benchmarks/external/elements.py) for one current view. Compare a full gather, [exact updates to the existing Flecs cache](benchmarks/flecs/src/Vrx.c) and the same updates with [immutable publication](benchmarks/external/elements.c). Replay all clustered and scattered rates at 100k slots on both backends. Hold the plan, allocator, grouping and draws fixed. Upload 8 MB in one region per frame.
- [ ] Separately retain two readers of the old revision across replacement. Compare immutable publication with full snapshots at equal lifetimes. Preserve each reader's handles, asset definitions and transforms through its last use. In both workloads audit generations, exact changed runs, unchanged records, draw order and full images outside timing.
- [ ] Separate tracking and extraction from directory and page copies, publication, retirement and changed-run traversal. Time per-view resolution separately from projection and packing. Against [8B](vendor/vrx/src/recording/elements.c), vary copy-on-write page size at fixed dirty destinations, then isolate batched handle lookup with identical generation and layout checks. Repeat in both orders without probes. Report process CPU, GPU time, completed FPS, latency tails and peak retained bytes by reader count.

**Done when** the report identifies which costs dominate at each change rate and reader count. Adopt an optimization only if repeated frame gains justify CPU, memory and tail costs at equivalent outputs and lifetimes. Keep full rebuilding available.

### Follow-up from 8D.3

Prioritize compact reused plans among the 8D storage experiments. These checks can proceed alongside [9](#9-add-gpu-driven-rendering-incrementally).

- [ ] Compare the [current payload](docs/benchmarks/payloads.md#layout-and-retry) with a reused plan that uses its existing attachments and omits the inline color attachment from each joined operation. Keep fresh recording unchanged. Extend the [group sweep](docs/benchmarks/payloads.md#group-count-and-traversal) with real dispatches, multiple render groups and representative counts from 9. Include small fresh graphs after a peak. Require identical commands, images and buffers with no extra allocations. Adopt only if retained bytes fall and repeated frame gains justify any latency costs on both backends.
- [ ] Isolate the [device-heavy plan cost](docs/benchmarks/payloads.md#sensitivity-to-cpu-and-allocation) at 256 and 2,048 copies and the [asteroid compile and latency changes](docs/benchmarks/payloads.md#paired-recording) at 50k inputs. Measure binding, lowering and command emission separately from allocation placement, submission and waits. Pin CPUs and repeat both orders with unchanged controls under both default and fixed allocator settings. Recheck completed FPS and latency tails without stage probes at equivalent physical work and output.

### Follow-up from 8D.1

- [ ] Investigate [array capacity after a peak](docs/benchmarks/arrays.md#allocation-and-reuse). After 10,000 draws, optimized fresh graphs and reused plans retained 1,368,040 B across eight arrays with 368 B occupied at two draws. Compare current reuse with releasing spare capacity after sustained low use. Vary the low-use interval and repeat the peak. Measure bytes by array, allocations, regrowth time and frame latency tails. Keep worker recording allocation-free and verify retry and output equivalence. Retain the current policy unless memory savings justify the cost of regrowth.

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

Both experiments are [deferred after 8D](docs/benchmarks/refcount.md#decision). Neither blocks 9. Keep storage helpers specific to demonstrated needs and avoid adding a general-purpose container library.

- [ ] **8D.5 Scoped allocation.** If profiling attributes significant time to these allocations, compare stable pages with individual allocations for [inherited fragments and roots](vendor/vrx/src/graph/dependencies.c) and separately for [copied plan declarations](vendor/vrx/src/compiler/execution.c). Keep graph-build and plan-revision lifetimes separate. Extend the [7F.1 controls](docs/benchmarks/graph.md#scratch-ownership) with partial updates, many roots and retained readers. Require stable addresses, correct cleanup on failure and repeatable time savings that justify peak and retained bytes.
- [ ] **8D.6 In-place heaps.** Deferred until another production workload needs a compatible heap. [8C compares two requests directly](vendor/vrx/tests/support/temporal.h). If triggered, compare shared typed heap operations with the [ready queue](vendor/vrx/src/graph/graph.c) and [lifetime sweep](vendor/vrx/src/graph/lifetimes.c). Preserve smallest-ready-ID order, latest-reader intervals, tie breaks and scratch reuse. Require identical results, no extra allocations and no repeatable scheduling regression.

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
