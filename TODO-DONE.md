# VRX completed work

[Active roadmap](TODO.md) · [Engineering findings](docs/engineering-findings.md) · [Benchmark index](docs/benchmarks.md)

Each entry below records a verified scope. To audit the original tasks, verification logs and exceptions through 6G.4, use `git show 6c40f85:TODO.md` for Milestone 6 and `git show 6c40f85:TODO-DONE.md` for Milestones 1–5. The revisions below identify the implementation commits.

## 7H. Generic instance data and unified frame allocation

Verified 2026-12-22 at `33e85b4` against the checklist in `79c87b0`. [Frame allocation](vendor/vrx/README.md#frame-allocation) · [Draw contract](vendor/vrx/README.md#draw-contract) · [Controls for 8.1](docs/benchmarks/compact-asteroids.md#graph-control-for-81)

Acceptance required all four subsections, one allocator for vertex, index, storage and instance arrays, application-defined indexed layouts and the same outputs and selected versions on both backends. [7H.1](#7h1-isolate-the-command-validation-regression) established the controls. [7H.2](#7h2-unified-frame-allocation-and-layout-ownership) unified allocation and typed ownership. [7H.3](#7h3-instance-addressing-and-independent-validation) verified byte addressing and rejection of substituted records and graph groups before replay. [7H.4](#7h4-compact-asteroid-data-and-integrated-verification) verified the compact example, retained the inline array matrix and reproduced both compile modes. Shared checks passed. The [small-write](TODO.md#follow-up-from-7h2) and [selection cost](TODO.md#follow-up-from-7h3) investigations remain open.

## 7H.4 Compact asteroid data and integrated verification

Verified 2026-12-22 at `33e85b4` against the checklist in `79c87b0`. [Example](examples/flecs_render_graph/) · [Results and reproduction](docs/benchmarks/compact-asteroids.md) · [Samples](docs/vrx-7h4/asteroids/) · [Graph control](docs/vrx-7h4/graph/)

Acceptance required the 16 B and 64 B layouts to reproduce both roots through resize and population changes, separate payload and addressing costs with inspection off, verify callers and preserve rerunnable T2, tables and decoded references in both modes. All 1,344 attempts passed across SDL GPU and native Vulkan, including arrow alignment, skips and slot reuse. Paused images matched exactly. At 96 bodies the payload fell from 6,144 to 1,536 B while the table stayed at 1,536 B. A changed projection uploads a 476 B mesh outside the timed frames. Paused offscreen FPS varied at 96 and gained 5.4–7.6% by paired medians at 512 on one RTX system. Both runs of 52 graph audits, both eight-placement suites, 75 Flecs cases and shared checks passed.

The paused image results above cover RTX 5080. An [independent comparison](docs/benchmarks/compact-asteroids.md#cross-device-projection) found small color differences on Radeon Vulkan. The [shader follow-up](TODO.md#follow-up-from-7h4) leaves the 8.1 matrix control unchanged.

## 7H.3 Instance addressing and independent validation

Addressing and record checks verified 2026-12-22 at `4a01bee` against the checklist in `7652ee8`. [Contract](vendor/vrx/README.md#draw-contract) · [Results and reproduction](docs/benchmarks/instance-addressing.md) · [Paired steps and cumulative costs](docs/vrx-7h3/comparison.csv) · [Graph audit](docs/vrx-7h3/graph/audit.csv)

Acceptance required matched 10k-input controls in both modes and backends, ordered and permuted reads across 1, 100 and 10k arrays, a Flecs producer, matrix and byte addressing, three lookup designs, mixed strides, preservation of selected graph reads and exact pre-unmap rejection through splits, retries and reuse. Absolute byte offsets, checked owner IDs and a 16 B selection per live indexed packet preserved the audited graph outputs and rejected same-array and cross-array record substitutions. Both backends passed all 52 graph audits, mixed 16/48/64/80 B compute and graphics checks, both eight-placement suites, 75 Flecs cases and shared checks. On Ryzen and RTX, 10k permuted arrays reached 1,831 / 1,809 FPS on SDL / Vulkan against 515 / 522 for 7H.2. One ordered shared array lost about 10% against 7H.1. [Follow-up](TODO.md#follow-up-from-7h3). The optional bgfx toolchain was unavailable.

Graph reads verified 2026-12-22 on `80247d1` plus this change. [Independent evaluation](docs/benchmarks/instance-addressing.md#graph-selection-boundaries) found that moving a draw across an overwrite could change its selected version at a valid address. [Group verification](docs/benchmarks/instance-addressing.md#group-verification) required rejecting exchanges across both dispatches and copies before unmap, retaining the mapping for retry and preserving the record checks. Each group now ends at its frozen cumulative input count with no partial input. Empty and array-only groups, splits and combinations passed. Both modes on SDL GPU and Vulkan on RTX and Radeon rejected the exchanges and restored the control images and bytes. All 52 graph audits and shared checks passed. Native draws stayed unchanged. The explicit timings do not isolate graph submission cost.

## 7H.2 Unified frame allocation and layout ownership

Verified 2026-12-22 on `441c529` plus this change. [Contracts](vendor/vrx/README.md#frame-allocation) · [Results and reproduction](docs/benchmarks/frame-allocation.md) · [Paired validation](docs/vrx-7h2/gpu/pairs.csv) · [Graph audit](docs/vrx-7h2/graph/audit.csv) · [CPU controls](docs/vrx-7h2/cpu/summary.csv)

Acceptance required a common four-kind allocator, atomic failure, independent bulk writes, typed per-reservation checks through merging and culling, selected copy and compute reads, unchanged matrix output and lifetime, and matched 7G controls. All 52 graph audits, both eight-placement suites, 75 Flecs cases and shared checks passed. Both backends reject ordinary storage and incompatible layouts. With 10k inputs the single owner uses 16 B and reserves 160,048 B against a 12,500 B bitmap. Compiler validation added 6–9 µs. Submission differences reversed with placement. The 6L small-write and persistent-worker recheck found a [remaining regression](TODO.md#follow-up-from-7h2). Timings cover one Ryzen and RTX system. [7H.3](#7h3-instance-addressing-and-independent-validation) addressed absolute matrix indexing and same-layout substitution.

## 7H.1 Isolate the command validation regression

Verified 2026-12-22 on `25474ed` plus this change. [Investigation](docs/benchmarks/command-validation.md) · [Pairs](docs/vrx-7h1/history/pairs.csv) · [Code placement](docs/vrx-7h1/layout/offsets.csv) · [Matrix control](docs/vrx-7h1/graph/)

Acceptance required matched explicit work across 6L, 7C, 7D, 7E and unchanged 7G, paired attribution and probe overhead, a substitution check and pinned 7F.2 outputs in both modes. All eight 7G pairs per backend regressed on 10k resident unique draws, by median 21.4 µs on SDL and 20.3 µs on Vulkan. The clearest increase was 7D to 7E. Draw checks and code placement affected the gap. Individual instruction costs remain unresolved. Five extra diagnostic walks cost about 0.94 ms. All 104 graph audits and shared checks passed. Both modes accepted a substituted owned index. [7H.3](#7h3-instance-addressing-and-independent-validation) added rejection. No production changes. Timings cover one GCC build configuration on Ryzen and RTX.

## 7G. Flecs render graph example

Verified 2026-12-20 on `b0fd12c` plus this change. [Example](examples/flecs_render_graph/) · [Probe](benchmarks/vrx/gpu/asteroids/run.sh) · [Results and API observations](docs/benchmarks/asteroids.md) · [Samples](docs/vrx-7g/)

Acceptance required the same paused scene and aligned velocity arrows on SDL GPU and native Vulkan, root-only culling with both draws recorded, and fresh geometry after population changes. Across 126 frame attempts per backend, all 16 paused image pairs matched. The overlay retained three groups and one dispatch. Selecting scene color retained one group and zero dispatches. Both plans transferred 8,456 B at 96 asteroids. Changing between 16 and 512 asteroids and returning to 96 restored both images. Inspection toggles, an injected presentation skip, slot reuse and shared checks passed. Window comparisons cover one RTX display. Inspection builds a second public schedule while enabled.

## 7. Add dependency-driven scheduling and the render graph

Verified 2026-12-20 through [7F](#7f-integrated-verification) on `973d5b4` plus this change. [Contracts](vendor/vrx/README.md#logical-work-and-resources) · [Architecture](docs/architecture.md#current-logical-declarations) · [Evidence](docs/benchmarks/execution.md)

A draw recorded before culling and its camera upload reads the generated vertices on SDL GPU and Vulkan. [7A](#7a-logical-work-and-resources) and [7B](#7b-dependencies-and-liveness) check independent branches, partial overlaps, explicit versions, side effects, cycles and dead outputs. [7C](#7c-compiler-integration), [7D](#7d-scheduled-copies) and [7E](#7e-compute-and-synchronization) lower live groups, transfers and compute in dependency order. Explicit frames preserve caller sequencing. Execution uses a single queue and one physical pass per live render group. Version age and priority remain in [8C](TODO.md#8c-evaluate-temporal-scheduling-and-frame-budgets).

## 7F. Integrated verification

Verified 2026-12-20 on `973d5b4` plus this change. [7F.1](#7f1-graph-construction-and-storage) isolated construction and memory costs. [7F.2](#7f2-integrated-execution) compared those candidates to 7E at equal physical work on both backends. Shared checks and [permanent controls](docs/benchmarks/execution.md#permanent-comparisons) passed. Keep the public schedule and sorted reasons, and use compact publication in the compiler. Performance results cover one RTX system and the measured workloads.

## 7F.2 Integrated execution

Verified 2026-12-20 on `973d5b4` plus this change. [Contract](vendor/vrx/README.md#graph-compilation) · [Report](docs/benchmarks/execution.md) · [Samples](docs/vrx-7f2/) · [Runner](benchmarks/vrx/gpu/graph/README.md)

Compare publication, pair lookup, split fields, access sizing and sequence reuse in both orders. Count accesses, internal arcs, live pairs, concurrent peaks and retained capacity. Require identical scheduling, diagnostics, T2, generated tables, images, buffer contents, synchronization and retirement at equal work. Separate live graph overhead, culling, view sharing and entry transfers. Retain the dense grid, chain, small graph after a peak, explicit 6K and 6L controls and the five-path comparison.

All 364 scene audits and four timing rounds passed. Publishing only live indices and copy boundaries lowered completed 100k-read frames from 18.19 / 17.76 to 14.47 / 14.43 ms on SDL GPU / Vulkan. Publication fell from 1,200,048 to 20 B with unchanged 28.2 MB builder peak. Defer pair lookup and split fields given the unique-grid cost and mixed frame results. Exact sizing remained allocator-sensitive. Sequence reuse reduced ordering time without consistent frame gains. A 10k indexed live graph cost about 0.93 ms above explicit execution. Removing six of eight operations kept the 65,664 B entry prefix intact.

## 7F.1 Graph construction and storage

Verified 2026-12-20 on `f627b52` plus this change. [Contract](vendor/vrx/README.md#dependencies-and-liveness) · [Graph tests](vendor/vrx/tests/graph.c) · [Report](docs/benchmarks/graph.md#graph-construction-and-storage) · [Samples](docs/vrx-7f1/) · [Runner](benchmarks/vrx/cpu/graph/run.sh)

Compare unchanged 7B and 7E at 1–100k repeated vertex reads. Confirm concurrent allocation peaks and isolate pair construction, scratch ownership, adjacency and field layout across shuffled shapes in both orders. Require exact live schedules and reasons, diagnostics, failure recovery and independent result lifetimes. Two sweeps of 101 samples per order and the shared checks passed. Both controls built 100k arcs for one published pair. Combining reasons during construction cut 100k medians from 8.31–8.54 to 4.09–4.20 ms but cost time and an extra 256 KiB for 16,384 unique pairs.

Keep the library unchanged. [7F.2](#7f2-integrated-execution) compares pair insertion and exact access capacity separately against 7E, and split fields against combined pairs. Reusable scratch retained peak allocations. Row rebuilds and selective bitsets had workload-dependent costs. Exact reservation saved 14.4 MB but was sensitive to heap history. The candidates measure CPU construction only.

## 7E. Compute and synchronization

Verified 2026-12-20 on `e1d8961` plus this change. [Contracts](vendor/vrx/README.md#compute-and-synchronization) · [Architecture](docs/architecture.md#scheduled-buffer-transfers) · [Checks and measurements](docs/benchmarks/compute.md) · [Samples](docs/vrx-7e/)

Freeze copies, dispatches and render groups in live order. Validate exact bindings, pipeline generations, queue and device limits, usage and ordered T2 independently. Both modes on SDL GPU and Vulkan read 20 and 3 between adjacent updates without a render pass and left 20 and 30 in place. Copies, successive writes and a draw consuming generated matrices matched the expected bytes and images with clean synchronization validation. Missing and reordered commands failed. Pins survived release, recompilation and failed waits through completion.

[Missing presentation images](docs/benchmarks/compute.md#submission-outcomes) skipped the entire graph, returned false and fenced an empty submission. Readbacks, successful acquisition, target-free compute and copy submissions and slot reuse passed. All 128 shuffled indirect cases preserved overlapping dependencies and disjoint reads. The 7D controls and shared checks passed, including both placement suites and the five-path comparison. Execution uses one queue. Asynchronous work needs cross-queue synchronization and measured overlap. Native indirect execution remains in [9](TODO.md#9-add-gpu-driven-rendering-incrementally) and integrated costs in [7F](#7f-integrated-verification).

## 7D. Scheduled copies

Verified 2026-12-20 on `350db6a` plus this change. [Contracts](vendor/vrx/README.md#scheduled-copies) · [Architecture](docs/architecture.md#scheduled-buffer-transfers) · [Checks and measurements](docs/benchmarks/scheduled-copies.md) · [Samples](docs/vrx-7d/)

Plan, emit and validate transfers in live render order. On SDL GPU and Vulkan both modes matched every intermediate pixel and final byte, including untouched gaps. Two adjacent updates stayed separate across the reader and merged without it. Explicit writable ranges inherit only the uncovered portions from the selected predecessor. Independent allocation tests confirmed that only one contiguous reservation can certify the generated suffix. Explicit frames retain one upload interval.

Queue validation passed for reads after writes, writes after reads and successive writes. Scheduled transfers stay on the device even with direct entry publication. Copy-only submissions bypass target acquisition and retain both operands through the fence. Fully culled graphs skip submission. Shared checks passed including both eight-placement suites, 32 explicit CPU controls and the five-path comparison. Execution uses aligned buffer regions on one queue. [7E](#7e-compute-and-synchronization) extends synchronization to compute and [7F](#7f-integrated-verification) measures graph costs.

The [6K scaling follow-up](docs/benchmarks/scheduled-copies.md#scaling-and-sdl-tracking) measured SDL buffer tracking on both SDL paths. The 1M unique probe counted 2.24 billion comparisons per frame. Coarse clock samples cannot attribute individual GPU tails. The 80 MB bgfx placement remains separate.

## 7C. Compiler integration

Verified 2026-12-20 on `7152ca3` plus this change. [Contracts](vendor/vrx/README.md#graph-compilation) · [Architecture](docs/architecture.md#current-recording-and-ordering) · [Checks and measurements](docs/benchmarks/compiler-integration.md) · [Samples](docs/vrx-7c/)

Acceptance required work identities independent of physical order, exact packet, binding, range and effect checks, joined producer versions before compilation, sealed retries in both modes, stale table rejection and physical phase assignment from the live schedule. [Two views](vendor/vrx/tests/integration.c) shared a publication through the last reader, selected different visibility and order and preserved strict cuts and batching permissions across an intervening pass. Five reference draws became three optimized draws with the same instance order. [Images](vendor/vrx/tests/support/graph_images.h) verified selected attachment loads, a live clear and a fully culled graph. Dead pins retired at submission and live references survived through fence completion.

Shared checks passed on both backends, including the explicit replay oracle and unchanged work and storage counts across all 32 controls. Keep one physical pass per live render group on a single color target. [7D](#7d-scheduled-copies) starts scheduled copies. Compute, integrated graph costs and the [small-write comparison](TODO.md#follow-ups-from-6l) remain open.

## 7B. Dependencies and liveness

Verified 2026-12-19 on `adb70f8` plus this change. [Contracts](vendor/vrx/README.md#dependencies-and-liveness) · [Architecture](docs/architecture.md#current-logical-declarations) · [Checks and measurements](docs/benchmarks/graph.md) · [Samples](docs/vrx-7b/)

Acceptance required named failures for missing producers, ambiguous writes, undeclared reads and cycles, exact read and write hazards across reused storage, independent reads and disjoint ranges, observable roots, culling, deterministic topological order and unchanged explicit execution. [Portable tests](vendor/vrx/tests/graph.c) verified all four root types, partial buffer and image writes, multiple versions and identical live groups, dependencies and schedules across 128 permutations. Declaring the draw before culling and its camera upload produced the required order.

Shared checks passed on both backends. All 32 explicit rows preserved work and storage counts. Graph analysis uses declared backing assignments and consumes no frame state. [7C](#7c-compiler-integration) feeds the schedule into compilation. Scheduled copies, synchronization and integrated performance remain open.

## 7A. Logical work and resources

Verified 2026-12-19 on `a8756be` plus this change. [Contracts](vendor/vrx/README.md#logical-work-and-resources) · [Architecture](docs/architecture.md#current-logical-declarations) · [Checks and measurements](docs/benchmarks/logical.md) · [Samples](docs/vrx-7a/)

Acceptance required stable pass, phase, work and version IDs, forward references, edges, roots and explicit initialized imports. [Declaration tests](vendor/vrx/tests/logical.c) verified a load before its writer, two views sharing an input, copy and compute stages, derived geometry, material and attachment ranges, effect boundaries and subresource overlap. [Publication and extraction joins](docs/benchmarks/flecs.md#inputs-to-the-graph-design) stay with the application. The [variable-output fixture](vendor/vrx/tests/support/variable_work.h) separates potential accesses, guaranteed count, bounded prefix, observable overflow, ordering, scratch and capabilities from physical commands. Execution remains in 9.

The [slot tests](vendor/vrx/tests/support/placement.h) verified versioned host and generated writes, readers, initialized tails, gaps and the record suffix across all eight Vulkan placements on both devices in both modes. Submission independently checked records and coverage. Shared checks passed with unchanged explicit work counts. [7B](#7b-dependencies-and-liveness) begins dependency and liveness analysis. Compiler integration and scheduled execution remain open.

## 6L. GPU execution efficiency and upload placement

Verified 2026-12-19 on `edb9e76` plus this change. [Report](docs/benchmarks/placement.md) · [Raw evidence](docs/vrx-6l/) · [Reproduction](benchmarks/external/README.md#gpu-intervals-and-upload-placement)

Acceptance required unchanged five-path matched and resident controls on discrete and integrated GPUs, fixed asteroid bins, whole and split timestamps, CPU stages, memory, throughput and tails, independent matrix and record placement, actual memory and copy audits, corruption, range, image, shader ID, cancellation and reuse tests in both modes, paired shader, binding and synchronization controls, two orders, per-workload decisions and [shared checks](TODO.md#implementation-and-verification-checklist). All passed on the RTX 5080 and integrated Radeon offscreen. Keep independent single-index validation and resolve producer mappings once per slot. Direct matrices with cached records helped fixed bins on both devices. Cached coherent staging remains the public preference. The Radeon matched asteroid timing anomaly and small-write overhead remain documented. [7A](#7a-logical-work-and-resources) and [8](TODO.md#8-optimize-physical-passes-and-transient-memory) carry forward coverage and lifetime requirements.

## 6K. Add a permanent native Vulkan backend

Verified 2026-12-19 on `15d40fd` plus this change. Acceptance required [6K.1](#6k1-direct-vulkan-reference), [6K.2](#6k2-shared-renderer-and-backend-contracts), [6K.3](#6k3-native-vulkan-execution), [6K.4](#6k4-integrated-comparison-and-regression-coverage), the [shared checks](TODO.md#implementation-and-verification-checklist), two documented and maintained backends and a reproducible [five-path comparison](benchmarks/external/README.md#integrated-controls). Both [SDL GPU and Vulkan](vendor/vrx/README.md#backend-selection-and-capabilities) use the same graph-free T2, validation and retirement contracts. Backend support is unconditional. The [remaining hardware and performance questions](TODO.md#follow-ups-from-6k) do not block 7A.

## 6K.4 Integrated comparison and regression coverage

Verified 2026-12-19 on `15d40fd` plus this change. [Report](docs/benchmarks/backends.md) · [Raw evidence](docs/vrx-6k4/) · [Reproduction](benchmarks/external/README.md#integrated-controls)

Acceptance required rejection of the 6K.1 placement mutations, full per-frame upload accounting, 207 CPU/GPU pairs including multi-pass rendering, matched first-index and T2 experiments with independent address, binding, image and shader ID checks, five-path core, threading and scaling runs, reversed orders, counter controls, regression investigation and the shared checks. Both backends passed both compile modes and index formats. Cached native staging reduced CPU validation at a GPU cost. Retain the shared stream and slice control. First index helped unique geometry but asteroid wall results varied. Measurements cover one RTX 5080. Three bgfx cases exceeded capacity and the 80 MB repeated upload changed placement.

## 6K.3 Native Vulkan execution

Verified 2026-12-19 on `8df321c` plus this change. [API](vendor/vrx/README.md#native-vulkan) · [Execution and controls](docs/benchmarks/native-execution.md) · [Evidence](docs/vrx-6k3/) · [Parent](#6k-add-a-permanent-native-vulkan-backend)

Acceptance required one-queue Vulkan execution of the full graph-free T2 contract in both modes, equivalent output and lifetime checks on SDL GPU and Vulkan, both examples on both backends, clean validation and the shared checks. Native managed and explicit execution now support offscreen and swapchain targets, recreation, owned and borrowed resources, uploads, descriptors, attachment operations, array and indexed instancing and fenced retirement. All 12 image readbacks matched. Cancellation, stale identities, retries, skipped presentation, partial failures, reuse and teardown passed. Both examples ran on the RTX 5080 and validation reported no errors.

The additional forced RADV test passed offscreen but this desktop rejected presentation on both backends. Comparative backend performance remains in 6K.4.

## 6K.2 Shared renderer and backend contracts

Verified 2026-12-19 on `c5954ef` plus this change. [Contracts](vendor/vrx/README.md#backend-selection-and-capabilities) · [API review and T2 audit](docs/benchmarks/contracts.md) · [Raw evidence](docs/vrx-6k2/) · [Parent](#6k-add-a-permanent-native-vulkan-backend)

Acceptance required portable compiler and resource interfaces, common managed and explicit lifetimes, independent decisions on each T2 alternative, preserved slice and shader semantics, the existing SDL suites and both public examples. Shared code now validates T2, owns frame slots and retires pins from native submission outcomes. The portable suite linked without SDL. Nine SDL suites, both examples, shader ID readbacks in both modes and the shared checks passed. All 53 native binding summaries matched after unifying nested clocks.

Retain the current encoding. First index and descriptor caching are possible with existing operands. Keep zero vertex and instance offsets to preserve shader-visible IDs. Native execution and comparative encoding measurements remain in 6K.3 and 6K.4.

## 6K.1 Direct Vulkan reference

Verified 2026-12-19 on `e2927f7` plus this change. [Results](docs/benchmarks/vulkan.md) · [Raw samples](docs/vrx-6k1/) · [Reproduction](benchmarks/external/README.md#direct-vulkan-reference) · [Parent](#6k-add-a-permanent-native-vulkan-backend)

Acceptance required an independent one-queue, three-slot offscreen reference, full strict VRX images, native work and offset audits, separate validation and reproducible wall, GPU and completed FPS comparisons. Resident asteroids isolated material and frame caching, uniform vs push base, shader math, placement and synchronization. Resident 10k unique meshes varied first index and base vertex independently on SDL and Vulkan. Both 6I follow-ups passed with fixed-placement order comparisons and frames 49, 50, 99 and 100 across the original eight strategies, including the 1,000 → 1,001 → 1,000 draw transition.

The shared checks, 57,133 paired frames and 501 readbacks passed. On one RTX 5080, mapped device-local staging cut asteroid GPU time from 179 to 45 µs while increasing renderer wall from 284 to 346 µs. A 13 µs difference from bgfx remains confounded. Both offsets helped in every unique-mesh pair for this shader. VRX execution and example support remain SDL-only pending 6K.2–6K.3.

## 6. Measure CPU optimizations independently

Verified 2026-12-18 through 6J. Acceptance required verified 6A–6J, measured benefits and documented tradeoffs for retained optimizations and the shared checks. See the [benchmark history](docs/benchmarks.md), [integrated evaluation](docs/benchmarks/integrated.md) and [engineering decisions](docs/engineering-findings.md). The [two independent 6I follow-ups](#6k1-direct-vulkan-reference) were verified with 6K.1.

## 6J. Renderer ownership and public API ergonomics

Verified 2026-12-18 on `01241dd` plus this change. [Contracts](vendor/vrx/README.md#managed-renderer) · [Report](docs/benchmarks/ownership.md) · [Raw evidence](docs/vrx-6j/) · [Reproduction](benchmarks/external/README.md#renderer-ownership)

Acceptance required managed examples without backend tables, T2 storage or repeated mesh uploads, safe owned and borrowed lifetimes through failure and reuse, and matched images and native work without a steady-state regression beyond control variability. The opaque renderer shares compilation and submission with explicit execution, including reference mode, executors and counters. It owns pipeline registrations and copied bindings. Initial data waits for a setup fence per buffer. Applications retain shader, layout, material, window, ECS and schedule choices.

Nine suites, sanitizer checks on the renderer, Bake rebuilds, both examples, formatting, Python and documentation checks passed. Triangle and Flecs transferred 80 and 960 bytes per frame. Across 79,609 GPU frames and 951 readbacks, work matched and warmed renderer calls made no measured executable heap allocations. CPU median differences fit control variation. Rotations and paired calls did not reproduce a consistent tail penalty. Measurements cover one GPU and single-producer offscreen scenes.

## 6I. External renderer comparisons

Controls verified 2026-12-18 at `b2c1d33`. Original checklist at `fa3746b`. [Report](docs/benchmarks/external.md) · [Raw controls and repeats](docs/vrx-6i/) · [Reproduction](benchmarks/external/README.md#reproduction)

Acceptance covered equal physical work and equivalent images across VRX, independent direct SDL and bgfx on five scenes. Separate scene preparation, setup, warmed CPU stages, process CPU, device timestamps, serialized latency, tails, throughput, counts, transfer and memory measurements passed verification. All 15,318 frames and 222 readbacks passed in the final series, alongside the shared checks and original binding audit.

On one RTX 5080, direct SDL led matched renderer CPU. VRX batching helped repeated, material and asteroid workloads. Grouping by material before recording helped again. Keep consecutive asteroid runs as a control because the binning ranking varied. Strict UI and unique geometry retained all draws. Results cover specific single-threaded Vulkan paths with different resource policies and shader binaries.

The [independent evaluation](docs/benchmarks/external.md#independent-evaluation) confirmed the controls for 6J and 9. Material ordering improved bgfx renderer time, leaving the best resident asteroid strategy open. Additional wraparound images matched. Both experiments are now part of [6K.1](#6k1-direct-vulkan-reference).

## 6H. Flecs and VRX integration experiments

Verified 2026-12-17 on `ed40035` plus this change. [Report and graph inputs](docs/benchmarks/flecs.md) · [Raw controls and repeats](docs/vrx-6h/) · [Application](benchmarks/flecs/README.md)

All eight target sizes through 1M particles fit. The public-API app matched direct scene images and expanded instances across layouts, allocation policies, 1/2/4/8 workers, migration, deletion, two cameras and update densities. Verified 75 cases in both orders and under oversubscription. Independent builds, recursive Bake, eight CPU suites, GPU smoke and timing, formatting and Python checks passed.

Grid generation and worker placement accounted for comparable historical gaps in isolation. Keep bulk reservations and joined worker counts. Group long compatible runs. A shared eight-worker pool beat the four/four split on frame rate with higher CPU and variable tick tails. Incremental CPU extraction helped through 10% changes. [Saved patterns](docs/vrx-6h/ranges.csv) cover the crossover for 8B. Matrix uploads remain frame-local. Results cover synthetic scenes on one GPU with one tick per frame for overlap.

## 6G. Real GPU performance and integration

Verified 2026-12-17 through 6G.6. The [integrated report](docs/benchmarks/integrated.md) compares retained CPU and GPU changes, submission, tails, memory and physical work. Preserve the controls for 6H and 6I.

### 6G.6. Integrated regression evaluation

Verified 2026-12-17 on `b0d384c` plus the test changes here. [Report and reproduction](docs/benchmarks/integrated.md) · [Raw samples](docs/vrx-6g6/). Acceptance covered M1/M5 controls, repeated 6C probes and all 25 ordering cases, two runs per mode of scaling and upload matrices, alternating replay and contention runs, independent binding rotations, three proof policies and repeated idle peaks. Reference output and physical work checks passed, as did eight C suites with warnings as errors, recursive Bake rebuild, demo verification and timestamps, shell syntax, formatting and Python type checks.

Keep local proofs and sealed planning. Repacking still depends on device. Binding rank and pool leadership varied. RSS plateaued across repeated peaks. Historical comparisons include machine variation. See the [6H follow-up](docs/benchmarks/flecs.md#isolating-the-6g6-regressions) on persistent unique recording and grid preparation. No shipping policy changed.

## 6G.5. Resource lifetime and memory stress

2026-12-16 · base `7ddeaa0` plus this change · [Measurements and verification](docs/benchmarks/memory.md)

Compared occupied spans, partition gaps and retained staging per slot and in aggregate. Both draw orders matched images and native work over 1,536 frames. Three slots retained 45 MiB. Vulkan command counts and heap estimates stayed flat as process RSS rose by about 1 GB. Internal command bytes remain opaque. Keep explicit slot fencing after 192 checked cycling and fencing submissions. Across 60 generations with worker and executor accounting, inline and delayed T2 and staging bytes agreed, cancellations released pins and 48 submissions retired safely.

## 6G.4. Mixed scenes and rendering policies

2026-12-16 · `7a0d4c5` · [Measurements](docs/benchmarks/policies.md)

Across 9,696 policy frames and 4,848 depth frames, native binds and reference images agreed. Fixed bindings helped packed meshes. Keep zero draw offsets pending shader and slice equivalence. Mixed frames retained fast batching for 92k inputs. Recheck proof costs and policy order in 6G.6.

## 6G.3. Scheduling, backend replay and application contention

### 6G.3B. Parallel scheduling and Flecs simulation contention

2026-12-16 · `90840fa` · [Measurements](docs/benchmarks/contention.md)

312,928 compilations and 4,848 GPU frames covered delayed dispatch, imbalance and competing simulation. Keep the four-worker emission floor and 16,384 planned draws. Independent processes leave shared pools open for 6H.

### 6G.3A. Backend replay and validation

2026-12-16 · `7e6aafd` · [Measurements](docs/benchmarks/replay.md)

12,726 frames and a native binding audit matched direct SDL and VRX work. Most replay scaling persisted in SDL. VRX added about 12 ns per unique draw at 100k. Per-command timers distorted validation and cache counters were unavailable.

## 6G.2. Upload strategies and staging budgets

2026-12-16 · `16d7ae7` · [Measurements](docs/benchmarks/staging.md)

42,420 frames per device plus the unchanged RTX control verified residency, sparse gaps and upload planning. Keep a single span for sealed tables. Repacking varied by device and adaptive budgets assumed known demand.

## 6G.1. GPU scaling and measurement boundaries

2026-12-16 · `90b54b3` · [Measurements](docs/benchmarks/scaling.md)

All 20 size and scene combinations ran twice per mode. Native work matched T2 across 8,080 measured frames with 240 readbacks. Replay took 14.80 ms of 23.11 ms CPU at 100k unique draws on the RTX 5080.

## 6F. Allocation planning and T2 emission

2026-12-16 · `344ea8c` · [Measurements](docs/benchmarks/emission.md)

Bulk reservation and parallel emission preserved all 32 standard streams. 58,176 emission trials supported large-list dispatch despite higher aggregate CPU.

**Done when** results include total compilation time, T2 bytes per draw and peak memory. Equivalent serial and parallel emitters must produce byte-identical T2 streams under shuffled completion. Verify exact capacity, overflow, worker failure, rollback, binding invalidation and reference replay.

## 6E. Parallel phase compilation

2026-12-15 · `ffc3bcf` · [Measurements](docs/benchmarks/parallelism.md)

Local proofs, arena validation and disjoint table writes preserved all 32 standard streams. Eight workers roughly halved four-phase compilation. Keep inline execution for high dispatch costs.

**Done when** the comparison identifies where parallel work pays off and shuffled completion produces the same T2 and staging bytes as serial planning, including deterministic instance offsets and bindings.

## 6D. Gathering, sorting and opaque binning

2026-12-15 · `08a0f20` · [Measurements](docs/benchmarks/ordering.md)

Dense placement, stable sparse radix and state runs preserved 32 standard streams. Depth bands increased cost in the original small scenes. See 6G.4 for larger workloads.

**Done when** comparisons cover sorted and shuffled inputs, single and multiple phases, and preserve duplicate detection, deterministic ties, depth and painter order, side effects and explicit boundaries.

## 6C. Validation and recording efficiency

2026-12-14 · `3985558` · [Measurements](docs/benchmarks/validation.md)

Pre-sort validation and typed recording preserved 32 T2 streams and counts across 15,352 matched observations. The extra compact range stream did not pay off.

**Done when** recording and validation costs per draw are measured separately and stale handles, invalid ranges, incompatible usage, missing matrix coverage and premature retirement remain covered at the relevant trust boundaries.

## 6B. Upload allocation and fragmentation

2026-12-14 · `8714fca` · [Measurements](docs/benchmarks/allocation.md)

Direct placement reduced 8,192 interleaved writes to two copies with sufficient staging. Gapped writes still required 8,192 copies. Readbacks confirmed untouched bytes.

**Done when** all three patterns and mixed workloads reproduce expected destination bytes, preserve untouched gaps and report physical copies, transferred bytes, CPU and GPU timings and peak memory. Verify that retained changes preserve contiguous upload performance within measured run variability. Carry promising strategies and their controls into 6G.

## 6A. Benchmark controls and hardware profiling

2026-12-13 · `01f6112` · [Measurements](docs/benchmarks/controls.md)

7,676 paired trials matched counts and footprints. GPU controls retained 2,424 samples with readbacks. Host cache and DRAM counters were unavailable.

**Done when** repeat runs reproduce logical results, quantify timing overhead and variability, and identify the dominant stages for each workload. Record unavailable hardware counters explicitly.

## 5. Separate batching, allocation planning and T2 emission

2026-12-13 · `ab511f0` · [Measurements](docs/benchmarks/baselines.md#milestone-5-comparison)

Eight CPU suites and GPU checks verified independent phase plans, ordered allocation and private T2 emission. Four-phase T2 fell from 110,700 to 29,100 bytes. Per-lookup clocks inflated measured costs.

**Done when** reference and optimized results agree for mixed indexed and array draws, repeated meshes, incompatible bindings, side effects, batch limits and order-sensitive draws.

## 4. Separate recording, scheduling and phase ordering

2026-12-13 · `ce4fd9a` · [Measurements](docs/benchmarks/baselines.md#milestone-4-comparison)

Explicit pass sequencing and phase policies replaced global sorting. Shuffled execution and GPU checks passed. Persistent worker trials exposed gathering and ordering costs.

**Done when** shuffled worker submissions produce the same required ordering, transparent draws sort across materials, UI painter order survives batching, and empty frames compile without a manual sort.

## 3. Replace replicated uploads with destination-aware copies

2026-12-13 · `bbac609` · [Measurements](docs/benchmarks/early.md#3-replace-replicated-uploads-with-destination-aware-copies)

Destination slices replaced replicated uploads. All 22 shared rows transferred one third of the original bytes when nonempty. The 16 MiB case emitted three copies. Small writes cost more CPU.

**Done when** empty frames upload nothing, storage-only frames touch only storage, and 8 MiB of vertices, 2 MiB of indices and 6 MiB of storage transfer 16 MiB before padding. Test gaps, overlap, multiple copies per destination and frame-slot reuse.

## 2. Establish resource identity, ownership and lifetimes

2026-12-13 · `d7ba7bb` · [Measurements](docs/benchmarks/early.md#2-establish-resource-identity-ownership-and-lifetimes)

Generation checks and pins protected a released buffer through two outstanding fences and slot reuse. All 22 rows preserved commands and traffic. Larger descriptors increased CPU and memory costs.

**Done when** tests reject stale and cross-frame references, overflowing ranges, invalid alignment and incompatible usage. Reusing a slot cannot change a recorded draw or free an in-flight allocation.

## 1. Establish correctness and performance baselines

2026-12-13 · `9aa885e` · [Measurements](docs/benchmarks/early.md#1-establish-correctness-and-performance-baselines)

The independent oracle checked 22 CPU rows and the GPU comparison matched 480,000 pixels. Original state-first sorting failed transparent and painter ordering. Explicit ranks provided the initial reference.

**Done when** a repeatable run reports correctness, command counts, bytes and timings for the same workloads before and after each change.
