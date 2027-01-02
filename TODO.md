# VRX roadmap

## Where to start

Follow the named request first. For renderer performance, start with [first-index addressing](#first-index-addressing).
For other work, browse [independent follow-ups](#independent-follow-ups).
Check the trigger before resuming [GPU experiments](#gpu-experiments) or [conditional research](#conditional-research).

[24.3 Simplify the public API](TODO-DONE.md#243-simplify-the-public-api) completed the source and API migration.
Use the [renderer baseline at `6733fa9`](docs/benchmarks/baseline.md) for new comparisons.
Keep ordinary packets, full submission validation and grouped indirect draws in production.

[Architecture](docs/architecture.md) · [Research](docs/research.md) · [Findings](docs/engineering-findings.md) ·
[Verification](#verification-by-change) · [Milestone IDs](#milestone-id-lookup) · [Completed work](TODO-DONE.md)

## Renderer performance priorities

| Order | Question | Evidence |
|---|---|---|
| 1 | [First-index addressing](#first-index-addressing) | [10k index binds fell to one](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/backends.md#addressing-and-t2). Asteroid frame costs varied. Verify mixed direct and indirect draws before timing. |
| 2 | [Per-frame graph compilation](#per-frame-graph-compilation) | [10k unique Vulkan inputs](docs/benchmarks/baseline.md#what-was-measured) took 291 µs to compile explicitly, 952 µs with a fresh graph and 874 µs with a reused plan. |
| 3 | [GPU time and upload placement](#gpu-time-and-upload-placement) | [Matching placement](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/placement.md#native-vrx-and-bgfx) reversed the RTX GPU time gap against bgfx at extra CPU cost. |

### First-index addressing

Compare first index and slice binding on identical T2, changing replay alone. Derive the direct draw's
first index from the validated byte offset and index width. Keep [indirect arguments](vendor/vrx/README.md#cpu-generated-indexed-indirect-draws)
and [indexed run offsets](vendor/vrx/README.md#compatible-indexed-runs) relative to the selected slice.

- [ ] **Verify addressing before timing.** Use the [command tests](vendor/vrx/README.md#headless-command-checks)
  to exercise direct → indirect → direct draws sharing one [T2 index binding](vendor/vrx/src/rendering/compiler/emit.c#L162)
  at a nonzero byte offset. Repeat with 16-bit and 32-bit indices. Check each draw's effective byte range,
  bounds, base vertex and shader-visible IDs. Check native bind counts separately from T2 binds.
- [ ] **Measure replay and frame delivery.** Verify images and measure binds, replay and completed FPS
  on both backends using 10k unique resident meshes.
  Before changing indexed draws, isolate asteroid wall time with fixed bins, alternating handles and widths,
  dynamic slices and both counter settings. Keep slice binding if inconclusive.

### Per-frame graph compilation

- [ ] **Compare recording paths.** Hold the producer fixed for 10k unique, ordinary material and producer-binned
  material inputs. Compare explicit, fresh and reused plans. Separate plan construction, binding, dependency
  checks, traversal and emission. Confirm savings without probes in both orders at equal commands, images and
  buffers. Report completed FPS and P99 on both backends. Isolate the [repeated-input and asteroid regressions](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-closure.md#limits-and-repeated-losses)
  before attributing them to the graph driver.
- [ ] **Check resident inputs.** Isolate the [10k loss against fresh recording](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#paired-results).
  Separate the extra permission candidate, traversal and validation. Preserve whole-buffer proofs and exact
  restricted and sampled reads, including culled groups.
- [ ] **Investigate the small scene.** Repeat the [96-body comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#compact-tails) in both
  orders and backends with fresh recording and reused plans. Separate slot acquisition, submission and waits.
  Check whether FPS falls at equal GPU work and lower process CPU. Retain 512-body and overlay controls.

### GPU time and upload placement

- [ ] Compare native VRX, sequential bgfx and direct Vulkan on RTX and Radeon at [matched placement](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/placement.md#gpu-gap-at-equal-placement)
  and each default. Vary shader cost at fixed draws to confirm saturation. Separate copy and render intervals
  from CPU preparation and submission. Report extra CPU cost. Require repeated device savings that improve
  completed FPS or latency tails at equivalent output before changing placement.
- [ ] Before selecting native push constants, repeat the [binding controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/placement.md#shader-binding-and-synchronization-controls)
  in VRX on both devices. Capture clocks and isolate Radeon 50k-draw timestamp sensitivity before attributing
  changes to shaders or barriers.

## Independent follow-ups

[Flecs](#flecs-extraction-and-revision-costs) · [Compiler and plans](#compiler-and-plans) ·
[Storage and uploads](#storage-and-uploads) · [Radeon images](#radeon-image-discrepancy) · [Presentation](#radeon-presentation)

### Flecs extraction and revision costs

Keep [persistent descriptions](vendor/vrx/README.md#persistent-render-descriptions) optional, preserve binding
optimizations and group known opaque materials only where order permits.

- [ ] **One current view.** Compare full gather, [exact cache updates](benchmarks/flecs/src/Vrx.c) and
  [immutable publication](benchmarks/external/elements.py) for all clustered and scattered rates at 100k slots
  on both backends. Fix the plan, allocator, grouping and draws. Upload 8 MB in one region per frame.
  Audit view-only changes outside timing. Changed slots alone cannot prove visibility or depth order.
- [ ] **Two retained readers.** Compare immutable publication and full snapshots at equal lifetimes.
  Keep replaced revisions, handles, asset definitions and transforms through each reader's last use.
  In both workloads audit generations, exact changed runs, unchanged records, draw order and full images outside timing.
- [ ] **Attribute costs.** Separate tracking, extraction, directory and page copies, publication, retirement,
  changed-run traversal, per-view resolution, projection and packing. Vary copy-on-write page size at fixed
  dirty destinations, then isolate batched handle lookup with identical layout and generation checks.
  Repeat both orders without probes. Report process CPU, GPU time, FPS, latency tails and peak retained bytes.

Identify dominant costs by change rate and reader count. Keep full rebuilding available.
Adopt only repeatable frame gains that justify CPU, memory and tail costs at equal outputs and lifetimes.

### Compiler and plans

For graph publication, separate live sorting from sorting and combining dependency pairs.
Keep the [combined cycle diagnostic](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#graph-projections) and both projection controls.

#### Shared instance inputs

- [ ] Compare [shared inputs with the bitmap baseline](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/reuse.md#attribution-and-limits) at identical owner
  order and exact selections. Isolate packet traversal and validation locality. Preserve mixed and split table
  checks. Compare CPU, completed rates and capacity on both backends.

#### Repeated array transforms

- [ ] Isolate the [100k repeated-matrix cost](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/transforms.md#submission-cost) from pass merging. Compare a
  matrix per draw with ordered runs of byte-identical matrices through all-distinct inputs. Check every draw
  before unmap, including inherited state and group boundaries. Measure allocation, validation, submission,
  retained bytes, process CPU and completed FPS on both backends.

#### Pass adjacency

Keep the [scheduling experiment](docs/research.md#scheduling-and-pass-merging) in benchmarks. Preserve public ordering.

- [ ] **Compare orders.** At identical IDs and inputs, compare current order with a deterministic schedule
  that moves independent load prerequisites before the clear when legal. Toggle merging for both.
  Include both [Flecs roots](examples/flecs_render_graph/src/graph.c),
  the [adjacent chain](vendor/vrx/tests/support/graph_images.h), both [required overwrites](vendor/vrx/tests/support/compute_images.h)
  and an observable clear where adjacency cannot save a pass.
- [ ] **Verify each schedule.** Shuffle recording. Preserve live work, dependency reasons, strict order,
  draw identities and indexed boundaries. Recompute lifetimes, copy boundaries, synchronization and merges.
  Verify full images, buffers, effects and retirement on both backends.
- [ ] **Measure the tradeoff.** Repeat in reverse order. Report passes, observable barriers, peak live bytes,
  setup, process CPU, GPU time, completed FPS and tails. Isolate reordering cost with merging disabled.

Recommend adoption or deferral at equivalent output and effects. Pursue only repeated frame time or throughput
gains over the current order with merging enabled that justify memory and tail costs.

#### Graph roots and packet reads

- [ ] Name the scene and overlay root choices so `show_arrows` is explicit at setup and selection in the [Flecs example](examples/flecs_render_graph/src/graph.c).
  Repeat [window and title checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/dynamic-lists.md#window-and-title-checks) with both roots on one plan.
- [ ] Share one definition of packet reads between [fresh expansion](vendor/vrx/src/rendering/recording/logical.c)
  and [plan validation](vendor/vrx/src/rendering/compiler/instantiate.c). Preserve separate scheduling paths,
  command and table equivalence and scratch bounds.

### Storage and uploads

#### Compact plan storage

Start here for storage work. This study is independent of GPU-driven rendering.

- [ ] **Reuse attachments.** Compare the [current payload](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/payloads.md#layout-and-retry) with omitting the
  inline color attachment on joined operations when the plan owns it. Leave fresh recording unchanged.
  Extend the group sweep with real dispatches, multiple render groups, representative GPU-driven counts and
  small fresh graphs after a peak. Require identical commands, images and buffers without extra allocations.
  Adopt only if retained bytes fall and repeated frame gains justify latency costs on both backends.
- [ ] **Check device-heavy plans.** Isolate [256 and 2,048 copies](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/payloads.md#sensitivity-to-cpu-and-allocation)
  and 50k asteroid compile and latency changes. Separate binding, lowering and emission from allocator placement,
  submission and waits. Pin CPUs, repeat both orders with unchanged controls under default and fixed allocators,
  then recheck completed FPS and tails without probes at equivalent physical work and output.

#### Array capacity after peak use

- [ ] For optimized fresh graphs and reused plans, drop from 10k to two draws.
  Compare [current reuse](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/arrays.md#allocation-and-reuse) with releasing spare capacity
  after sustained low use. Vary that interval and repeat the peak. Measure bytes by array, allocations,
  regrowth time and latency tails. Verify allocation-free worker recording, retry and output equivalence.
  Change policy only if memory savings justify regrowth.

#### Mixed upload recording

- [ ] Isolate the [optimized 16 MiB slowdown](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/transients.md#mixed-upload-timing) against `062eee9`.
  Alternate order and repeat at fixed allocation alignment. Separate writes, reservation and compilation.
  Match reference mode, explicit commands and transferred bytes.

#### Small writes and allocator placement

- [ ] Compare the Flecs graph baseline with the current allocator at matched call sites, CPU affinity
  and code placement. Separate uncontended checks and failed exchanges, including the eight-worker mirrored
  five-byte case against transient storage. Preserve independent requests, zero tails and coverage.
  Keep 128-write blocks as the known-count control. Repeat the reference interleaved slowdown.
  At 8,192 writes, compare reference and optimized recording with matched allocator entry alignment and
  reversed binary order. Separate [allocator and caller placement](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#packet-traversal-and-interleaved-writes)
  at fixed staging offsets before changing either.

### Radeon image discrepancy

- [ ] Rebuild the [compact shader](support/rendering/shaders/asteroids.vert) matrix from separately rounded
  projected columns. Match the final matrix-vector multiply, 16 B bodies and references, and draw order.
  [Regenerate and validate](support/rendering/README.md). Leave the [graph matrix shader](benchmarks/vrx/gpu/graph/scene.vert) unchanged.
- [ ] Reproduce `33e85b4` on affected RADV. Require identical same-device offscreen BGRA against the matrix
  control for [seven cases](docs/data/vrx-7h4/asteroids/paused.csv), both roots and modes, Vulkan on Radeon
  and RTX and SDL on RTX. Check RTX windows for resize, arrows, skips and slot reuse.
- [ ] Repeat [paired matrix runs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compact-asteroids.md#paired-frame-cost) on both RTX backends and roots at
  96 and 512 bodies (3,848 and 20,488 compact bytes). Disable inspection. Alternate four rounds of 32 warmups
  and 3,001 frames. Separate CPU stages and tails, GPU intervals and completed FPS from image validation.

### Radeon presentation

- [ ] Recheck [presentation](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/native-execution.md#reproduction-and-limits) on a Radeon-driven display.
  Both backends passed offscreen and failed presentation with forced RADV on the NVIDIA desktop.

## Conditional research

### Compact recording adoption

**14 is deferred.** [Isolated recording](TODO-DONE.md#141-isolated-compact-recording) and
[whole-frame selection](TODO-DONE.md#142-whole-frame-recording-choice) helped grouped inputs.
The [placement study](TODO-DONE.md#143-isolate-code-placement) could not explain the Vulkan asteroid slowdown.
Reopen only when selection can be isolated from ordinary compiler code. Verify loop bytes and offsets
and reproduce the regression without forcing placement.

- [ ] **Before adoption**, repeat the [five ordinary controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/frame-recording.md#ordinary-packets-against-cc82332)
  against `cc82332` without forced placement. Require recovery within variation plus repeatable material and
  asteroid gains, including plan validation, generation and tails. Then run [permanent comparisons](#permanent-external-comparisons)
  and [shared checks](#shared-renderer-checks). Keep ordinary packets if they regress.

### Draw validation and packet traversal

**15.1** retained the [full validator](TODO-DONE.md#151-isolate-draw-validation). For validation changes, check
both mixed producers at 2,001 draws before timing completed frames. Preserve every record, offset, lifetime
and rejection guarantee. Require repeatable gains across layouts and completed frames.

#### Check compiler packet traversal

- [ ] **15.2** resumes only after a packet layout or traversal change, or a reproduced gather regression.
  Submission validation alone does not qualify. Compare 100k repeated inputs and four extra workers against the
  [fixed-stride proof](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#correcting-traversal). Retain [mixed-worker arenas](vendor/vrx/tests/arrays.c),
  10k repeated latency and both counter settings. Separate gather, validation and completed frames.

### Work scheduling and definition lookup

At the next shared batch scan change, run the [bounded state-only comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-batches.md#optimization-decisions).
Keep scheduling in Work. Graph-only changes do not trigger this study.
Consider a Bloom filter only for frequent expensive [definition misses](vendor/vrx/src/work/compiler/compile.c)
when an exact index costs too much. Verify possible hits exactly.

### Scoped allocation and in-place heaps

- [ ] **8D.5 Scoped allocation.** If profiling shows significant allocation costs, compare stable pages and
  individual allocations separately for inherited fragments and roots, then copied plan declarations.
  Separate graph-build and revision lifetimes. Test partial updates, many roots and retained readers.
  Require stable addresses, correct failure cleanup and repeated time savings that justify peak and retained bytes.
- [ ] **8D.6 In-place heaps.** Wait for another compatible production workload. Compare shared typed operations
  against the ready queue and lifetime sweep. Preserve smallest-ready-ID order, latest-reader intervals,
  tie breaks and scratch reuse. Require identical results, no extra allocations and no repeatable slowdown.

### SDL buffer tracking

- [ ] At 100k and 1M unique draws through direct SDL and VRX, change only [per-command-buffer lookup](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/scheduled-copies.md#scaling-and-sdl-tracking)
  against stock SDL. Separately audit commands, bindings, placement, addresses, full images and retention.
  Time both orders and report wall time, process CPU, FPS and added memory before pursuing upstream changes.

## GPU experiments

Use the [GPU-driven controls](TODO-DONE.md#9-add-gpu-driven-rendering-incrementally).
Commands and expansion are independent of frame scheduling.

### GPU-bound frame scheduling

**9A is suspended.** Only resume with a new application trace where two optional requests share a producer
outside required work. Replay cost bounds first. Measure only if double charging could change admission.
The [original 288 pairs](docs/benchmarks/admission.md#admission-results) changed no choices.
Keep the [68 stable cases](docs/data/vrx-9a/admission/decision.csv) as negative controls.

<a name="check-whether-shared-costs-change-admission"></a>

- [ ] **9A.3 Check whether shared costs change admission.** Recheck the [bottleneck](TODO-DONE.md#9a1-establish-the-bottleneck)
  with scheduling off at 1440p and 4K, retaining a CPU-limited control. Fix frusta, readers, versions and
  [strategy](TODO-DONE.md#9a2-fix-the-rendering-strategy). Use resident materials, fully regenerated candidates,
  preceding-block sums and one command per frustum shared across readers. Keep the [six-view plan](benchmarks/vrx/gpu/bottleneck/plan.h)
  with all views exported and overflow flags rooted as the full-update control.
  Identify mandatory producers with no optional updates. Have the application specify optional work, effects,
  priorities, deadlines, invalidations, age and quality. Replay identical requests in each comparison.
  Bound marginal shared cost separately. On both backends at 8.33 and 16.67 ms, vary only independent versus
  once-per-prerequisite costs. Report selected work, margins and sensitivity to unchanged variation.
  Classify each case as repeatably changed, identical or uncertain. Leave uncertain cases open.
  - Four [heavy SDL 4K margins](docs/data/vrx-9a/display/decision.csv) at 8.33 ms remain uncertain.
    If needed, repeat only those four with the desktop absent or on another GPU. Verify adapter and client
    activity before and during collection. Missing readings leave isolation unproved. Keep both orders
    and [instrument controls](benchmarks/vrx/gpu/admission/display.md), including two stamps. Separate duration,
    completion and host spacing. Require prefix and mandatory overrun agreement across repeats and the
    [original bounds](benchmarks/vrx/gpu/admission/README.md#measurement-and-decision-rule).
    If gaps disappear, restore sharing and repeat before assigning cause.
- [ ] **Compare policies.** Require two admitted requests sharing an optional producer and a changed feasible
  choice beyond variation at a fixed budget. Retain identical-choice controls. At both budgets and backends,
  replay identical bursts and sustained overload with multiple frames in flight and no per-frame idle wait.
  Fix rendering strategy. Compare full updates, application intervals, round-robin, application priorities and
  VRX selection before recording. Repeat the policy with independent costs and record changed decisions.
- [ ] **Verify each decision.** Preserve required work and retirement. Compare with a rebuild of selected versions.
  Measure image error against full updates, per-reader age, update rates, skipped and deferred work, deadline
  misses and mandatory overruns. Exercise camera cuts, resize, failures and late completion with readers in flight.
  Empty one full view while another retains its result. Keep candidate versions, occluders, records, command
  slots, both counts and both overflow flags from one update. Invalidate stale coverage on disocclusion.
- [ ] **Measure delivery and overhead.** Repeat both orders with unchanged controls. Report completed budget
  misses, FPS, request-to-own-completion P50/P95/P99, scheduler time, process CPU, GPU time and peak retained
  bytes. Separate completion gaps, retirement bounds and observation costs. Run disabled [permanent controls](#permanent-external-comparisons).

Close after [shared checks](#shared-renderer-checks) and a matched GPU-bound decision. Keep selection with the
application unless VRX repeatedly beats its best policy on misses or tail latency at comparable update rates,
equivalent quality and freshness, with disabled overhead within noise.

### GPU-generated commands

Keep the verified [device limits](TODO-DONE.md#101-check-device-support) and
[execution checks](TODO-DONE.md#103-verify-execution) fixed for cost comparisons.

<a name="measure-end-to-end-costs"></a>

- [ ] **10.4 Measure end-to-end costs.** Deferred after 44 losses and no gains. The [four unresolved RTX cases](docs/benchmarks/generated-costs.md#open-comparisons)
  exhausted their [prescribed pairs](docs/data/vrx-10/costs/cases.csv). Keep grouped execution. Resume only
  when a specific workload or measurement change can resolve them, such as isolating GPU clients.
  - Compare CPU grouping with generated state selection for changes within a view on the [direct Vulkan workloads](TODO-DONE.md#102-isolate-state-changes).
    Match fixed and supported counted runs, both views, all supported state distributions, offsets and counts
    including empty groups. Keep maximal groups and partitioning fixed.
  - Audit each path against the scene for counts, tails, overflow, order, effects and images. Time each with
    its generation and synchronization, excluding diagnostic overlap, host gates and readbacks. Retire scratch
    after execution. Repeat disabled controls for shared path changes.
  - Fix warmups, sample count and rule before collection. Alternate four matched pairs interleaved with four
    identical-run pairs. Record clients and display use. Report CPU grouping and replay, GPU generation,
    preprocessing, execution, synchronization, peak and retained bytes, completed FPS and tails.
    Stop after those pairs. Apply the [per-case variation rule](docs/benchmarks/generated-costs.md#decision-by-distribution)
    in both orders. Record unsupported cases separately and leave conflicting, noisy or uncontrolled results open.

Close by state distribution against the best supported grouped path. Adopt only repeatable completed-frame
gains that preserve behavior and justify preprocessing, storage and tail costs.

### Dynamic work expansion

**11 is deferred** until compatible hardware and tools support [GPU Work Graphs](docs/research.md#gpu-generated-work).
Neither tested driver advertised `VK_AMDX_shader_enqueue`. Verify node compilation, device enablement and
limits first. Preserve external dependencies, synchronization, retirement and strict order outside unordered nodes.

- [ ] **Establish the baseline.** Compare expansion inside one operation against optimized compute and indirect
  visibility and LOD on the same device, plus generated commands where supported.
  Measure both [prefix scans](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#prefix-scaling) at each scale.
  Keep the fastest supported producer and consumer across single instancing, fixed and compact counted runs.
- [ ] **Match the expanded work.** Fix scenes, cameras, rules, memory budgets and equivalent shaders. Start with frustum
  culling. Compare regular and irregular expansion at equal child work, then vary fan-out independently of empty
  batches. Separate stable record and command compaction, tail initialization and synchronization from node
  execution. Check IDs, LODs, counts, effects, images, empty and maximum expansion, overflow, backing retirement
  and later readers. Account for work differences before attributing gains.
- [ ] **Measure costs.** Separate initialization, steady CPU submission, GPU time, latency, throughput, traffic,
  peak scratch, backing memory and observable occupancy.

Repeat equivalent runs in both orders. Keep compute and indirect execution unless completed-frame gains justify
tail and backing costs. Record unsupported cases and leave unmeasured comparisons open.

## Implementation and verification checklist

Follow the [workflow](AGENTS.md#vrx-roadmap-workflow), [verification scope](AGENTS.md#verification-scope),
[Work model](docs/work-model.md), [Work contract](vendor/vrx/WORK.md) and [renderer contract](vendor/vrx/README.md).
Keep [module ownership](docs/architecture.md#target-module-dependencies) and [execution boundaries](docs/architecture.md#current-recording-and-ordering)
explicit. Update contracts and types before implementation and callers.

### Verification by change

State the decision, missing evidence and action for each outcome. Reuse matched evidence. Skip experiments
whose outcomes cannot change the decision. Fix the control, variable, correctness checks, sample limit and
decision rule first. Start at the affected stage. At the limit, document uncertainty and what could resolve it.
Keep explicit task and closure criteria in force.

| Change | Required evidence |
|---|---|
| Work theory or standalone policy | Worked examples and counterexamples. Match plans, costs and rejections to the independent reference under equal constraints. Run isolated C11 checks without a rendering SDK, GPU or FPS threshold. |
| Move a rule into Work at unchanged behavior | Verify both production callers, isolated Work and both headless targets. Measure the stage and storage. No speed threshold. |
| Correctness, tests or retention of an optimization | Run affected deterministic tests. Separate legality and command bounds. For device changes check images, buffers, synchronization and lifetimes without timing. Test-only work closes on its own checks. |
| New renderer algorithm, representation or strategy | Compare the unchanged path at equal output and matched inputs in both orders. Measure affected CPU stages, GPU intervals or memory. Command counts alone cannot show speedup. |
| Strategy adoption or renderer closure | Compare completed frames, tails, CPU, GPU and retained memory. Apply [permanent comparisons](#permanent-external-comparisons) where relevant and [shared checks](#shared-renderer-checks) at closure. |

For compiler algorithms or ownership changes, compare production and test source sizes separately, linked
size, complexity, allocations and peak scratch with matched inputs and flags. For interface changes check all
callers including tests and benchmarks. Remove obsolete probes only after preserving unique coverage.
A failure alone cannot justify removal. Update runners and links and preserve [pinned controls](docs/benchmarks.md#restore-the-archive).

### Package checks

- Check the [worked cases](docs/work-model.md#checks-for-an-independent-reference) against the reference.
  Run `sh vendor/vrx/tests/work/run.sh` and `sh vendor/vrx/tests/work/isolate.sh` per the [C11 guide](vendor/vrx/WORK.md#build-and-test).
  For library integration run `sh vendor/vrx/tests/archive.sh` with SDK headers and link a Work consumer against `libvrx.a` alone.
- Run affected renderer tests for new fixtures. Use `bash vendor/vrx/tests/run.sh --equivalence` for the
  [bounded comparison](docs/work-equivalence.md), `--vulkan-commands` for native recording and `--models`
  for grouping, plan and view checks.

### Shared renderer checks

- Verify dependency direction, public includes for consumers, current examples, tests and benchmarks.
  Remove obsolete contracts, files and build inputs.
- Run `bash vendor/vrx/tests/run.sh --gpu` with warnings as errors, including portable, graph, image and
  Vulkan lifetime checks. Run `--placement` on compatible devices.
- Run `bake rebuild` after public header changes, `bake rebuild -r`, `bash examples/smoke.sh` on both
  backends, configured lint and type checks, and `bash benchmarks/run.sh --gpu` for CPU, images and timestamps.
- Complete the [performance comparison](#performance-and-regression-tracking) and link unresolved regressions.

## Permanent external comparisons

For integration decisions and renderer closure after replay, synchronization or strategy changes, run the
[five-path core, graph, threading and scaling controls](benchmarks/external/README.md#integrated-controls)
with temporal scheduling off. Include SDL GPU, native Vulkan, placement controls and direct Vulkan.
Match useful compute and indirect work on the same device.

- Preserve individual, single, fixed, compact padded and counted cases to isolate grouping and count fetch.
  Use [CPU plan, scan and density controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#reproducing-the-experiments) for visibility,
  compaction and command capacity.
- Compare explicit, fresh and reused plans separately against [sequential bgfx](benchmarks/external/bgfx.c).
  Match physical work, images and uploads for backend costs. For strategy changes match logical inputs,
  images and effects and report physical differences. Separate ordinary and producer-grouped inputs,
  cold compilation and steady execution.

## Performance and regression tracking

Compare targeted changes with the unchanged path. At renderer closure also compare matching workloads
with the preceding milestone and [`6733fa9`](docs/benchmarks/baseline.md). Record the first matched control
for other workloads. Update the [report and raw data](docs/benchmarks.md) under the [retention policy](AGENTS.md#vrx-benchmark-retention).
Note missing data and changed timing boundaries. Report the following as instrumentation permits.

| Area | Measures |
|---|---|
| CPU | Graph builds and time per definition, per-frame instantiation, recording and generation per input draw, stage costs, elapsed time and single-worker recording time divided by N-worker time |
| Commands and memory | T1 bytes per input, T2 bytes per emitted draw, inputs per emitted draw, peak working bytes and metadata per allocation |
| Uploads and GPU | Useful/transferred bytes, requested/emitted copies, command-buffer time, isolated copy throughput, CPU submission and waits |
| Variation | Sample count, median, P95 and P99 where supported |

## Milestone ID lookup

Use task names for requests. [Completed work](TODO-DONE.md) lists assigned IDs and verified subsections
through 24. Reserve the following open IDs as well. Choose an unused number for new work.

| ID | Open work |
|---|---|
| 15, 15.2 | [Draw validation and packet traversal](#draw-validation-and-packet-traversal) |
| 14 | [Compact recording adoption](#compact-recording-adoption) |
| 11 | [Dynamic work expansion](#dynamic-work-expansion) |
| 10, 10.4 | [GPU-generated commands](#gpu-generated-commands) and [unresolved costs](#measure-end-to-end-costs) |
| 9A, 9A.3 | [GPU-bound frame scheduling](#gpu-bound-frame-scheduling) and [admission](#check-whether-shared-costs-change-admission) |
| 8D.5, 8D.6 | [Scoped allocation and in-place heaps](#scoped-allocation-and-in-place-heaps) |
