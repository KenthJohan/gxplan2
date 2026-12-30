# VRX roadmap

<a name="vrx-implementation-roadmap"></a>

**A domain-independent theory of work compilation, with a domain-specific implementation optimized for rendering.**

[Architecture](docs/architecture.md#architectural-goal) · [Research](docs/research.md) ·
[Independent follow-ups](#independent-follow-ups) · [Verification](#implementation-and-verification-checklist) ·
[Completed work](TODO-DONE.md)

## Where to start

**Next — [Work model](#work-model).** Define what a program must preserve using
examples that need only operations, values and storage. Test those rules before
moving any renderer code.

Follow the table in order by default. The prerequisites show which experiments
can run independently.

| Work | When to start | Question |
|---|---|---|
| [Work model](#work-model) | Ready | What must every valid execution preserve? |
| [Reference execution](#reference-execution) | After work model | Can we enumerate the correct answers for small programs? |
| [Work equivalence](#work-equivalence) | After reference execution | Do VRX and the model agree on which operations can move or combine? |
| [Independent work compiler](#independent-work-compiler) | After work equivalence | Which algorithms can we build and test in standard C alone? |
| [Rendering specialization](#rendering-specialization) | After independent work compiler | Can VRX use those algorithms while preserving correctness and speed? |
| [Early draw grouping](#early-draw-grouping) | After work equivalence | Can we record shared state once and still verify every input? |
| [Graph contraction and incremental updates](#graph-contraction-and-incremental-updates) | After work equivalence | Which operations can stay together, and which groups can we update incrementally? |
| [GPU-bound frame scheduling](#gpu-bound-frame-scheduling) | Ready independently | Does counting shared prerequisites once reduce missed deadlines? |
| [GPU-generated commands](#gpu-generated-commands) | Ready independently on supported devices | Does selecting state on the GPU help within a view? |
| [Dynamic work expansion](#dynamic-work-expansion) | Deferred until hardware and tools support it | When do Work Graphs beat compute and indirect draws? |

For independent work, start with [Flecs extraction and revision costs](#flecs-extraction-and-revision-costs).
For renderer speed, follow the [performance priorities](#renderer-performance-priorities).
The [Radeon image discrepancy](#radeon-image-discrepancy) can be investigated separately.

Request work by name. Use the [ID lookup](#milestone-id-lookup) for older reports.
When evidence challenges this plan, [propose a revision](AGENTS.md#roadmap-critique).

## Work compiler

The [proposed package boundary](docs/architecture.md#proposed-work-compiler) puts the general compiler
in `vendor/work` and rendering in `vendor/vrx`, in the same repository. The name `work` is provisional.
Today even the [portable graph tests](vendor/vrx/tests/run.sh) compile renderer modules.
The new unit tests should run on a machine with just a standard C toolchain.

**Complete when** all five steps below are verified. The work package builds and tests in isolation,
VRX uses the verified algorithms, and the [applicable checks](#implementation-and-verification-checklist)
confirm equivalent rendering and measured costs. Record which algorithms remain specialized and why.

### Work model

- [ ] **Define a small program.** Specify operations, versioned reads and writes, regions, shared storage,
  required outputs, observable effects and explicit order. Distinguish possible writes from guaranteed
  initialization and dependencies that keep producers live from those that only constrain execution.
  Define what an observer can recover at each read.
- [ ] **Define legal transformations.** Treat reordering, grouping, splitting and storage reuse separately.
  State how to expand a group back into its original inputs. Separate semantic permissions from target
  limits and performance choices. Use the [overwrite example](docs/architecture.md#proposed-work-compiler)
  and a dead operation between two ordered effects as worked cases.

**Done when** each case specifies its live operations, legal and illegal executions, observations and
storage lifetimes without graphics vocabulary. Show what can go wrong when a rule is relaxed.

### Reference execution

Requires [Work model](#work-model).

- [ ] **Build the test reference.** In `vendor/work/tests/`, interpret small programs using ordinary
  values and arrays. Enumerate orders and batch cuts within documented size limits. Record valid traces
  and minimum legal batch counts. Derive answers independently of production scheduling, grouping and
  lifetime algorithms.
- [ ] **Test the reference itself.** Check hand-derived cases for cycles, unused producers, order through
  removed work, overlapping and disjoint regions, partial overwrites and split inputs. Permute declarations
  and worker assignments. Inject a wrong read, lost input and reversed effect with identical final bytes.

**Done when** a documented command runs the tests with only a standard C toolchain. The reference reproduces
the worked cases, detects every deliberate fault and reports a reproducible failing input on disagreement.

<a name="9b1-define-and-check-equivalence"></a>

### Work equivalence

Requires [Reference execution](#reference-execution). This step also serves
[Grouping and scheduling](#grouping-and-scheduling).

- [ ] **Map the rules before timing.** For each rendering phase, specify the
  [legal transformations](docs/research.md#ordering-and-grouping-laws). State what
  an observer must recover from each draw, including geometry, payload owner and offset, visible logical
  and local IDs, versions read, effects and boundaries.
- [ ] **Check both compiler modes.** Extend the [compiler](vendor/vrx/tests/compiler.c) and
  [graph](vendor/vrx/tests/graph.c) fixtures. Both VRX modes
  [share a scheduler](vendor/vrx/README.md#ordering-and-reference-execution). Compare their expanded
  results against the independent reference under contiguous, interleaved and shuffled worker assignments.
  Cover depth ties, strict UI, effects, device splits and an intervening overwrite. Require detection of a
  changed shader-visible ID, reordered effect and wrong version even when final bytes match. Run the
  comparison as a separate test target so the existing VRX package tests still run on their own.

**Done when** the current compiler and graph paths agree with the oracle on the bounded cases, both compile
modes are covered, deliberately invalid cases are detected and the minimum legal batch count is recorded per
case. Document missed optimizations separately from correctness failures.

### Independent work compiler

Requires [Work equivalence](#work-equivalence).

- [ ] **Build a standalone C package.** Give `vendor/work` its own contract, source, tests and Bake project.
  Keep the reference test-only. Verify a clean export builds and runs its unit tests without VRX headers,
  renderer objects, Flecs, SDL, Vulkan, shaders, a display or a GPU.
- [ ] **Extract proven algorithms.** Start with [dependency ordering and liveness](vendor/vrx/src/graph/graph.c).
  Check version coverage, grouping and lifetime analysis against the reference before sharing each algorithm.
  Keep target-specific permissions and representations in VRX. Preserve cycle diagnostics, deterministic
  tie-breaking and order through culled work.

**Done when** the package passes isolated builds and bounded comparisons, including illegal inputs.
Document the tested bounds and which algorithms are ready for VRX. Keep the existing renderer as the
control for integration.

### Rendering specialization

Requires [Independent work compiler](#independent-work-compiler).

- [ ] **Integrate in one direction.** VRX translates rendering rules and device limits into constraints
  on operations. Preserve typed T1 packets, allocation-free worker recording, specialized hot loops,
  T2 emission, independent validation and fence ownership. Remove superseded production logic as each path moves.
  Verify a clean VRX build with its declared dependency and update the
  [package build instructions](vendor/vrx/README.md#tests) and [dependency diagram](docs/architecture.md#repository-dependencies).
- [ ] **Compare with the pre-integration renderer.** Test explicit frames, fresh graphs and reused plans
  in both compile modes on SDL GPU and Vulkan. Check expanded work, IDs, images, buffers, effects,
  rejection, retry and retirement. Repeat [matched controls](#permanent-external-comparisons) in both
  orders. Report compilation and validation time, process CPU, allocations, retained bytes, GPU time,
  completed FPS and latency tails against unchanged-run variation.

**Done when** both packages pass their applicable checks and the comparison shows which algorithms VRX
can share at equivalent output and acceptable cost. Investigate repeatable regressions before adoption.
Keep a measured specialized implementation where sharing loses, tested against the same reference.

<a name="9b-research-algebraic-grouping-and-scheduling"></a>

## Grouping and scheduling

The [GPU-driven rendering controls](TODO-DONE.md#9-add-gpu-driven-rendering-incrementally)
are verified. In the [materials experiment](docs/research.md#what-early-grouping-saved),
recording common state once cut 10,000 packets to 256 at the same draw count.
That producer could renumber inputs. The open question is how much work we can
save while preserving each original selection. Keep the experiments separate
from production policy and public contracts.

**Complete when** [Work equivalence](#work-equivalence) and both studies below have reproducible results,
the [applicable checks](#implementation-and-verification-checklist) pass and a report recommends which
transformations to implement or defer. Give assumptions, counterexamples and measured costs for each
recommendation.

<a name="9b2-compare-early-grouping-and-compact-draw-records"></a>

### Early draw grouping

Requires [Work equivalence](#work-equivalence). This is the first
[renderer performance priority](#renderer-performance-priorities).

- [ ] **Compare recording strategies.** Extend the
  [producer grouping comparison](docs/benchmarks/external.md#grouping-before-recording) from 10k instances
  and 256 materials to varying material counts and input orders. Compare one packet per input,
  [consecutive runs](benchmarks/external/sdl.c), producer bins and a compact group that retains each input
  selection. Check the [worker merge law](docs/research.md#ordering-and-grouping-laws) against the oracle.
  Keep clustered asteroids, unique geometry and strict UI as controls.
- [ ] **Measure the full cost.** Hold the graph schedule fixed. Compare CPU packing, counting, scattering,
  recording, compilation, validation and retained bytes. Separate the existing benchmark's permission to
  renumber from cases that expose logical IDs. For promising candidates, repeat the
  [permanent comparisons](#permanent-external-comparisons) in both orders on both backends. Report T1
  bytes, emitted draws, uploads, GPU time, completed FPS and latency tails. Verify images, buffers, IDs,
  effects and rejection behavior outside timing.

**Done when** the report identifies where early grouping pays for its preparation, where ordinary recording
wins and which input guarantees each strategy requires. Recommend a production change only for repeatable frame
gains with equivalent results.

<a name="9b3-check-graph-contraction-and-incremental-updates"></a>

### Graph contraction and incremental updates

Requires [Work equivalence](#work-equivalence). The two studies can proceed independently of
[Early draw grouping](#early-draw-grouping).

- [ ] **Check which groups can stay together.** Reproduce the
  [quotient graph check](docs/research.md#contiguous-blocks-in-a-dependency-graph) with an independent
  enumeration of contiguous topological orders through five vertices. Compare a sparse edge implementation
  with the Boolean formulation. Test the [pass adjacency cases](#pass-adjacency) against the
  smallest-ready-ID schedule. Report feasible blocks, legal physical merges and any limitations from
  synchronization or longer lifetimes separately.
- [ ] **Check incremental membership and order.** Model per-view groups as materialized views for the
  [Flecs comparison](#flecs-extraction-and-revision-costs). Compare insertion, removal, material change and
  slot replacement with a full rebuild. Keep extraction and publication measurements independent of this
  study.

**Done when** each model agrees with its independent reference on the documented cases and the report
identifies which follow-ups justify a timed experiment. Keep graph representations and selection policies
experimental.

## GPU experiments

All three use the verified
[GPU-driven rendering controls](TODO-DONE.md#9-add-gpu-driven-rendering-incrementally).
The command and expansion studies can proceed independently of frame scheduling.

<a name="9a-evaluate-gpu-bound-temporal-scheduling"></a>

### GPU-bound frame scheduling

[Earlier frame budget tests](docs/benchmarks/temporal.md#decision) selected the same work with different cost
estimates. Test whether counting shared dependencies once improves delivery when optional jobs have different
costs. Keep selection experimental. The application declares priorities, deadlines, acceptable age,
invalidations and quality limits.

- [ ] **Establish the bottleneck.** Before testing selection, reuse the
  persistent GPU tables and visibility results in dynamic 1440p and 4K scenes with multiple shadow maps,
  reflections, secondary cameras and optional post-processing. Vary how many views share a producer. At
  fixed draw counts vary shader cost and show that device time and completed frame time respond together.
  Keep a CPU-limited comparison.
  [Populated visibility](docs/benchmarks/integrated-9-review.md#fresh-runs-and-recomputation) raised
  throughput while using more GPU time.
- [ ] **Fix the rendering strategy.** With scheduling disabled, compare the
  [strategies by workload](docs/benchmarks/integrated-9.md#selection-by-workload) first. Use resident
  stable data, compare 64-record pages for clustered changes and retain full repacking. Start with CPU
  instancing on a plan for sparse or known ranges, GPU single for populated repeated views, fixed for
  compatible mixed runs and counted for large sparse unique runs where enabled. Check latency tails against
  fixed. Keep the chosen producer, scan, table policy and consumer unchanged across scheduling policies.
  Start with frustum only. Charge any coverage proof, depth work and synchronization to the update. Count
  each shared prerequisite once.
- [ ] **Compare policies.** Replay identical bursts and sustained overload at 8.33 ms and 16.67 ms budgets on
  SDL GPU and native Vulkan. Keep multiple frames in flight without waiting for device idle each frame.
  Compare full updates, application intervals, round-robin and application priorities with VRX selection
  before recording. Isolate the effect of counting each shared prerequisite once by repeating the same
  policy with independent job costs. Record which decisions changed.
- [ ] **Verify each decision.** Preserve
  [required work and retirement](docs/benchmarks/temporal.md#required-work-and-retirement). Verify each
  selected frame against a full rebuild of the selected versions. Measure image error against full updates,
  per-reader age, update rates, skipped and deferred work, deadline misses and mandatory overruns. Exercise
  camera cuts, resize, failed updates and late completion with readers still in flight. Keep each view's
  candidate version, occluder inputs, generated records, command slots, both counts and both overflow flags
  from the same update. Invalidate stale coverage on disocclusion. Include a
  [full-to-empty transition](docs/benchmarks/visibility.md#observable-output-and-lifetime) in one view
  while another retains its previous result.
- [ ] **Measure delivery and overhead.** Repeat in both orders. Report completed frame budget misses, FPS,
  P50/P95/P99 latency, scheduler time, process CPU, GPU time and peak retained memory. Establish run-to-run
  variation with the unchanged GPU-driven controls and measure disabled overhead using the
  [permanent comparisons](#permanent-external-comparisons).

**Done when** the [shared checks](#implementation-and-verification-checklist) pass and matched GPU-bound runs
support an adoption or deferral decision. Adopt only if VRX repeatedly reduces budget misses or tail latency
against the best application policy at comparable update rates and equivalent quality and freshness, with
disabled overhead within measured noise. Otherwise keep selection with the application.

<a name="10-evaluate-gpu-generated-commands-and-dynamic-state-selection"></a>

### GPU-generated commands

Compare [Vulkan device-generated commands](docs/research.md#gpu-generated-work) with CPU-grouped indirect draws
where state changes **within a view** split otherwise profitable runs. The
[previous comparison](docs/benchmarks/integrated-9.md#separating-occupancy-from-capacity) changed state between
views that already required separate calls.

- [ ] **Check device support.** Inspect enabled features, execution set stages, input modes, token counts,
  stride, sequence and pipeline limits on the actual device. The
  [inventory](docs/benchmarks/integrated-9-review.md#hardware-inventory-for-follow-up) makes RTX the first
  graphics pipeline candidate. The tested RADV driver reported compute-only pipeline binding. Keep eligible
  fixed-pipeline geometry tests separate and report unsupported combinations.
- [ ] **Isolate state changes.** Establish fixed state on mixed and unique scenes. Start with fixed compatible
  runs and include
  [GPU-counted sparse unique runs](docs/benchmarks/integrated-9.md#final-compiler-confirmation) wherever
  supported. Match visible IDs, packed geometry, shaders, producer, scan, physical command density and
  compatible groups across each pair. Vary pipeline and geometry bindings independently at fixed visible
  work. Compare the best legal CPU grouping and identical executed work before changing packing, descriptor
  policy or mesh representation.
- [ ] **Verify execution.** Check empty/full/overflow sequences, preprocessing dependencies and scratch reuse
  in flight. Audit pipelines, ranges, shader IDs, order, effects and full images. Preserve both VRX paths.
- [ ] **Measure end-to-end costs.** Alternate both orders. Measure CPU grouping and replay, GPU generation,
  preprocessing and execution, synchronization, peak and retained bytes, completed FPS and latency tails.
  Repeat the [disabled controls](#draw-validation-and-packet-traversal) for changes to shared paths.

**Done when** matched repeats establish the incremental benefit or cost over the best supported grouped control
by state distribution. Adopt only repeatable completed-frame gains that preserve behavior and justify
preprocessing, storage and tail costs.

<a name="11-evaluate-gpu-work-graphs-and-dynamic-work-expansion"></a>

### Dynamic work expansion

**Deferred until a compatible device and toolchain are available.** Neither
[tested Vulkan driver](docs/benchmarks/integrated-9-review.md#hardware-inventory-for-follow-up) listed
`VK_AMDX_shader_enqueue`. Verify node compilation, device enablement and execution limits before timing
[GPU Work Graphs](docs/research.md#gpu-generated-work). Include
[GPU-generated commands](#gpu-generated-commands) where supported. Keep external dependencies, synchronization,
retirement and strict order outside unordered nodes.

- [ ] **Establish the baseline.** Compare expansion inside one operation with optimized compute and indirect
  visibility and LOD on the same device. Measure both
  [prefix scans](docs/benchmarks/integrated-9.md#prefix-scaling) at each relevant scale. Keep the faster
  supported producer and consumer, including single instancing, fixed runs or compact counted runs. The
  hierarchy won at 1,025 blocks on native RADV and had no consistent RTX crossover.
- [ ] **Match the expanded work.** Use identical scenes, cameras, rules and memory budgets with equivalent shaders. Start
  with simple frustum culling. Compare regular and irregular expansion at equal total child work, then vary
  fan-out independently of empty batches. Separate stable record and command compaction, tail
  initialization and synchronization from node execution. Report differences in expansion work before
  attributing gains to the execution model. Check IDs, LODs, counts, effects, images, empty and maximum
  expansion, overflow, backing retirement and later readers.
- [ ] **Measure costs.** Separate initialization from steady CPU submission, GPU time, latency, throughput,
  traffic, peak scratch, backing memory and observable occupancy.

**Done when** repeated equivalent runs in both orders justify adoption or deferral against the best same-device
compute and indirect baseline. Require completed-frame gains at acceptable tail and backing costs for adoption.
Keep compute and indirect execution. Record unsupported cases and leave unmeasured comparisons open.

## Independent follow-ups

Browse by topic — [Flecs](#flecs-extraction-and-revision-costs) · [Compiler and plans](#compiler-and-plans) ·
[Storage and uploads](#storage-and-uploads) · [Radeon images](#radeon-image-discrepancy) ·
[Conditional research](#conditional-research)

The [incremental Flecs example](TODO-DONE.md#incremental-flecs-example) and
[recording across windows](TODO-DONE.md#proposed-api-for-out-of-order-recording-across-windows)
are verified.

### Renderer performance priorities

Use the [permanent comparisons](#permanent-external-comparisons) against sequential bgfx.
This ranking applies to renderer performance. The frame scheduling study is independent.

| Rank | Work | Evidence for the priority |
|---|---|---|
| 1 | [Early draw grouping](#early-draw-grouping) | In the [10k resident materials test](docs/benchmarks/integrated-9.md#permanent-external-comparisons), grouping raised explicit Vulkan from 2,305 to 5,174 host FPS against 4,112 for sequential bgfx. Both VRX paths emitted 256 draws. |
| 2 | [Draw validation and packet traversal](#draw-validation-and-packet-traversal) | [10k unique Vulkan validation](docs/benchmarks/integrated-9.md#disabled-direct-paths) still took 9.4% longer than before persistent GPU tables. Preserve every rejection check. |
| 3 | [First-index addressing](#first-index-addressing) | [Using the first index](docs/benchmarks/backends.md#addressing-and-t2) cut 10k index binds to one and saved 104–106 µs in Vulkan replay. Asteroid frame costs varied. |
| 4 | [Per-frame graph compilation](#per-frame-graph-compilation) | [10k unique Vulkan compilation](docs/benchmarks/integrated-9.md#permanent-external-comparisons) took 304 µs explicit, 965 µs with a fresh graph and 879 µs with a reused plan. |
| 5 | [GPU time and upload placement](#gpu-time-and-upload-placement) | [Matching upload placement](docs/benchmarks/placement.md#native-vrx-and-bgfx) reversed the RTX GPU time gap against bgfx at extra CPU cost. |

### Flecs extraction and revision costs

Keep [persistent descriptions](vendor/vrx/README.md#persistent-render-descriptions) optional. Preserve the
[binding optimizations](docs/benchmarks/elements.md#binding) and group known opaque materials only where order
permits.

- [ ] **One current view.** Extend the [persistent description comparison](benchmarks/external/elements.py)
  to cover a full gather,
  [exact updates to the existing Flecs cache](benchmarks/flecs/src/Vrx.c) and the same updates with
  [immutable publication](benchmarks/external/elements.c). Replay all clustered and scattered rates at 100k
  slots on both backends. Hold the plan, allocator, grouping and draws fixed. Upload 8 MB in one region per
  frame.
- [ ] **Two retained readers.** Keep the old revision alive across replacement for both readers. Compare
  immutable publication with full snapshots at equal lifetimes. Preserve each reader's handles, asset
  definitions and transforms through its last use. In both workloads audit generations, exact changed runs,
  unchanged records, draw order and full images outside timing.
- [ ] **Attribute costs.** Separate tracking and extraction from directory and page copies, publication,
  retirement and changed-run traversal. Time per-view resolution separately from projection and packing.
  Using the [existing implementation](vendor/vrx/src/recording/elements.c), vary copy-on-write page size at
  fixed dirty destinations, then isolate batched handle lookup with identical generation and layout checks.
  Repeat in both orders without probes. Report process CPU, GPU time, completed FPS, latency tails and peak
  retained bytes by reader count.

**Done when** the report identifies which costs dominate at each change rate and reader count. Adopt an
optimization only if repeated frame gains justify CPU, memory and tail costs at equivalent outputs and
lifetimes. Keep full rebuilding available.

### Compiler and plans

<a name="direct-costs-after-9"></a>

#### Draw validation and packet traversal

- [ ] **Isolate validation.** Resolve the
  [10k unique and populated validation costs](docs/benchmarks/integrated-9.md#disabled-direct-paths).
  Include 10k mixed inputs with 2,001 emitted draws. Pair the full owner and logical-ID walk with the
  sealed host probe at fixed records, owners, physical calls, compilation and placement. Time
  [compiler packet traversal](docs/benchmarks/integrated-9.md#correcting-traversal) separately with 100k
  repeated inputs and four extra workers. Test a representation change only if all record, offset, lifetime
  and rejection guarantees survive and the gain repeats across layouts and completed frames. The operand
  experiment alone did not explain the regression.
- [ ] **Control for contention.** Keep the
  [one-worker 50k contention controls](docs/benchmarks/integrated-9.md#disabled-direct-paths) alongside the
  direct baseline. Separate driver replay, residency and independent simulation from validation. Include
  the 10k repeated latency control and both counter settings when revisiting packet traversal.

<a name="follow-up-from-8b"></a>

#### Per-frame graph compilation

- [ ] **Compare recording paths.** Isolate the
  [per-frame compilation gap](docs/benchmarks/integrated-9.md#permanent-external-comparisons) across
  explicit recording, fresh graphs and reused plans. Hold the producer fixed within each 10k unique,
  ordinary material and producer-binned material comparison. Separate one-time plan construction from
  per-frame binding, dependency checks, packet traversal and command emission. Confirm any savings in both
  run orders without probes at equal commands, images and buffers. Report completed FPS and P99 latency on
  both backends.
- [ ] **Check resident inputs.** Isolate the
  [remaining 10k resident loss](docs/benchmarks/elements.md#paired-results) against fresh recording.
  Measure the extra permission candidate, packet traversal and validation costs separately. Preserve
  whole-buffer proofs and exact restricted and sampled reads, including culled groups.
- [ ] **Investigate the small scene.** Isolate the
  [96-body scene throughput loss](docs/benchmarks/elements.md#compact-tails) with fresh recording and
  reused plans in both orders. Split slot acquisition, submission and waits from frame work. Check whether
  completed FPS still falls at equal GPU work with lower process CPU on both backends. Keep the 512-body
  and overlay controls.

<a name="shared-inputs-after-813"></a>

#### Shared instance inputs

- [ ] Investigate
  [shared-input losses against the bitmap baseline](docs/benchmarks/reuse.md#attribution-and-limits) with
  identical owner order and exact selections. Isolate packet traversal and validation locality, preserve
  mixed and split table checks and compare CPU cost, completed rates and capacity on both backends.

<a name="follow-up-from-821"></a>

#### Repeated array transforms

- [ ] Investigate the [100k repeated-matrix cost](docs/benchmarks/transforms.md#submission-cost) separately
  from pass merging. Compare storing one matrix per draw with storing runs of byte-identical matrices
  derived from ordered packets. Vary repetition through all-distinct transforms. Keep exact pre-unmap
  checks per draw, including inherited state and group boundaries. Measure allocation, validation,
  submission, retained bytes, process CPU and completed FPS on both backends against the
  [per-draw baseline](TODO-DONE.md#821-validate-array-transforms-before-pass-merging).

<a name="follow-up-from-822"></a>

#### Pass adjacency

With [adjacent pass merging](TODO-DONE.md#822-merge-compatible-render-passes) verified, test whether
[scheduling for pass adjacency](docs/research.md#scheduling-and-pass-merging) helps enough to justify a
different policy. Keep the experiment in benchmarks and the public ordering contract unchanged.

- [ ] **Compare orders.** With identical work IDs and inputs, compare the current order with a deterministic
  schedule that runs independent prerequisites of a load before its clear when legal. For example, generate
  arrows before drawing the scene. Run both schedules with merging off and on. Use both
  [Flecs roots](examples/flecs_render_graph/src/graph.c), the
  [already adjacent chain](vendor/vrx/tests/support/graph_images.h) and a
  [required intervening overwrite](vendor/vrx/tests/support/compute_images.h).
- [ ] **Verify each schedule.** Preserve live work, dependency reasons, strict order, draw identities and
  indexed boundaries under shuffled recording. Recompute lifetimes, copy boundaries, synchronization and
  merge decisions for each order. Check full images, buffer contents, effects and retirement on SDL GPU and
  Vulkan.
- [ ] **Measure the tradeoff.** Reverse run order and repeat. Report physical passes, emitted barriers where
  observable, peak live bytes, setup time, process CPU, GPU time, completed FPS and latency tails. Isolate
  the cost of reordering with merging off.

**Done when** the controls agree on outputs and effects and the report recommends pursuing or deferring a
policy change. Pursue it only if frame time or throughput repeatedly improves over the current order with
merging enabled and the gain justifies memory and tail costs.

<a name="readability-after-81"></a>

#### Graph roots and packet reads

- [ ] Name the scene and overlay root choices in the [Flecs example](examples/flecs_render_graph/src/graph.c)
  so the meaning of `show_arrows` is explicit at setup and selection. Repeat the
  [window and title checks](docs/benchmarks/dynamic-lists.md#window-and-title-checks) with both roots on
  one plan.
- [ ] Give [fresh expansion](vendor/vrx/src/recording/logical.c) and
  [plan validation](vendor/vrx/src/compiler/instantiate.c) one definition of each packet's reads. Preserve
  the separate scheduling paths,
  [command and table equivalence](docs/benchmarks/reuse.md#counting-builds-and-checking-execution) and
  [scratch bounds](docs/benchmarks/reuse.md#scratch-and-retained-capacity).

### Storage and uploads

<a name="follow-up-from-8d3"></a>

#### Compact plan storage

This is the first storage experiment. It can proceed independently of GPU-driven rendering.

- [ ] **Reuse attachments.** Compare the [current payload](docs/benchmarks/payloads.md#layout-and-retry) with a
  reused plan that uses its existing attachments and omits the inline color attachment from each joined
  operation. Keep fresh recording unchanged. Extend the
  [group sweep](docs/benchmarks/payloads.md#group-count-and-traversal) with real dispatches, multiple
  render groups and representative counts from the GPU-driven workloads. Include small fresh graphs after a
  peak. Require identical commands, images and buffers with no extra allocations. Adopt only if retained
  bytes fall and repeated frame gains justify any latency costs on both backends.
- [ ] **Check device-heavy plans.** Isolate the
  [device-heavy plan cost](docs/benchmarks/payloads.md#sensitivity-to-cpu-and-allocation) at 256 and 2,048
  copies and the [asteroid compile and latency changes](docs/benchmarks/payloads.md#paired-recording) at
  50k inputs. Measure binding, lowering and command emission separately from allocation placement,
  submission and waits. Pin CPUs and repeat both orders with unchanged controls under both default and
  fixed allocator settings. Recheck completed FPS and latency tails without stage probes at equivalent
  physical work and output.

<a name="follow-up-from-8d1"></a>

#### Array capacity after peak use

- [ ] Investigate [array capacity after a peak](docs/benchmarks/arrays.md#allocation-and-reuse). After 10,000
  draws, optimized fresh graphs and reused plans retained 1,368,040 B across eight arrays with 368 B
  occupied at two draws. Compare current reuse with releasing spare capacity after sustained low use. Vary
  the low-use interval and repeat the peak. Measure bytes by array, allocations, regrowth time and frame
  latency tails. Keep worker recording allocation-free and verify retry and output equivalence. Retain the
  current policy unless memory savings justify the cost of regrowth.

<a name="follow-up-from-83"></a>

#### Mixed upload recording

- [ ] Isolate the
  [optimized 16 MiB mixed upload recording slowdown](docs/benchmarks/transients.md#mixed-upload-timing)
  against `062eee9`. Alternate run order, repeat with fixed allocation alignment and separate memory writes
  from reservation and compilation time. Keep reference mode, explicit commands and transferred bytes equal
  across builds.

<a name="follow-up-from-84"></a>

#### Small writes and allocator placement

- [ ] Isolate the [remaining cost of individual small writes](docs/benchmarks/upload-budgets.md#small-writes).
  Compare the [Flecs graph baseline](TODO-DONE.md#7g-flecs-render-graph-example) and the current allocator
  with matched call sites, CPU affinity and code placement. Separate uncontended checks from failed
  exchanges, including the eight-worker mirrored five-byte result against the
  [transient storage baseline](TODO-DONE.md#83-transient-resource-ownership-and-pooling). Preserve
  independent requests, zero tails and coverage. Keep the 128-write blocks as the known-count control.
  Include the [reference interleaved slowdown](docs/benchmarks/runs.md#standard-cpu-controls). Match the
  allocator entry alignment and reverse the first binary under the same CPU placement. Compare reference
  and optimized recording at 8,192 writes. The
  [placement pairs](docs/benchmarks/integrated-9.md#packet-traversal-and-interleaved-writes) varied by
  allocation offset and code position. Separate allocator and caller placement at fixed staging offsets
  before changing either.

<a name="follow-up-from-7h4"></a>

### Radeon image discrepancy

The [Radeon discrepancy](docs/benchmarks/compact-asteroids.md#cross-device-projection) leaves the
[graph matrix shader](benchmarks/vrx/gpu/graph/scene.vert) unaffected.

- [ ] Rebuild the [compact shader](support/rendering/shaders/asteroids.vert) matrix from separately rounded
  projected columns. Match the final matrix-vector multiply, retain 16 B bodies and references and preserve
  draw order. [Regenerate and validate](support/rendering/README.md).
- [ ] Reproduce `33e85b4` on affected RADV. Require byte-identical same-device offscreen BGRA against the
  matrix control across [seven cases](docs/data/vrx-7h4/asteroids/paused.csv), both roots and modes, Vulkan
  on Radeon and RTX and SDL on RTX. Check [RTX windows](benchmarks/vrx/gpu/asteroids/run.sh) for resize,
  arrows, skips and slot reuse. Track [Radeon presentation](#radeon-presentation) separately.
- [ ] Repeat [paired matrix runs](docs/benchmarks/compact-asteroids.md#paired-frame-cost) on both RTX backends
  and roots at 96 and 512 bodies (3,848 and 20,488 compact bytes). Disable inspection. Alternate four
  rounds of 32 warm-ups and 3,001 frames. Separate CPU stages and tails, GPU intervals and completed FPS
  from image validation.

## Conditional research

<a name="8d5-and-8d6-conditional-container-experiments"></a>

### Scoped allocation and in-place heaps

Both experiments are [deferred](docs/benchmarks/refcount.md#decision). Keep storage helpers specific to
demonstrated needs and avoid adding a general-purpose container library.

- [ ] **Scoped allocation.** If profiling attributes significant time to these allocations, compare stable
  pages with individual allocations for
  [inherited fragments and roots](vendor/vrx/src/graph/dependencies.c) and separately for
  [copied plan declarations](vendor/vrx/src/compiler/execution.c). Keep graph-build and plan-revision
  lifetimes separate. Extend the [graph construction controls](docs/benchmarks/graph.md#scratch-ownership)
  with partial updates, many roots and retained readers. Require stable addresses, correct cleanup on
  failure and repeatable time savings that justify peak and retained bytes.
- [ ] **In-place heaps.** Deferred until another production workload needs a compatible heap.
  [The temporal experiment compares two requests directly](vendor/vrx/tests/support/temporal.h). If
  triggered, compare shared typed heap operations with the [ready queue](vendor/vrx/src/graph/graph.c) and
  [lifetime sweep](vendor/vrx/src/graph/lifetimes.c). Preserve smallest-ready-ID order, latest-reader
  intervals, tie breaks and scratch reuse. Require identical results, no extra allocations and no
  repeatable scheduling regression.

<a name="follow-up-from-7f2"></a>

### Cycle diagnostics for combined dependencies

- [ ] Before reconsidering
  [combined-pair insertion](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/pair.patch),
  add a rejection fixture with ordered edges B → A, C → A, A → B, A → C and a read by A of B's output. With
  declarations A, B, C, the [compute baseline](TODO-DONE.md#7e-compute-and-synchronization) reports A/B and
  insertion reports A/C. Require matching cycle diagnostics across the control and candidate, including
  public and compiler schedules.

<a name="follow-up-from-7d"></a>

### SDL buffer tracking

- [ ] Test [SDL buffer tracking](docs/benchmarks/scheduled-copies.md#scaling-and-sdl-tracking) at 100k and 1M
  unique draws through direct SDL and VRX. Change only per-command-buffer lookup against stock SDL. Match
  commands, bindings, placement, addresses, full images and retention. Audit separately, time both orders
  and report wall, process CPU, FPS and added memory before pursuing upstream changes. Keep stock SDL
  controls.

<a name="follow-ups-from-6k"></a>

### Native replay and presentation

#### First-index addressing

- [ ] Compare [first index in replay](docs/benchmarks/backends.md#addressing-and-t2) with current slice binding
  on 10k unique resident meshes. Derive the first index from the validated byte offset and index width.
  Keep T2, base vertex and shader-visible IDs unchanged. Verify addresses, bounds and images. Measure index
  binds, replay and completed FPS on both backends. Before enabling first index or changing the indexed
  draw, isolate the asteroid wall-time variation with fixed bins, alternating handles and widths, dynamic
  slices and both counter settings.

#### Radeon presentation

- [ ] Recheck [secondary GPU presentation](docs/benchmarks/native-execution.md#reproduction-and-limits) when a
  Radeon-driven display is available. Both backends passed offscreen and failed presentation on the NVIDIA
  desktop with forced RADV.

<a name="follow-ups-from-6l"></a>

### GPU time and upload placement

- [ ] Compare native VRX, sequential bgfx and direct Vulkan at
  [matched upload placement](docs/benchmarks/placement.md#gpu-gap-at-equal-placement) and with each default
  on RTX and Radeon. Vary shader cost at fixed draws to confirm GPU saturation. Separate copy and render
  intervals from CPU preparation and submission. Adopt a placement change only where repeated device
  savings improve completed FPS or latency tails at equivalent output. Report the extra CPU cost.
- [ ] Before selecting a native push-constant path, repeat the
  [binding controls](docs/benchmarks/placement.md#shader-binding-and-synchronization-controls) in VRX on
  both devices. Capture clocks and isolate the Radeon 50k-draw timestamp sensitivity before attributing
  changes to shaders or barriers.

## Permanent external comparisons

Run the
[five-path core, graph, threading and scaling controls](benchmarks/external/README.md#integrated-controls)
after replay, synchronization or strategy changes. Keep temporal scheduling off.
Use [both backends](docs/benchmarks/backends.md), [placement controls](docs/benchmarks/placement.md)
and direct Vulkan throughout. Match useful work to compute and indirect controls on the same device.

- For GPU-driven work, preserve the
  [single, fixed and counted cases](docs/benchmarks/runs.md#workloads-and-attribution). Keep individual and
  compact padded cases for isolating call grouping and count fetch.
- For visibility, compaction or command capacity changes, use the
  [CPU plan, scan and density controls](docs/benchmarks/integrated-9.md#reproducing-the-experiments).
- Report explicit VRX, frame-local graphs and reused plans separately against
  [bgfx sequential views](benchmarks/external/bgfx.c). Match physical work, images and upload bytes when
  isolating backend costs. When a strategy changes work or transfers, match logical inputs, images and effects
  and report the physical differences. Separate ordinary and producer-grouped inputs, cold compilation and
  steady execution.

## Performance and regression tracking

For each renderer milestone, update the relevant [benchmark report](docs/benchmarks.md) and link the raw snapshot under
the [retention policy](AGENTS.md#vrx-benchmark-retention). Compare matching workloads with both the preceding
milestone and the [original baseline](TODO-DONE.md#1-establish-correctness-and-performance-baselines). Document
changed measurement boundaries and missing data.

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

<a name="architecture-and-module-boundaries"></a>

Follow the [implemented pipeline](docs/architecture.md#current-recording-and-ordering)
and [target dependencies](docs/architecture.md#target-module-dependencies). Keep packets
in recording, dependencies and lifetimes in graph, physical plans and T2 in compiler,
allocation and retirement in resources, validation and execution in backend.

Use the [agent workflow](AGENTS.md#vrx-roadmap-workflow) and [verification scope](AGENTS.md#verification-scope)
to select applicable checks.

- **Model and reference.** Check the worked cases and run the independent tests as they become available.
- **Work package.** Verify its isolated standard C build and tests, its Bake project and agreement with
  the reference. These checks must run without a rendering SDK or GPU.
- **VRX integration.** Run affected VRX tests when adding renderer fixtures. For renderer milestone
  closure, including [Rendering specialization](#rendering-specialization) and
  [Grouping and scheduling](#grouping-and-scheduling), use the shared checks below.

### Shared renderer checks

- Update [contracts](vendor/vrx/README.md) and types first, then implementation, consumers, examples and tests.
  Verify [dependency direction](docs/architecture.md) and public-only includes for consumers. Remove obsolete
  files, contracts and build inputs.
- Keep [test commands](vendor/vrx/README.md#tests) and [benchmarks](benchmarks/README.md) current. Run the full
  warnings-as-errors suite with `bash vendor/vrx/tests/run.sh --gpu` including portable, graph, image and
  Vulkan lifetime checks. Run `--placement` on compatible devices.
- Run `bake rebuild` after public header changes, `bake rebuild -r`,
  [example rebuilds on both backends](examples/smoke.sh) via `bash examples/smoke.sh`, configured lint and type
  checks, and `bash benchmarks/run.sh --gpu` for CPU, images and timestamps.
- Complete the [performance comparison](#performance-and-regression-tracking) and link unresolved regressions
  before closure.

<a name="previous-milestone-ids"></a>

## Milestone ID lookup

Use names for active work. The IDs below connect the roadmap to [completed milestones](TODO-DONE.md)
and reports. They do not set the order of work.

| ID | Name |
|---|---|
| 12 | [Work compiler](#work-compiler) |
| 12.1 | [Work model](#work-model) |
| 12.2 | [Reference execution](#reference-execution) |
| 12.3 | [Independent work compiler](#independent-work-compiler) |
| 12.4 | [Rendering specialization](#rendering-specialization) |
| 9B | [Grouping and scheduling](#grouping-and-scheduling) |
| 9B.1 | [Work equivalence](#work-equivalence) |
| 9B.2 | [Early draw grouping](#early-draw-grouping) |
| 9B.3 | [Graph contraction and incremental updates](#graph-contraction-and-incremental-updates) |
| 9A | [GPU-bound frame scheduling](#gpu-bound-frame-scheduling) |
| 10 | [GPU-generated commands](#gpu-generated-commands) |
| 11 | [Dynamic work expansion](#dynamic-work-expansion) |
| 8D.5, 8D.6 | [Scoped allocation and in-place heaps](#scoped-allocation-and-in-place-heaps) |
