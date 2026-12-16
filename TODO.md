# VRX implementation roadmap

See [completed milestones](TODO-DONE.md), [design references](docs/research.md), and the [agent workflow](AGENTS.md#vrx-roadmap-workflow).

VRX may reorder, combine or remove work only when it preserves the declared outputs and side effects. Recording order may vary across workers. The compiler must derive a legal execution order before optimizing it.

Work through the numbered milestones in order. [Milestone 1](TODO-DONE.md#1-establish-correctness-and-performance-baselines) established the baseline. [Milestone 2](TODO-DONE.md#2-establish-resource-identity-ownership-and-lifetimes) established buffer identity and lifetime rules. [Milestone 3](TODO-DONE.md#3-replace-replicated-uploads-with-destination-aware-copies) introduced destination-aware uploads. [Milestone 4](TODO-DONE.md#4-separate-recording-scheduling-and-phase-ordering) moved pass sequencing and phase ordering into frame compilation. [Milestone 5](TODO-DONE.md#5-separate-batching-allocation-planning-and-t2-emission) completed the graph-free compiler with independent phase plans, ordered allocation and private T2 emission. See the [compiler measurements](docs/benchmarks.md#milestone-5-comparison). Complete the Milestone 6 performance evaluation before starting the Milestone 7 render graph.

## Architecture and module boundaries

See the [target layout](docs/architecture.md#target-layout), [system architecture](docs/architecture.md#target-system-architecture), [module dependencies](docs/architecture.md#target-module-dependencies) and [compilation pipeline](docs/architecture.md#target-compilation-pipeline). Compare changes against the current [recording and ordering path](docs/architecture.md#current-recording-and-ordering), [upload path](docs/architecture.md#current-upload-path) and the [frame](docs/architecture.md#current-frame-lifecycle) and [buffer](docs/architecture.md#current-buffer-lifecycle) lifecycles.

Paths below are relative to `vendor/vrx/src/`. Move code as each responsibility changes and keep every milestone buildable.

| Module | Responsibility |
|---|---|
| `recording/` | Encoders, worker arenas and logical command packets |
| `compiler/` | Pass scheduling, phase ordering, batching, physical pass planning, copy coalescing and T2 emission |
| `resources/` | Registry, allocation, upload requests and retirement |
| `graph/` | Resource versions, dependencies, live work and lifetime analysis |
| `backend/` | Backend capabilities, validation, synchronization and GPU execution |

Keep this section and the shared verification checklist in the active roadmap when archiving milestones.

## 6. Measure CPU optimizations independently

Work through **6A–6I** in order. Finish integrated VRX measurements in 6G, test Flecs extraction in 6H and compare renderers in 6I before designing the graph. The [6A GPU controls](docs/benchmarks.md#gpu-controls-for-6g) identified the cost of 8,192 small transfers. [6B](docs/benchmarks.md#milestone-6b-upload-allocation-and-fragmentation) reduced interleaved writes to two copies when staging covers the three destination budgets. [6C](docs/benchmarks.md#milestone-6c-validation-and-recording-efficiency) moved draw validation before phase partitioning and reduced recording costs. [6D](docs/benchmarks.md#milestone-6d-gathering-sorting-and-opaque-binning) reduced serial ordering and batch planning costs. [6E](docs/benchmarks.md#milestone-6e-parallel-phase-compilation) added optional parallel compilation. [6F](docs/benchmarks.md#milestone-6f-allocation-planning-and-t2-emission) reduced allocation and instance costs and added deterministic parallel emission. Preserve the shared and gapped controls for 6G.

Each submilestone can occupy a separate session. Keep the whole section here until all nine pass the shared verification checklist, then archive Milestone 6 together.

For each experiment, save an unchanged control before editing, compare matched inputs with the existing harness, verify reference replay and record raw results and decisions in the [benchmark history](docs/benchmarks.md). Report total time alongside stage costs, memory and tail latency. A rejected optimization is a valid result. Keep changes only when a representative workload improves and the tradeoffs are documented.

### 6A. Benchmark controls and hardware profiling

- [x] Reproduce the [Milestone 5 persistent workloads](docs/benchmarks.md#persistent-compiler-workloads) and rank serial costs by scene. Include sorted, unique, random-material, empty and one-draw cases. Compare shared workloads with Milestone 1 and flag timing boundary changes.
- [x] Measure instrumentation overhead with paired builds. Use the [unchanged control](docs/vrx-milestone-5-control.csv) for historical elapsed-time comparisons. The [per-lookup timers](docs/benchmarks.md#compiler-timing-and-trust-boundaries) added 600,000 clock reads for 100k indexed draws.
- [x] Capture cache misses and memory bandwidth for large streams where available. Establish matching GPU draw and upload controls for 6G before changing the paths under test.

**Done when** repeat runs reproduce logical results, quantify timing overhead and variability, and identify the dominant stages for each workload. Record unavailable hardware counters explicitly.

Verified 2026-12-13 on `4d873c9` plus the 6A harness changes. The [standard comparison](docs/benchmarks.md#matched-standard-workloads) retained all 32 M5 rows and the logical work of all 22 shared M1 rows. The [paired controls](docs/benchmarks.md#timer-cost-and-stage-ranking) matched counts and footprints across 7,676 trials. Removing compiler clocks saved 310 ns on empty frames. Large-scene differences varied in both directions. [Cache and DRAM counters](docs/benchmarks.md#hardware-counters) were unavailable on the host. The [RTX 5080 controls](docs/benchmarks.md#gpu-controls-for-6g) verified readbacks and retained 2,424 samples across two runs.

All eight CPU suites, extended and paired runs, the GPU runner, `bake rebuild -r` and the four-frame demo passed. The normal image check matched 480,000 pixels. Clang warnings and analysis, installed public header checks, sanitizers including leak detection, formatting, Bash syntax, strict mypy and Doxygen passed. The benchmark controls preserve the execution contracts. Keep 6A here with the rest of Milestone 6.

### 6B. Upload allocation and fragmentation

- [x] Before changing allocation, measure 1, 4, 16, 64, 256, 1,024, 4,096 and 8,192 emitted GPU copies at a fixed 64 KiB total. Verify the actual copy count and keep the no-copy control. Repeat the sweep after each candidate change.
- [x] Time backend validation, replay, submission and fence waits separately. Record end-to-end CPU and GPU command-buffer timings without adding overlapping intervals. Compare against unchanged builds to quantify timer overhead.
- [x] Add representative mixed vertex, index, storage and instance-data updates alongside the stress tests. Compare packing cost, copy count, bytes transferred and measured GPU time to determine when repacking pays off.

- [x] Revisit the [small-write regression](docs/benchmarks.md#upload-and-memory-costs) in `resources/`. Measure reservation, padding, metadata per allocation and request, contention and unused capacity for per-allocation synchronization, bulk reservations and worker-local blocks with 1, 2, 4 and 8 workers.
- [x] Reproduce the [destination patterns](docs/benchmarks.md#destination-patterns). M5 emitted one contiguous copy versus 8,192 fragmented or interleaved copies for the same 40 KiB payload. Compare destination-specific staging arenas, grouped worker blocks, compiler placement and conditional repacking. Charge any extra CPU copies to the candidate.
- [x] Compare incremental and compiler-only coalescing. Merge across padding only when the bytes are initialized, exclusively owned and safe to overwrite. Test alignment gaps, overlapping writes, worker ordering and rollback.

**Done when** all three patterns and mixed workloads reproduce expected destination bytes, preserve untouched gaps and report physical copies, transferred bytes, CPU and GPU timings and peak memory. Verify that retained changes preserve contiguous upload performance within measured run variability. Carry promising strategies and their controls into 6G.

Verified 2026-12-14 on `9e80722` plus the 6B changes. [Unchanged CPU](docs/vrx-6b/unchanged-standard.csv) and [GPU](docs/vrx-6b/unchanged-gpu/samples.csv) controls preceded edits. The [fixed-count sweep](docs/benchmarks.md#fixed-64-kib-sweep) verified actual Vulkan regions, byte totals, stage bounds and readbacks across twelve variants. Each retained 6,060 samples. The [worker comparison](docs/benchmarks.md#reservation-cost-and-contention) retained 4,848 trials. All eight CPU suites, extended trials, worker tests, both Bake rebuilds, installed headers, four demo frames, 480,000 pixels, sanitizer and leak checks, Clang analysis, formatting, Bash syntax, strict mypy, Doxygen and seven Mermaid renders passed.

On the RTX 5080, [direct placement](docs/benchmarks.md#destination-and-mixed-results) cut alternating writes from 6,689 to 6.11 µs GPU and mixed 1,024 from 3,600 to 106 µs. Contiguous GPU stayed at 5.312 µs. Keep block reservations and compiler coalescing. A 16-byte stride with untouched gaps still needs 8,192 copies. Undersized shared staging can still fragment. Carry the [conditional placement experiment and controls](docs/benchmarks.md#6b-controls-for-6g) into 6G. Keep 6B here with the rest of Milestone 6.

### 6C. Validation and recording efficiency

- [x] Compare sequential, randomized and material-sorted traversal of the same packets. Hold geometry, resource identity and material assignments fixed, then vary reuse separately. Report validation time per draw for each order against a fresh post-6B control.
- [x] Compare validation in recording order before sorting with the current sorted-order path. Move only order-independent checks in the experiment. Keep sequence, boundary and binding checks where their inputs are known. Compare accepted and rejected inputs and final replay.

- [x] Separate immutable descriptor checks from frame-dependent checks. Compare shared geometry validation, bulk instance-range checks and compact validation metadata on identical, unique and four-phase 100k inputs.
- [x] Isolate the [single-worker recording regression](docs/benchmarks.md#milestone-5-comparison) from compiler and timer costs. Compare packet writes, handle checks and pinning with 1, 2, 4 and 8 persistent workers.

**Done when** recording and validation costs per draw are measured separately and stale handles, invalid ranges, incompatible usage, missing matrix coverage and premature retirement remain covered at the relevant trust boundaries.

Verified 2026-12-14 on `6afbe15` plus 6C. The [fixed-packet comparison](docs/benchmarks.md#fixed-packet-traversal) reproduced the locality penalty with unchanged materials and identities. Keep pre-sort validation, exact geometry reuse, bulk typed coverage, direct packet writes and live identities. Reject the [extra compact range stream](docs/benchmarks.md#validation-experiments). The [recording probes](docs/benchmarks.md#recording-in-isolation) cover all four persistent worker counts without compiler clocks.

Across [15,352 matched persistent observations](docs/benchmarks.md#matched-6c-results), all counts and peaks agreed. First-run one-worker random-material validation fell from 18.24 to 3.33 ns per draw. With compiler clocks off, total fell from 6.61 to 4.71 ms. All eight CPU suites passed on both builds with the expanded rejection and retirement tests. The [32 standard streams](docs/vrx-6c/replay.sha256) agreed byte for byte. Both [GPU sweeps](docs/benchmarks.md#correctness-and-6b-upload-checks) preserved the 6B copy counts and verified contents. Contiguous CPU time varied within the measured spread.

Extended runs, upload workers, both Bake rebuilds, installed headers, four demo frames, 480,000 pixels, sanitizer and leak checks, Clang analysis, formatting, Bash syntax, strict mypy, Doxygen and seven Mermaid renders passed. Keep 6C here with the rest of Milestone 6.

### 6D. Gathering, sorting and opaque binning

- [x] Capture a fresh [6C sequential validation control](docs/benchmarks.md#fixed-packet-traversal) before changing traversal. Preserve worker-arena validation locality and compare validation time per draw against repeat-run variability.
- [x] Vary state diversity and sequence density independently. Compare constant and randomized state with dense and sparse logical IDs, including already ordered and shuffled worker spans.
- [x] Profile [gathering and ordering](docs/benchmarks.md#ordering-costs) in `compiler/`. Separate packet traversal, partitioning and sequence validation. Compare fused gathering and partitioning, early key generation and compact ordering data.
- [x] Benchmark detecting constant state and already ordered sequences during traversal. Measure whether skipping redundant key construction offsets the detection cost on mixed inputs.
- [x] Compare direct placement by dense logical ID and merging preordered worker spans against radix sorting. Include scratch initialization and duplicate detection across workers.
- [x] Compare direct phase placement using per-worker counts and prefix sums against separate gathering and partitioning. Include counting, offset calculation, scratch space and writes in the measurements.
- [x] Measure how execution order affects packet access during batching and instance gathering. Compare total compiler time for each sorting and binning strategy, including metadata construction and maintenance.
- [x] Compare radix sorting with counting, hashing and persistent opaque bins keyed by pipeline, material and geometry. Include maintenance and invalidation for moving or deleted objects.
- [x] Evaluate dense frame-local state IDs for opaque binning. Include the cost of constructing, updating and invalidating the mapping.
- [x] Benchmark combining classification and batch preparation where ordering and compatibility rules permit it. Verify that batches respect phase boundaries, side effects and deterministic ties.
- [x] Compare T2 bytes against the unchanged control where identical encoding is required. For legal changes to ordering or batching, use the independent replay oracle to verify observable results.
- [x] Compare state-first ordering with coarse front-to-back depth buckets. Measure CPU cost and GPU overdraw together on workloads where both orders are legal.

**Done when** comparisons cover sorted and shuffled inputs, single and multiple phases, and preserve duplicate detection, deterministic ties, depth and painter order, side effects and explicit boundaries.

Verified 2026-12-15 on `ce8cfe6` plus 6D. The [fresh controls and matched results](docs/benchmarks.md#matched-6d-results) preserve sequential validation, all 32 standard T2 streams and counts and peaks across 15,352 persistent trials. One-worker random-material serial time fell from 2.96 to 1.37 ms. Eight-worker four-phase serial time fell from 2.62 to 1.30 ms. Keep phase counting during gather, dense placement, stable sparse radix and adjacent state runs for proven shared inputs. The [ordering experiments](docs/benchmarks.md#independent-ordering-experiments) and [bin comparison](docs/benchmarks.md#opaque-bins-and-batch-preparation) include rejected alternatives. [Depth buckets](docs/benchmarks.md#depth-buckets-and-gpu-checks) reduced passing samples in one scene but increased CPU and GPU medians in both.

All eight CPU suites, extended and paired runs, ordering matrix, upload workers and GPU sweep, both Bake rebuilds, installed headers, four demo frames, 480,000 pixels, sanitizer and leak checks, Clang analysis, formatting, Bash syntax, strict mypy, Doxygen and seven Mermaid renders passed. Keep 6D here with the rest of Milestone 6.

### 6E. Parallel phase compilation

- [x] Capture fresh [6D controls](docs/benchmarks.md#matched-6d-results). Compare whole-frame, per-phase and per-ordering-interval checks for shared geometry eligibility. Include the cost of proving compatibility and preserve the general path for incompatible inputs.
- [x] Start with a homogeneous frame. Add one incompatible draw within a phase or in a separate phase, then vary the incompatible share across 1%, 5%, 10% and 50%. Measure the impact on otherwise compatible batches and total compilation time.
- [x] Compare parallel validation over independent worker arenas before sorting with phase-based validation and the sequential 6C control. Measure traversal locality and synchronization separately.
- [x] Share one immutable resource snapshot and consistent bulk transform coverage across compiler workers. Test invalid spans and missing coverage across worker boundaries, including rejection and rollback under shuffled completion.
- [x] Compare serial and parallel ordering, validation and batch planning using 1, 2, 4 and 8 persistent workers. Include balanced and skewed phases and a single large opaque phase to expose scaling limits.
- [x] After deterministic allocation, compare serial instance gathering with parallel writes to disjoint output ranges. Test splitting validation and instance generation within one large phase as well as across phases. Join workers before emission or rollback.
- [x] Sweep packet count, phase count and estimated work to find where persistent worker dispatch pays off. Compare small frames with serial execution and include the cost of choosing a strategy.
- [x] Measure dispatch, synchronization, ordered assembly, peak scratch bytes and total CPU median, P95 and P99. Vary completion order and exercise failed planning and rollback.

**Done when** the comparison identifies where parallel work pays off and shuffled completion produces the same T2 and staging bytes as serial planning, including deterministic instance offsets and bindings.

Verified 2026-12-15 on `23f646e` plus 6E. The [fresh controls and matched results](docs/benchmarks.md#matched-6e-results) preserve the 32 standard T2 streams and logical counts and footprints across 23,028 paired observations. With eight persistent workers, four-phase compilation fell from 1.30 ms to 0.66 / 0.60 ms. Single-phase materials fell from 1.23 ms to 0.70 / 0.71 ms. Keep [local eligibility proofs](docs/benchmarks.md#compatibility-by-frame-phase-and-interval), contiguous validation against one snapshot, independent phase jobs, ordered allocation and disjoint table writes. Reject phase-based validation and unconditional dispatch. The [threshold sweep](docs/benchmarks.md#dispatch-thresholds) includes strategy costs, imbalance, tails and scratch. Recheck the small sequential validation increase and variable tails in the existing 6G controls.

All eight CPU suites, extended and paired runs, 130,896 final compile-only observations, ordering matrix, upload workers and GPU sweep, both Bake rebuilds, installed headers, four demo frames, 480,000 pixels, sanitizer and leak checks, ThreadSanitizer on planning, Clang analysis, formatting, Bash syntax, strict mypy, Doxygen and seven Mermaid renders passed. Keep 6E here with the rest of Milestone 6.

### 6F. Allocation planning and T2 emission

- [x] Measure instance gathering after material and depth sorting against sequential access. Compare compact instance references with repeated packet dereferences, including reference construction, scratch space and memory traffic.
- [x] Capture fresh inline and parallel [6E controls](docs/benchmarks.md#matched-6e-results). In the [eight-worker unique 100k run](docs/vrx-6e/after/on-1.csv), emission and allocation planning accounted for about 68% of compile time. Isolate binding comparisons, opcode construction, output reservation and serialization with coarse timers or separate kernels. Check instrumentation overhead against unchanged builds.
- [x] Establish an optimized serial emitter baseline first. Compare incremental reservations with exact sizing, one reservation and bounded sequential writes. Include sizing and state tracking in elapsed time.
- [x] Compare per-table allocation with bulk reservation and deterministic offsets for generated instance tables. Preserve logical table boundaries, alignment, range validation and rollback.
- [x] Compare parallel emission against the optimized serial baseline. Use prefix sums over planned command sizes and snapshots of inherited binding state at range boundaries. Include sizing, pass transitions, boundary reconciliation, dispatch and joins in the comparison.
- [x] Benchmark unique, homogeneous, mixed and highly fragmented command streams plus short frames. Measure allocation planning, instance generation and emission separately and together. Report wall time and, where supported, aggregate CPU time across the coordinator and workers.

**Done when** results include total compilation time, T2 bytes per draw and peak memory. Equivalent serial and parallel emitters must produce byte-identical T2 streams under shuffled completion. Verify exact capacity, overflow, worker failure, rollback, binding invalidation and reference replay.

Verified 2026-12-16 against the [unchanged inline and pool controls](docs/benchmarks.md#matched-6f-results) from `ffc3bcf`. With eight persistent workers, unique 100k compile medians fell from 3.83 / 3.99 ms to 1.66 / 1.66 ms. Keep [fixed-size serial writes](docs/benchmarks.md#emission-costs-and-serial-choices), [one table reservation and direct gathering](docs/benchmarks.md#table-planning-and-locality). Reject the second serial sizing walk, grouped draw operands and compact instance stream. [Parallel emission](docs/benchmarks.md#parallel-emission) pays off on large streams with at least four workers. It costs extra aggregate CPU, especially for fragmented sampler changes.

All 30,704 persistent observations and 58,176 final emission trials passed. All [32 standard T2 streams](docs/vrx-6f/replay.sha256) matched the original bytes. Shuffled completion, exact capacities, overflow, worker failures and retries passed in both modes. All eight CPU suites, extended runs, the 6E matrix, upload workers, efficiency probes, both Bake rebuilds, installed headers, four demo frames, 480,000 pixels, sanitizer and leak checks, ThreadSanitizer on planning, Clang analysis, formatting, Bash syntax, strict mypy, Doxygen and seven Mermaid renders passed. Keep 6F here with the rest of Milestone 6.

### 6G. Real GPU performance and integration

Run 6G.1–6G.6 as separate experiments. Capture matched controls and record results before proceeding to the next stage.

#### 6G.1. GPU scaling and measurement boundaries

- [x] Benchmark thousands of unique draws alongside batched and multi-phase workloads. Compare GPU output and command-buffer timings with the 6A controls.
- [x] Sweep 1k, 10k, 50k and 100k inputs where practical for identical, unique, material-heavy, mixed and multi-phase scenes. Document practical limits. Separate recording, compilation, backend validation, SDL replay, submission, waits and GPU time. Measure latency and steady-state throughput separately.

Verified 2026-12-16 on GeForce RTX 5080, driver 620.73.04, SDL Vulkan. All nine [matched 6A images](docs/benchmarks.md#matched-6a-draws) agreed byte for byte. The [scaling series](docs/benchmarks.md#scaling-results) covered all 20 scene and size combinations twice per mode, with 8,080 measured frames and 240 checked readbacks. Vulkan draw, instance and transfer counts agreed with T2. At 100k unique draws, SDL replay took 14.80 ms of 23.11 ms CPU through submission, with 2.19 ms GPU execution, 25.40 ms serialized latency and 43 completed frames/s. The [regression checks](docs/benchmarks.md#6g1-regression-checks) passed. Keep 6G here until the remaining experiments are complete.

#### 6G.2. Upload strategies and staging budgets

- [x] Compare the [6G.1 full-frame uploads](docs/benchmarks.md#scaling-results) with prefilled static vertex and index buffers. Keep per-frame transforms, instance data and draws identical. Verify matching images and separate initial setup from steady-state CPU preparation, transfer bytes and GPU copy time.
- [x] Run 1, 4, 16, 32 and 64 MiB uploads on real hardware with a no-copy control. Reuse the [6B timing breakdown and controls](docs/benchmarks.md#6b-controls-for-6g) and rerun its small-write and mixed workloads with direct partitions, bulk reservations, shared staging and conditional repacking after 6C–6F. Separate GPU copy time and throughput from validation, replay, CPU submission and synchronization waits.
- [x] Report active staging placement, per-destination capacity and peak utilization. Hold writes and destination budgets fixed while testing the nearest valid staging sizes below, at and above the [direct placement threshold](vendor/vrx/README.md#frame-allocation). Record copy count, bytes and CPU/GPU tails.
- [x] Keep separate regression cases for contiguous, interleaved, mixed and genuinely sparse writes. Verify untouched bytes by readback. Sweep payload size and fragmentation to find when conditional repacking pays for its CPU and scratch costs. Repeat on other GPU architectures when available.
- [x] Compare adaptive partition budgets with fixed budgets at equal total capacity under changing vertex, index and storage demand. Track allocation failures, unused space and frame-time spikes separately from repacking.
- [x] Test planning a contiguous physical upload for sealed compiler-generated instance tables. Preserve logical table validation, alignment, revision checks and rollback.

Verified 2026-12-16 on GeForce RTX 5080 and integrated Radeon. The [matched series](docs/benchmarks.md#milestone-6g2-upload-strategies-and-staging-budgets) checked 42,420 measured frames per device and the same number on the unchanged RTX planner. Static geometry removed 6.6 MB per 100k frame. Keep [one physical table span](docs/benchmarks.md#planning-the-sealed-suffix), direct placement and bulk calls. [Conditional repacking](docs/benchmarks.md#repacking-crossover) varied by size, cadence and device. [Adaptive quotas](docs/benchmarks.md#changing-source-budgets) avoided 75 rejections per 101 frames with known demand. Both policies remain experimental. The [shared checks](docs/benchmarks.md#6g2-verification-and-comparison) passed. Keep 6G here until the remaining experiments are complete.

#### 6G.3. Scheduling, backend replay and application contention

Run 6G.3A and 6G.3B in separate sessions. Record the isolated costs before introducing contention.

##### 6G.3A. Backend replay and validation

- [x] Repeat the [6G.2 dynamic and resident geometry cases](docs/benchmarks.md#resident-geometry-and-dynamic-updates) for identical and unique meshes. Alternate run order. Separate T1 recording from preparation and SDL replay. Match draw and binding counts, verify images and retain GPU copy and whole-buffer timestamps. Use shared sparse uploads to distinguish replay cost from queue saturation and slot waits.
- [x] Investigate the [6G.1 increase in replay cost per draw](docs/benchmarks.md#scaling-interpretation-and-limits) at 1k, 10k, 25k, 50k, 75k and 100k unique draws. Compare VRX replay with direct SDL GPU recording of the same commands. Vary geometry, material and pipeline changes independently against a fixed-state draw loop. Match native work and images within each pair. Report time per draw, tails and cache counters where available. Reuse the direct SDL control in 6I.
- [x] Profile backend validation separately for copies, pass commands, bindings and draws. Report counts, total time and cost per command. Check instrumentation overhead against ordinary runs and preserve all validation and rejection checks.

Verified 2026-12-16 on RTX 5080. [12,726 measured frames](docs/benchmarks.md#milestone-6g3a-backend-replay-and-validation) and the [native binding audit](docs/vrx-6g3a/bindings.csv) passed. At 100k unique draws VRX added about 12 ns/draw over direct SDL in both orders. Most scaling cost persisted in direct SDL. Keep full validation and use ordinary totals for budgeting. The host blocked cache counters. [Regression checks](docs/benchmarks.md#replay-regression-checks) passed.

##### 6G.3B. Parallel scheduling and Flecs simulation contention

- [x] Recheck [6E dispatch thresholds](docs/benchmarks.md#dispatch-thresholds) with different executor latencies and worker availability, both idle and competing with representative simulation jobs. Compare inline and parallel latency, synchronization overhead and aggregate worker CPU time where supported.
- [x] Stress oversized indivisible batches and skewed phase sizes. Measure worker imbalance and repeat long runs near dispatch thresholds. Report sample counts, median, P95 and P99 alongside the 6E controls.
- [x] Use a small Flecs simulation with 100k entities updating position, velocity and transforms as a contention control. Keep simulation outside VRX and reserve ECS rendering for 6H. Compare simulation alone, rendering alone and concurrent execution.
- [x] Compare inline compilation, parallel preparation with inline emission, automatic emission and restricted worker availability. Include fragmented sampler changes. Test whether binding complexity or estimated output bytes improve draw-count thresholds after charging estimation costs.

Verified 2026-12-16 on Ryzen 7 7800X3D and RTX 5080. [Two complete CPU sweeps](docs/benchmarks.md#dispatch-latency-and-imbalance) checked 312,928 compilations. Four workers paid off at 16,384 random packets under load, but another 20 µs per launch usually erased the median gain. Keep the [draw threshold and worker floor](docs/benchmarks.md#emission-policy-under-load). In [4,848 measured frames](docs/benchmarks.md#real-frames-with-competing-simulation), automatic compilation helped unique throughput while two workers led mixed throughput under contention. [Shared checks](docs/benchmarks.md#scheduling-regression-checks) passed. Keep 6G active through 6G.6.

#### 6G.4. Mixed scenes and rendering policies

- [x] Use the [6G.3A direct SDL loop](docs/benchmarks.md#direct-sdl-recording) to isolate vertex and index rebinding on the same unique meshes. Compare rebinding both buffers, each alone and neither by using base vertex and first index for the fixed bindings. Keep the same draw order, uniforms, uploads and images. Audit native binds and compare replay per draw, CPU through submission and GPU time at 1k and 100k in both orders before deciding whether to change VRX geometry encoding.
- [x] Repeat the [6D depth bucket experiment](docs/benchmarks.md#depth-buckets-and-gpu-checks) at higher resolutions and with more expensive fragment shaders. Compare passing samples, draw counts, CPU and GPU timings and verify matching images.
- [x] Measure shared-geometry performance in representative mixed frames. Compare a homogeneous control with one or a few incompatible draws in the same interval, across a cut and in a separate phase. Add multiple meshes, depth variation, transparency, UI and debug phases to a mostly homogeneous scene. Check whether unaffected phases retain the 6D gains.

Verified 2026-12-16 on Ryzen 7 7800X3D and RTX 5080. [Two policy sweeps](docs/benchmarks.md#milestone-6g4-mixed-scenes-and-rendering-policies) checked 9,696 measured frames and audited native binds in both run orders. Fixing both bindings roughly halved 100k direct replay. Keep the zero-offset VRX contract pending shader and slice equivalence. In [4,848 depth frames](docs/benchmarks.md#depth-bands-and-fragment-cost), explicit bands helped expensive clustered shading and increased draw count without reducing cycling overdraw. [Mixed frames](docs/benchmarks.md#shared-geometry-in-mixed-frames) retained fast batching for 92k world inputs. The [shared checks](docs/benchmarks.md#rendering-policy-regression-checks) passed. Keep 6G active through 6G.6.

#### 6G.5. Resource lifetime and memory stress

- [ ] Compare retained staging capacity per slot and across all slots with peak occupied bytes and the highest addressed offset. Repeat after demand subsides to quantify unused capacity and partition gaps.
- [ ] Repeat the 6G.3 draw sweep in ascending and descending order. Track backend command allocations and driver memory where observable. Separate peak usage from capacity retained after GPU completion and report any measurement gaps.
- [ ] Evaluate SDL resource cycling against explicit frame-slot fencing in `backend/sdlgpu/`. Document which mechanism owns reuse for each allocation and verify in-flight lifetimes.
- [ ] Track occupied bytes, retained capacity and measurable worker and executor overhead. Stress creation, release, cancellation and slot reuse with submissions in flight. Compare equivalent T2 and staging bytes across inline and delayed parallel execution.

#### 6G.6. Integrated regression evaluation

- [ ] Measure the net benefit of local compatibility checks in the [6G.4 mixed scenes](docs/benchmarks.md#shared-geometry-in-mixed-frames). Keep the existing batch-scan comparison and add a third control that retains the frame-wide proof but skips phase and interval checks during ordering. Keep batching enabled. Verify expanded order, images and native work. Compare ordering, batching, total compile and CPU frame median/P95/P99 and completed FPS in both orders.
- [ ] Repeat the [6G.4 direct SDL binding comparison](docs/benchmarks.md#vertex-and-index-rebinding) with size order and policy order varied independently. Rotate all four policies through each position at 1k and 100k. Check images, native binds and effective addresses. Report median/P95/P99 for replay per draw, CPU through submission and GPU time by order. Check whether run position changes the single-binding ranking or the savings from keeping both bindings fixed.
- [ ] Recheck the [16,384-packet crossover](docs/benchmarks.md#dispatch-latency-and-imbalance) under Flecs load. Alternate fast and delayed four-worker pool order across runs of 501 trials per strategy. Compare each pool with its own inline control and report wall time, process CPU, validation, sorting and dispatch median/P95/P99. Check whether slower inline trials follow pool order or the 20 µs delay.
- [ ] Repeat the [6G.3B contention controls](docs/benchmarks.md#real-frames-with-competing-simulation) for phases, mixed and unique frames with inline compilation and 2, 4 and 8 workers. Alternate policy order and bracket runs with longer simulation-only windows matching the busy duration. Verify images and native work. Report completed FPS, CPU frame and simulation tick median/P95/P99, and ticks/s per window. Check whether the mixed throughput lead and simulation tail costs persist across runs relative to variation in the standalone controls.
- [ ] Recheck the [6G.3A regression signals](docs/benchmarks.md#replay-regression-checks) with repeated, alternating runs at 100k. Compare single-worker unique CPU recording and compilation against the unchanged control. Repeat the ordinary VRX and direct SDL geometry and pipeline pairs with matched images and native counts. Report median, P95 and P99 by run order and whether the CPU increase, replay drift and pipeline ranking persist.
- [ ] Rerun the [6G.2 upload controls](docs/benchmarks.md#milestone-6g2-upload-strategies-and-staging-budgets) and [sealed table planning cases](docs/benchmarks.md#planning-the-sealed-suffix). Compare planning and compile tails, copy counts, bytes, GPU copy time and throughput. Verify sparse gaps and reference output. Keep [repacking](docs/benchmarks.md#repacking-crossover) experimental unless repeated latency and throughput measurements support a policy across payload sizes, fragmentation levels and devices.
- [ ] Rerun the full [6G.1 scaling matrix](docs/benchmarks.md#scaling-results) across five scenes and four sizes twice per mode. Verify images and native work counts. Compare stage medians, P95, P99, serialized latency and continuous throughput against the archived baseline. Explain changes in physical work separately from timing changes.
- [ ] Rerun the [6D ordering matrix](docs/benchmarks.md#independent-ordering-experiments) after integration. Compare all 25 cases for replay correctness, compiler time, tails and peak memory.
- [ ] Retain the [6C validation and recording probes](vendor/vrx/README.md#validation-and-recording-experiments) as regression tests. After integration, compare sequential validation and direct encoder writes with [6C results](docs/benchmarks.md#matched-6c-results) across 1, 2, 4 and 8 persistent workers. Report per-draw costs separately from total time. Check whether the [6E sequential validation increase](docs/benchmarks.md#validation-locality-and-phase-scaling) persists against both 6C and 6D across repeated runs.
- [ ] Rerun the integrated CPU and GPU suites. Compare retained changes with Milestone 5 and matching Milestone 1 cases. Record hardware, driver, raw samples, regressions and follow-up work.

**Done when** real GPU results and reference comparisons establish the combined impact of retained changes, including submission overhead, memory cost and tail latency. Preserve the controls for 6H and 6I.

### 6H. Flecs and VRX integration experiments

- [ ] Use [apps/flecs_demo1](apps/flecs_demo1/project.json) as the experiment. Audit its existing gfx dependency and Vrx module before wiring in the public VRX API. Keep Flecs components, queries, scheduling and entity identity outside `vendor/vrx`. Verify the standalone library and demo still build independently of Flecs.
- [ ] Establish a deterministic baseline that queries render state and world transforms, uploads transforms and records one draw per visible entity. Check expanded instance order, bindings and rendered images against the same scene without ECS extraction.
- [ ] Compare allocation per entity, query batch, worker and whole extraction. Compare individual draws with instanced commands for proven compatible contiguous ranges. Preserve logical IDs, phase boundaries, depth ties and UI order across table changes.
- [ ] Map parallel query work to exclusive encoders with 1, 2, 4 and 8 workers. Publish transforms before extraction and join before compilation. Test pool reuse, nested dispatch, oversubscription and entity deletion while previous frames are in flight.
- [ ] Compare shared and separate simulation and rendering pools at equal total worker counts with the [6G.3B simulation workload](tests/vrx_simulation.c). Hold updates and visible work fixed, verify transforms and images, and report completed FPS, ticks/s and P99 for both frame and tick times. Keep the [independent process results](docs/benchmarks.md#real-frames-with-competing-simulation) as a contention control.
- [ ] Compare per-entity handles, relationships, shared components, external render descriptions and hybrid layouts. Measure table fragmentation, migration and maintenance costs alongside the recording work saved.
- [ ] Compare full extraction with per-entity and spatial-group CPU frustum culling before upload. Verify visible sets across cameras and test sharing extracted data between views.
- [ ] Prototype incremental updates against a full rebuild at 0%, 1%, 5%, 10%, 25%, 50% and 100% changed entities. Include creation, deletion and archetype migration. Use the results to scope 8B.
- [ ] At each change rate, compare clustered and scattered Flecs updates. Record contiguous destination range lengths, ranges per frame, useful bytes and physical copies. Save repeatable update patterns for 8B.
- [ ] Record query, transform propagation, visibility, extraction, packing, recording, compilation, submission and GPU timings. Include frame latency, throughput, aggregate CPU, worker utilization, allocation count, copied bytes, commands per visible entity, entities per batch, table count, mean table size and migration rate.

| Repeatable scene | Target entities | Focus |
|---|---:|---|
| Forest | 100k | Shared geometry and bulk instancing |
| Asteroids | 50k | 1,000 meshes and 10 textures |
| City | 100k | Mostly static objects and multiple views |
| Crowd | 100k | Frequent transform updates |
| Particles | 1M | Dynamic data volume |
| Mixed world | 100k | Multiple phases and materials |
| UI | 10k | Strict painter order |
| Entity churn | 100k | Creation, deletion and migration |

**Done when** equivalent strategies agree on visible instances and output, measurements identify when grouping and incremental extraction pay off, and the graph design has documented inputs for resource ownership, multi-view reuse and simulation overlap. Record capacity limits for scenes that cannot reach target size.

### 6I. External renderer comparisons

- [ ] Replay common scenes from 6G and 6H through VRX on SDL GPU, the [6G.3A direct SDL control](tests/vrx_direct_sdl.h) and bgfx. Start with repeated geometry, unique meshes, material variation, asteroids and UI. Separate ECS preparation from renderer costs.
- [ ] Compare identical physical work first, then each implementation's best legal strategy for equivalent images. Match hardware, backend where possible, shaders, geometry, visibility, resolution, buffering, worker budget and release settings. Document unavoidable differences.
- [ ] Separate cold start from warmed runs. Disable presentation throttling for throughput tests. Report stage times, aggregate CPU, GPU time, frame latency and tails, throughput, draw and copy counts, transfer bytes and occupied and retained memory.

**Done when** reproducible results identify VRX overhead and optimization benefits by workload, with image checks and explicit comparison limits. Reuse these controls for indirect rendering in Milestone 9.

**Milestone 6 is done when** 6A–6I are verified, each retained optimization has measured benefits and documented tradeoffs, and the shared verification checklist passes.

## 7. Add dependency-driven scheduling and the render graph

- [ ] Introduce `graph/` for dependency analysis and live pass selection. Feed its constraints into the existing compiler scheduler and retain the explicit pass sequence for graph-free frames.
- [ ] Add logical copy and compute work alongside render passes. Declare buffer ranges and texture mip, layer and aspect ranges with stage and access intent. Cover vertex, index, uniform, storage, indirect, sampled, attachment and transfer access.
- [ ] Model partial buffer updates with explicit writable ranges. Allow copies to span padding only when initialized and exclusively owned by the update. Test that untouched gaps retain prior contents and producer dependencies.
- [ ] Apply the [sealed table optimization](docs/benchmarks.md#planning-the-sealed-suffix) only within one dependency interval and one proven contiguous source and destination reservation. Test adjacent ranges separated by a consumer, distinct reservations and gaps against reference execution.
- [ ] Track GPU-generated buffer writes through later copies, shader reads and indirect draws. Test shuffled producers and consumers with overlapping and disjoint ranges.
- [ ] Derive common accesses from geometry, materials and phase attachments. Require additional shader side effects to be declared. Track dependencies per pass or work group, splitting at necessary boundaries.
- [ ] Introduce logical resource versions and explicit edges. Allow a producer version to be declared before workers record its consumers. Reject missing producers, ambiguous writes, undeclared reads and cycles with named diagnostics.
- [ ] Build dependencies for overlapping read-after-write, write-after-read and write-after-write hazards on shared storage. Allow independent compatible reads and disjoint ranges. Account for physical reuse when assigning versions to storage.
- [ ] Mark presentation, exports, readbacks and observable side effects as roots. Cull unreachable work, then topologically schedule live passes with deterministic ties. Preserve explicit sequencing for applications without a graph.
- [ ] Translate access transitions into backend synchronization where required. Start with one queue. Evaluate asynchronous compute only with supported queues, explicit cross-queue synchronization and measured overlap.

**Done when** recording a draw before its culling dispatch and uploads produces a valid schedule. Test independent branches, partial overlaps, multiple versions, side effects, cycles and dead outputs.

## 8. Optimize physical passes and transient memory

- [ ] Use the final compiler schedule for lifetime analysis in `graph/`. Plan physical passes in `compiler/` and assign reusable allocations in `resources/`.
- [ ] Merge compatible logical render passes after scheduling. Check attachments, clears, loads, stores, resolves, sampling, side effects and synchronization. Preserve intermediate results where required.
- [ ] Compute first and last use after culling and scheduling. Include all queues and in-flight references. Keep frame allocations distinct from shorter-lived graph resources.
- [ ] Use known upload sizes after graph culling and scheduling to compare [adaptive staging quotas](docs/benchmarks.md#changing-source-budgets) with fixed partitions at equal capacity. Measure planning cost, unused bytes, partition rejections, actual allocation failures and frame-time tails separately. Preserve the existing path for unknown demand.
- [ ] Pool compatible transient buffers and textures on SDL GPU. Add physical memory aliasing only on backends that expose it and only when execution guarantees nonoverlapping lifetimes. Emit required reuse barriers.
- [ ] Report logical and physical pass counts, peak transient bytes, pool reuse and attachment traffic.

**Done when** overlapping lifetimes never share unsafe storage, incompatible passes stay separate, and merged and unmerged execution agree on outputs.

## 8B. Persistent render descriptions and incremental ECS updates

- [ ] Use the 6H crossover measurements to compare persistent draw descriptions with frame-local recording after graph lifetime planning is available. Keep stable renderer handles independent of Flecs entity IDs.
- [ ] Define invalidation for geometry, material, pipeline and layout changes. Separate reusable state from per-view visibility, depth, transforms and ordering. Test migration, handle reuse and deferred retirement across in-flight frames.
- [ ] Replay the clustered and scattered 6H updates. Compare full rebuilds, contiguous dirty ranges and dirty pages at several page sizes. Verify unchanged records and measure rebuild cost, memory, upload volume and total frame time. Expose changed ranges to graph scheduling and document which data should move to GPU tables in Milestone 9.

**Done when** incremental and full rebuilds agree across updates and multiple views, and measurements justify which persistent paths to retain.

## 9. Add GPU-driven rendering incrementally

- [ ] Expose indirect execution capabilities through the backend contract. Keep draw strategy selection in `compiler/` and persistent GPU table allocation in `resources/`.
- [ ] Build persistent geometry, material, object and transform tables. Upload changed ranges only. Allocate per-frame visibility, instance-index, draw-parameter and indirect argument buffers.
- [ ] Reuse the 8B update patterns and CPU baselines. Benchmark dense persistent tables and dirty-page uploads against individual range copies, CPU repacking and compute scatter where supported. Vary the fraction and clustering of changed records. Verify unchanged records and compare CPU time, GPU time, transfer bytes, copy count and scratch memory.
- [ ] Add indirect draw support to T2 and backend capability reporting. Verify CPU-generated arguments against direct and instanced rendering first.
- [ ] Add compute frustum culling and argument generation, then evaluate occlusion culling. Declare compute-write to indirect-read and shader-read dependencies. Test empty visibility, capacity limits and visibility changes.
- [ ] Select direct, instanced or indirect execution using capabilities and workload measurements. Evaluate bindless resources and meshlets separately on supporting backends.
- [ ] Repeat the 6I comparisons with direct Vulkan and multi-draw indirect where supported. Compare GPU visibility against the 6H CPU controls on the same scenes.

**Done when** GPU-generated work matches the reference scene and improves measured frame time on the target workload.

## Performance and regression tracking

Keep this section in the active roadmap. For each milestone, update the [benchmark history](docs/benchmarks.md) and link the raw snapshot. Compare matching workloads with both the preceding milestone and Milestone 1. Document changed measurement boundaries and missing data.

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

For each milestone, update the library README and types first, then implementation, consumers and tests. Introduce modules as their responsibilities become concrete.

| Area | Existing files and callers |
|---|---|
| Public contracts | `vendor/vrx/include/vrx.h`, `vendor/vrx/include/vrx/vrx_gcmd.h`, `vendor/vrx/include/vrx/vrx_frame.h`, `vendor/vrx/include/vrx/vrx_encoder.h`, `vendor/vrx/include/vrx/vrx_pass.h`, `vendor/vrx/include/vrx/vrx_phase.h` |
| Resource contracts | `vendor/vrx/include/vrx/vrx_resource.h`, `vendor/vrx/include/vrx/vrx_buffer.h`, `vendor/vrx/include/vrx/vrx_geometry.h` |
| Resource management | `vendor/vrx/src/resources/registry.h`, `vendor/vrx/src/resources/registry.c` |
| Recording and ordering | `vendor/vrx/src/recording/encoder.c`, `vendor/vrx/src/recording/packet.h`, `vendor/vrx/src/attachment.h`, `vendor/vrx/src/compiler/schedule.{c,h}`, `vendor/vrx/src/compiler/sort.c` |
| Allocation and instances | `vendor/vrx/include/vrx/vrx_gring.h`, `vendor/vrx/src/resources/frame_allocator.c`, `vendor/vrx/include/vrx/vrx_transforms.h`, `vendor/vrx/src/resources/transforms.c` |
| Uploads and copy coalescing | `vendor/vrx/src/resources/upload.{c,h}`, `vendor/vrx/src/compiler/coalesce.{c,h}` |
| Compiler and private T2 | `vendor/vrx/include/vrx/vrx_t2.h`, `vendor/vrx/src/compiler/plan.h`, `vendor/vrx/src/compiler/{compile,validate,batch,instances,emit}.c`, `vendor/vrx/src/vrx_t2.h`, `vendor/vrx/src/t2.c` |
| SDL backend | `vendor/vrx/include/vrx/vrx_t2_sdlgpu.h`, `vendor/vrx/src/backend/device.h`, `vendor/vrx/src/backend/sdlgpu/internal.h`, `vendor/vrx/src/backend/sdlgpu/{submit,validate,replay}.c` |
| Integration | [demo1](apps/demo1/src/main.c), [recording tests](tests/vrx_stream.c), [compiler tests](tests/vrx_compiler.c), [phase planning tests](tests/vrx_planning.c), [backend tests](tests/vrx_backend_dispatch.c), [resource tests](tests/vrx_resources.c), [upload tests](tests/vrx_uploads.c), [coalescing tests](tests/vrx_coalesce.c), [SDL test doubles](tests/vrx_test_gpu.c) and [fixture](tests/vrx_test_gpu.h), [baseline runner](tests/vrx_baseline.sh), [CPU comparisons](tests/vrx_baseline.c), [extended summaries](tests/vrx_percentiles.py), [GPU timestamps](tests/vrx_gpu_time.c), [shared demo pipelines](apps/demo1/src/pipelines.h), [GPU controls](tests/vrx_gpu_controls.c), [GPU summaries](tests/vrx_gpu_samples.py), [draw scaling](tests/vrx_gpu_scaling.c), [material shader](tests/vrx_gpu_scaling.frag), [scaling summaries](tests/vrx_gpu_scaling.py), [shared grid](tests/vrx_gpu_grid.h), [GPU test pipelines](tests/vrx_gpu_pipeline.h), [rendering policies](tests/vrx_gpu_policies.h), [policy checks](tests/vrx_gpu_policies.py), [placement experiments](tests/vrx_gpu_placement.h), [staging measurements](tests/vrx_gpu_staging.c), [series definitions](tests/vrx_gpu_staging.h), [staging checks and summaries](tests/vrx_gpu_staging.py), [direct SDL recording](tests/vrx_direct_sdl.h), [replay checks](tests/vrx_gpu_replay.py), [backend probes](tests/vrx_upload_times.c) and [timing fields](tests/vrx_upload_times.h), [upload workers](tests/vrx_upload_workers.c), [allocation summaries](tests/vrx_upload_samples.py), [validation traversal](tests/vrx_traversal.c), [recording costs](tests/vrx_recording.c) and [probe summaries](tests/vrx_efficiency.py), [ordering matrix](tests/vrx_ordering.c), [ordering summaries](tests/vrx_ordering.py), [depth comparison](tests/vrx_overdraw.c) and [fragment workload](tests/vrx_overdraw.frag), [persistent executor](tests/vrx_pool.h), [Flecs contention](tests/vrx_simulation.c), [scheduling runs](tests/vrx_schedule_runs.py), [scheduling checks](tests/vrx_scheduling.py), [emission estimates](tests/vrx_estimate.h), [parallel matrix](tests/vrx_parallel.c) and [parallel and emission summaries](tests/vrx_parallel.py) and [emission controls](vendor/vrx/README.md#allocation-and-emission-experiments) |

- Check dependency direction against [the architecture](docs/architecture.md). Verify consumers can use the migrated public API without private include paths. Update the design when boundaries change.
- Remove superseded files and update the file map above, build inputs, test commands and baseline scripts after each move.
- Keep the [test commands](vendor/vrx/README.md#tests) current as compilation units change. Run the recording, compiler, phase planning, backend, resource, upload, coalescing and baseline suites with warnings as errors, plus new graph tests when available.
- From the repository root, run `bake rebuild` after public header changes and `bake rebuild -r` for full integration. Run configured lint and type checks and smoke-test with `bake run apps/demo1`.
- Complete the [performance comparison](#performance-and-regression-tracking), document unresolved regressions and link follow-up tasks. Remove superseded contracts and update examples before closing each milestone.
