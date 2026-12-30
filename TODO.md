# VRX implementation roadmap

See [completed milestones](TODO-DONE.md), [design references](docs/research.md), and the [agent workflow](AGENTS.md#vrx-roadmap-workflow).

Worker recording order can vary. Establish legal order before optimizing. Preserve declared outputs and side effects.

**Next → [9B.1 Define and check equivalence](#9b1-define-and-check-equivalence).** The [grouping and scheduling research](#9b-research-algebraic-grouping-and-scheduling) can start on the CPU using the verified [milestone 9](TODO-DONE.md#9-add-gpu-driven-rendering-incrementally) controls. [9A](#9a-evaluate-gpu-bound-temporal-scheduling) remains the next GPU scheduling experiment and can proceed independently.

The highest independent performance priority is [separating Flecs extraction from revision costs](#flecs-extraction-and-revision-costs). For [renderer performance against bgfx](#renderer-performance-priorities), start with opaque material grouping. The [incremental Flecs example](TODO-DONE.md#incremental-flecs-example) and [recording across windows](TODO-DONE.md#proposed-api-for-out-of-order-recording-across-windows) are verified. The [Radeon image discrepancy](#follow-up-from-7h4) can proceed independently.

## Architecture and module boundaries

Follow the [implemented pipeline](docs/architecture.md#current-recording-and-ordering) and [target dependencies](docs/architecture.md#target-module-dependencies). Keep packets in recording, dependencies and lifetimes in graph, physical plans and T2 in compiler, allocation and retirement in resources, validation and execution in backend.

## 9B. Research algebraic grouping and scheduling

Start with the [one-group materials result](docs/research.md#what-early-grouping-saved). Determine how much work VRX can avoid by representing repeated state once while preserving each logical input. Keep experiments separate from production policy and public contracts.

**9B is complete when** 9B.1–9B.3 have reproducible results, the [applicable checks](#implementation-and-verification-checklist) pass and a report recommends which transformations to implement or defer. Give the required assumptions, counterexamples and measured costs for each recommendation.

### 9B.1 Define and check equivalence

- [ ] Before timing alternatives, define the [legal transformations](docs/research.md#ordering-and-grouping-laws) for each phase. Record what an independent observer must recover from each draw, including geometry, payload owner and offset, logical and local IDs when visible, versions read, effects and ordering boundaries. Distinguish moving two operations from combining them.
- [ ] Extend the [compiler](vendor/vrx/tests/compiler.c) and [graph](vendor/vrx/tests/graph.c) fixtures with a small CPU oracle. Enumerate permitted orders and batch cuts independently of the [phase scheduler shared by reference and optimized compilation](vendor/vrx/README.md#ordering-and-reference-execution). Compare expanded results under contiguous, interleaved and shuffled worker assignments. Include depth ties, strict UI, effects, device splits and an intervening overwrite. Require the oracle to catch a changed shader-visible ID, reordered effect and wrong version even when final bytes match.

**Done when** the current paths agree with the oracle on the bounded cases, deliberately invalid cases are detected and the minimum legal batch count is recorded per case. Document any missed optimization separately from a correctness failure.

### 9B.2 Compare early grouping and compact draw records

Requires 9B.1. This is the first [renderer performance priority](#renderer-performance-priorities).

- [ ] Extend the [producer grouping comparison](docs/benchmarks/external.md#grouping-before-recording) from 10k instances and 256 materials to varying material counts and input order. Compare ordinary recording, consecutive runs, producer bins and a compact group that retains each input selection. Check the [worker merge law](docs/research.md#ordering-and-grouping-laws) against the oracle. Keep clustered asteroids, unique geometry and strict UI as controls.
- [ ] Hold the graph schedule fixed. Compare CPU packing, counting, scattering, recording, compilation, validation and retained bytes. Separate the existing benchmark's permission to renumber from cases that expose logical IDs. For promising candidates, repeat the [permanent comparisons](#permanent-external-comparisons) in both orders on both backends. Report T1 bytes, emitted draws, uploads, GPU time, completed FPS and latency tails. Verify images, buffers, IDs, effects and rejection behavior outside timing.

**Done when** the report identifies where early grouping pays for its preparation, where ordinary recording wins and which input guarantees each strategy requires. Recommend a production change only for repeatable frame gains with equivalent results.

### 9B.3 Check graph contraction and incremental updates

- [ ] After 9B.1, reproduce the [quotient graph check](docs/research.md#contiguous-blocks-in-a-dependency-graph) with an independent enumeration of contiguous topological orders through five vertices. Compare a sparse edge implementation with the Boolean formulation. Test the [pass adjacency cases](#follow-up-from-822) against the smallest-ready-ID schedule. Report feasible blocks, legal physical merges and any limitations from synchronization or longer lifetimes separately.
- [ ] For the [Flecs comparison](#flecs-extraction-and-revision-costs), model per-view groups as materialized views. Compare membership and order after insertion, removal, material change and slot replacement with a full rebuild. Keep the existing extraction and publication measurements independent of 9B.

**Done when** each model agrees with its independent reference on the documented cases and the report identifies which follow-ups justify a timed experiment. Keep graph representations and selection policies experimental.

## 9A. Evaluate GPU-bound temporal scheduling

Requires [9](TODO-DONE.md#9-add-gpu-driven-rendering-incrementally). Neither 10 nor 11 depends on 9A. [8C](docs/benchmarks/temporal.md#decision) found that measured costs left the selected work unchanged. Test whether accounting for shared dependencies improves frame delivery when optional jobs have different costs. Keep selection experimental. The application declares priorities, deadlines, acceptable age, invalidations and quality limits.

- [ ] Establish a GPU-bound control before testing selection. Reuse the persistent GPU tables and visibility results from 9 in dynamic 1440p and 4K scenes with multiple shadow maps, reflections, secondary cameras and optional post-processing. Vary how many views share a producer. At fixed draw counts vary shader cost and show that device time and completed frame time respond together. Keep a CPU-limited comparison. [Populated visibility](docs/benchmarks/integrated-9-review.md#fresh-runs-and-recomputation) raised throughput while using more GPU time.
- [ ] With scheduling disabled, compare the [9.6 choices](docs/benchmarks/integrated-9.md#selection-by-workload) first. Use resident stable data, compare 64-record pages for clustered changes and retain full repacking. Start with CPU instancing on a plan for sparse or known ranges, GPU single for populated repeated views, fixed for compatible mixed runs and counted for large sparse unique runs where enabled. Check latency tails against fixed. Keep the chosen producer, scan, table policy and consumer unchanged across scheduling policies. Start with frustum only. Charge any coverage proof, depth work and synchronization to the update. Count each shared prerequisite once.
- [ ] Replay identical bursts and sustained overload at 8.33 ms and 16.67 ms budgets on SDL GPU and native Vulkan. Keep multiple frames in flight without waiting for device idle each frame. Compare full updates, application intervals, round-robin and application priorities with VRX selection before recording. Isolate the effect of counting each shared prerequisite once by repeating the same policy with independent job costs. Record which decisions changed.
- [ ] Preserve [required work and retirement](docs/benchmarks/temporal.md#required-work-and-retirement). Verify each selected frame against a full rebuild of the selected versions. Measure image error against full updates, per-reader age, update rates, skipped and deferred work, deadline misses and mandatory overruns. Exercise camera cuts, resize, failed updates and late completion with readers still in flight. Keep each view's candidate version, occluder inputs, generated records, command slots, both counts and both overflow flags from the same update. Invalidate stale coverage on disocclusion. Include a [full-to-empty transition](docs/benchmarks/visibility.md#observable-output-and-lifetime) in one view while another retains its previous result.
- [ ] Repeat in both orders. Report completed frame budget misses, FPS, P50/P95/P99 latency, scheduler time, process CPU, GPU time and peak retained memory. Establish run-to-run variation with the unchanged 9 controls and measure disabled overhead using the [permanent comparisons](#permanent-external-comparisons).

**Done when** the [shared checks](#implementation-and-verification-checklist) pass and matched GPU-bound runs support an adoption or deferral decision. Adopt only if VRX repeatedly reduces budget misses or tail latency against the best application policy at comparable update rates and equivalent quality and freshness, with disabled overhead within measured noise. Otherwise keep selection with the application.

## 10. Evaluate GPU-generated commands and dynamic state selection

Requires [9](TODO-DONE.md#9-add-gpu-driven-rendering-incrementally). Independent of 9A. Compare [Vulkan device-generated commands](docs/research.md#gpu-generated-work) with CPU-grouped indirect draws where state changes **within a view** split otherwise profitable runs. [9.6](docs/benchmarks/integrated-9.md#separating-occupancy-from-capacity) changed state between views that already required separate calls.

- [ ] Check enabled features, execution set stages, input modes, token counts, stride, sequence and pipeline limits on the actual device. The [inventory](docs/benchmarks/integrated-9-review.md#hardware-inventory-for-follow-up) makes RTX the first graphics pipeline candidate. Current RADV reports compute-only pipeline binding. Keep eligible fixed-pipeline geometry tests separate and report unsupported combinations.
- [ ] Establish fixed state on mixed and unique scenes. Start with fixed compatible runs and include [GPU-counted sparse unique runs](docs/benchmarks/integrated-9.md#final-compiler-confirmation) wherever supported. Match visible IDs, packed geometry, shaders, producer, scan, physical command density and compatible groups across each pair. Vary pipeline and geometry bindings independently at fixed visible work. Compare the best legal CPU grouping and identical executed work before changing packing, descriptor policy or mesh representation.
- [ ] Check empty/full/overflow sequences, preprocessing dependencies and scratch reuse in flight. Audit pipelines, ranges, shader IDs, order, effects and full images. Preserve both VRX paths.
- [ ] Alternate both orders. Measure CPU grouping and replay, GPU generation, preprocessing and execution, synchronization, peak and retained bytes, completed FPS and latency tails. Repeat the [disabled controls](#direct-costs-after-9) for changes to shared paths.

**Done when** matched repeats establish the incremental benefit or cost over the best supported grouped control by state distribution. Adopt only repeatable completed-frame gains that preserve behavior and justify preprocessing, storage and tail costs.

## 11. Evaluate GPU Work Graphs and dynamic work expansion

Requires [9](TODO-DONE.md#9-add-gpu-driven-rendering-incrementally). Include 10 where supported. **Deferred pending a compatible device and toolchain.** Neither [tested Vulkan driver](docs/benchmarks/integrated-9-review.md#hardware-inventory-for-follow-up) listed `VK_AMDX_shader_enqueue`. Verify node compilation, device enablement and execution limits before timing [GPU Work Graphs](docs/research.md#gpu-generated-work). Keep external dependencies, synchronization, retirement and strict order outside unordered nodes.

- [ ] Compare expansion inside one operation with optimized compute and indirect visibility and LOD on the same device. Measure both [prefix scans](docs/benchmarks/integrated-9.md#prefix-scaling) at each relevant scale. Keep the faster supported producer and consumer, including single instancing, fixed runs or compact counted runs. The hierarchy won at 1,025 blocks on native RADV and had no consistent RTX crossover.
- [ ] Match scenes, cameras, rules, equivalent shaders and memory budgets. Start with simple frustum culling. Compare regular and irregular expansion at equal total child work, then vary fan-out independently of empty batches. Separate stable record and command compaction, tail initialization and synchronization from node execution. Report differences in expansion work before attributing gains to the execution model. Check IDs, LODs, counts, effects, images, empty and maximum expansion, overflow, backing retirement and later readers.
- [ ] Separate initialization from steady CPU submission, GPU time, latency, throughput, traffic, peak scratch, backing memory and observable occupancy.

**Done when** repeated equivalent runs in both orders justify adoption or deferral against the best same-device compute and indirect baseline. Require completed-frame gains at acceptable tail and backing costs for adoption. Keep compute and indirect execution. Record unsupported cases and leave unmeasured comparisons open.

## Permanent external comparisons

Run the [five-path core, graph, threading and scaling controls](benchmarks/external/README.md#integrated-controls) at 8, 8B, 8C and 9 and after replay, synchronization or strategy changes. Keep temporal scheduling off. Use [6K.4](docs/benchmarks/backends.md), [6L](docs/benchmarks/placement.md) and direct Vulkan throughout. From 9, match useful work to compute and indirect controls on the same device. Preserve the [9.5 single, fixed and counted cases](docs/benchmarks/runs.md#workloads-and-attribution) for changes to GPU-driven work. Keep individual and compact padded cases for isolating call grouping and count fetch. Use the [9.6 CPU plan, scan and density controls](docs/benchmarks/integrated-9.md#reproducing-the-experiments) when changing visibility, compaction or command capacity.

Report explicit VRX, frame-local graphs and reused plans separately against [bgfx sequential views](benchmarks/external/bgfx.c). Match physical work, images and upload bytes when isolating backend costs. When a strategy changes work or transfers, match logical inputs, images and effects and report the physical differences. Separate ordinary and producer-grouped inputs, cold compilation and steady execution.

## Independent follow-ups

### Renderer performance priorities

Use the [permanent comparisons](#permanent-external-comparisons) to measure each change against sequential bgfx. The ranking applies to renderer performance work and leaves 9A independent.

| Rank | Work | Evidence for the priority |
|---|---|---|
| 1 | [Group compatible opaque draws before recording](#9b2-compare-early-grouping-and-compact-draw-records) | In the [10k resident materials test](docs/benchmarks/integrated-9.md#permanent-external-comparisons), grouping raised explicit Vulkan from 2,305 to 5,174 host FPS against 4,112 for sequential bgfx. Both VRX paths emitted 256 draws. |
| 2 | [Reduce validation and packet traversal costs](#direct-costs-after-9) | [10k unique Vulkan validation](docs/benchmarks/integrated-9.md#disabled-direct-paths) still took 9.4% longer than before 9.1. Preserve every rejection check. |
| 3 | [Revisit first-index addressing for unique meshes](#follow-ups-from-6k) | [6K.4](docs/benchmarks/backends.md#addressing-and-t2) cut 10k index binds to one and saved 104–106 µs in Vulkan replay. Asteroid frame costs varied. |
| 4 | [Reduce per-frame graph and reused-plan compilation](#follow-up-from-8b) | [10k unique Vulkan compilation](docs/benchmarks/integrated-9.md#permanent-external-comparisons) took 304 µs explicit, 965 µs with a fresh graph and 879 µs with a reused plan. |
| 5 | [Reduce GPU time relative to bgfx in GPU-bound scenes](#follow-ups-from-6l) | [6L](docs/benchmarks/placement.md#native-vrx-and-bgfx) reversed the RTX GPU time gap by matching upload placement at extra CPU cost. |

### Flecs extraction and revision costs

Keep [persistent descriptions](vendor/vrx/README.md#persistent-render-descriptions) optional. Preserve the [binding optimizations](docs/benchmarks/elements.md#binding) and group known opaque materials only where order permits.

- [ ] Extend the [8B comparison](benchmarks/external/elements.py) for one current view. Compare a full gather, [exact updates to the existing Flecs cache](benchmarks/flecs/src/Vrx.c) and the same updates with [immutable publication](benchmarks/external/elements.c). Replay all clustered and scattered rates at 100k slots on both backends. Hold the plan, allocator, grouping and draws fixed. Upload 8 MB in one region per frame.
- [ ] Separately retain two readers of the old revision across replacement. Compare immutable publication with full snapshots at equal lifetimes. Preserve each reader's handles, asset definitions and transforms through its last use. In both workloads audit generations, exact changed runs, unchanged records, draw order and full images outside timing.
- [ ] Separate tracking and extraction from directory and page copies, publication, retirement and changed-run traversal. Time per-view resolution separately from projection and packing. Against [8B](vendor/vrx/src/recording/elements.c), vary copy-on-write page size at fixed dirty destinations, then isolate batched handle lookup with identical generation and layout checks. Repeat in both orders without probes. Report process CPU, GPU time, completed FPS, latency tails and peak retained bytes by reader count.

**Done when** the report identifies which costs dominate at each change rate and reader count. Adopt an optimization only if repeated frame gains justify CPU, memory and tail costs at equivalent outputs and lifetimes. Keep full rebuilding available.

### Direct costs after 9

- [ ] Resolve the [10k unique and populated validation costs](docs/benchmarks/integrated-9.md#disabled-direct-paths). Include 10k mixed inputs with 2,001 emitted draws. Pair the full owner and logical-ID walk with the sealed host probe at fixed records, owners, physical calls, compilation and placement. Time [compiler packet traversal](docs/benchmarks/integrated-9.md#correcting-traversal) separately with 100k repeated inputs and four extra workers. Test a representation change only if all record, offset, lifetime and rejection guarantees survive and the gain repeats across layouts and completed frames. The operand experiment alone did not explain the regression.
- [ ] Keep the [one-worker 50k contention controls](docs/benchmarks/integrated-9.md#disabled-direct-paths) alongside the direct baseline. Separate driver replay, residency and independent simulation from validation. Include the 10k repeated latency control and both counter settings when revisiting packet traversal.

### Follow-up from 8D.3

Prioritize compact reused plans among the 8D storage experiments. These checks remain independent of GPU-driven rendering.

- [ ] Compare the [current payload](docs/benchmarks/payloads.md#layout-and-retry) with a reused plan that uses its existing attachments and omits the inline color attachment from each joined operation. Keep fresh recording unchanged. Extend the [group sweep](docs/benchmarks/payloads.md#group-count-and-traversal) with real dispatches, multiple render groups and representative counts from 9. Include small fresh graphs after a peak. Require identical commands, images and buffers with no extra allocations. Adopt only if retained bytes fall and repeated frame gains justify any latency costs on both backends.
- [ ] Isolate the [device-heavy plan cost](docs/benchmarks/payloads.md#sensitivity-to-cpu-and-allocation) at 256 and 2,048 copies and the [asteroid compile and latency changes](docs/benchmarks/payloads.md#paired-recording) at 50k inputs. Measure binding, lowering and command emission separately from allocation placement, submission and waits. Pin CPUs and repeat both orders with unchanged controls under both default and fixed allocator settings. Recheck completed FPS and latency tails without stage probes at equivalent physical work and output.

### Follow-up from 8D.1

- [ ] Investigate [array capacity after a peak](docs/benchmarks/arrays.md#allocation-and-reuse). After 10,000 draws, optimized fresh graphs and reused plans retained 1,368,040 B across eight arrays with 368 B occupied at two draws. Compare current reuse with releasing spare capacity after sustained low use. Vary the low-use interval and repeat the peak. Measure bytes by array, allocations, regrowth time and frame latency tails. Keep worker recording allocation-free and verify retry and output equivalence. Retain the current policy unless memory savings justify the cost of regrowth.

### Follow-up from 8B

- [ ] Isolate the [per-frame compilation gap](docs/benchmarks/integrated-9.md#permanent-external-comparisons) across explicit recording, fresh graphs and reused plans. Hold the producer fixed within each 10k unique, ordinary material and producer-binned material comparison. Separate one-time plan construction from per-frame binding, dependency checks, packet traversal and command emission. Confirm any savings in both run orders without probes at equal commands, images and buffers. Report completed FPS and P99 latency on both backends.
- [ ] Isolate the [remaining 10k resident loss](docs/benchmarks/elements.md#paired-results) against fresh recording. Measure the extra permission candidate, packet traversal and validation costs separately. Preserve whole-buffer proofs and exact restricted and sampled reads, including culled groups.
- [ ] Isolate the [96-body scene throughput loss](docs/benchmarks/elements.md#compact-tails) with fresh recording and reused plans in both orders. Split slot acquisition, submission and waits from frame work. Check whether completed FPS still falls at equal GPU work with lower process CPU on both backends. Keep the 512-body and overlay controls.

### Shared inputs after 8.1.3

- [ ] Investigate [shared-input losses against 7H.1](docs/benchmarks/reuse.md#attribution-and-limits) with identical owner order and exact selections. Isolate packet traversal and validation locality, preserve mixed and split table checks and compare CPU cost, completed rates and capacity on both backends.

### Follow-up from 8.2.1

- [ ] Investigate the [100k repeated-matrix cost](docs/benchmarks/transforms.md#submission-cost) separately from pass merging. Compare storing one matrix per draw with storing runs of byte-identical matrices derived from ordered packets. Vary repetition through all-distinct transforms. Keep exact pre-unmap checks per draw, including inherited state and group boundaries. Measure allocation, validation, submission, retained bytes, process CPU and completed FPS on both backends against 8.2.1.

### Follow-up from 8.3

- [ ] Isolate the [optimized 16 MiB mixed upload recording slowdown](docs/benchmarks/transients.md#mixed-upload-timing) against `062eee9`. Alternate run order, repeat with fixed allocation alignment and separate memory writes from reservation and compilation time. Keep reference mode, explicit commands and transferred bytes equal across builds.

### Follow-up from 8.4

- [ ] Isolate the [remaining cost of individual small writes](docs/benchmarks/upload-budgets.md#small-writes). Compare 7G and the current allocator with matched call sites, CPU affinity and code placement. Separate uncontended checks from failed exchanges, including the eight-worker mirrored five-byte result against 8.3. Preserve independent requests, zero tails and coverage. Keep the 128-write blocks as the known-count control. Include the [9.5 reference interleaved slowdown](docs/benchmarks/runs.md#standard-cpu-controls). Match the allocator entry alignment and reverse the first binary under the same CPU placement. Compare reference and optimized recording at 8,192 writes. The [9.6 placement pairs](docs/benchmarks/integrated-9.md#packet-traversal-and-interleaved-writes) varied by allocation offset and code position. Separate allocator and caller placement at fixed staging offsets before changing either.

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

- [ ] Compare [first index in replay](docs/benchmarks/backends.md#addressing-and-t2) with current slice binding on 10k unique resident meshes. Derive the first index from the validated byte offset and index width. Keep T2, base vertex and shader-visible IDs unchanged. Verify addresses, bounds and images. Measure index binds, replay and completed FPS on both backends. Before enabling first index or changing the indexed draw, isolate the asteroid wall-time variation with fixed bins, alternating handles and widths, dynamic slices and both counter settings.
- [ ] Recheck [secondary GPU presentation](docs/benchmarks/native-execution.md#reproduction-and-limits) when a Radeon-driven display is available. Both backends passed offscreen and failed presentation on the NVIDIA desktop with forced RADV.

### Follow-ups from 6L

- [ ] Compare native VRX, sequential bgfx and direct Vulkan at [matched upload placement](docs/benchmarks/placement.md#gpu-gap-at-equal-placement) and with each default on RTX and Radeon. Vary shader cost at fixed draws to confirm GPU saturation. Separate copy and render intervals from CPU preparation and submission. Adopt a placement change only where repeated device savings improve completed FPS or latency tails at equivalent output. Report the extra CPU cost.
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
