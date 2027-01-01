# VRX roadmap

<a name="vrx-implementation-roadmap"></a>

**A domain-independent theory of work compilation, with a domain-specific implementation optimized for rendering.**

[Architecture](docs/architecture.md#architectural-goal) · [Research](docs/research.md) ·
[Independent follow-ups](#independent-follow-ups) · [Verification](#implementation-and-verification-checklist) ·
[Completed work](TODO-DONE.md)

## Where to start

**Next — [Compiler architecture consolidation](#compiler-architecture-consolidation) (22).**
Continue with **Separate contracts from research history**. Keep the
[verified Work checks](TODO-DONE.md#simplify-comparisons) reproducible
as the package documentation and comparison reports are separated.
Then begin [Work graph compilation consolidation](#work-graph-compilation-consolidation)
(23) with **Move graph state into Work**.

[First-index addressing](#first-index-addressing)
remains first for [renderer performance](#renderer-performance-priorities) requests.
A named request takes precedence.

<a name="choose-algorithms-from-work-properties"></a>

**Verified — [21 Choose algorithms from work properties](TODO-DONE.md#21-choose-algorithms-from-work-properties).**
[Private selection](docs/work-equivalence.md#orders-and-commands) reached three
draws on free A B C A where one exchange needed four. Strict order kept
four. Share the decision and merge on certified units. Keep packet
permissions, native costs and emission in VRX. No new caller hint.

<a name="architectural-consolidation"></a>

**Verified — [20 Architectural consolidation](TODO-DONE.md#20-architectural-consolidation).**
The [Work-only executable](docs/benchmarks/consolidation.md#source-and-linked-size)
excluded research scheduling and counters. This milestone retained one
exchange in Work, class grouping in tests and native batching in rendering.

<a name="scalable-work-scheduling"></a>

**Verified — [19 Scalable work scheduling](TODO-DONE.md#19-scalable-work-scheduling).**
[Stable class grouping](vendor/vrx/WORK.md#scaling-comparison) reached
6,667 batches in one unordered interval of 10,000 unit inputs.
[Selection](vendor/vrx/WORK.md#selection-comparison) retained that bound.
Production scheduling is unchanged.

<a name="test-work-scheduling-on-unordered-draws"></a>

**Verified — [18 Test Work scheduling on unordered draws](TODO-DONE.md#18-test-work-scheduling-on-unordered-draws).**
The [shared exchange search](docs/work-equivalence.md#work-scheduling-on-unordered-draws)
reached two draws in all nine unordered A B A cases. Keep the renderer
build private. Scoring rescans the entire interval for each trial.

<a name="work-compiler-research"></a>
<a name="choose-a-schedule-at-fixed-storage"></a>
<a name="schedule-with-batch-classes-and-capacity"></a>
<a name="compare-storage-choices"></a>
<a name="generalize-grouping-and-cost"></a>
<a name="share-grouping-across-data-layouts"></a>
<a name="check-transfer-to-rendering"></a>
<a name="verify-the-rendering-specialization"></a>

**Verified — [16 Work compiler research](TODO-DONE.md#16-work-compiler-research).**
The [fixed-order prefix](vendor/vrx/WORK.md#fixed-order-grouping) reproduced
[typed packet cuts](docs/work-equivalence.md#work-on-typed-packets) in
tests. [Milestone 22](#compiler-architecture-consolidation) moved
that rule into both production compilers. Rendering retains phase and reuse proofs.

## Compiler architecture consolidation

**Verified — [Separate analysis, selection and execution](TODO-DONE.md#separate-analysis-selection-and-execution).**
Against [renderer transfer](TODO-DONE.md#21-choose-algorithms-from-work-properties)
(21), [candidate evaluation](docs/benchmarks/scheduling-state.md) preserves
the starting order and keeps scores independent of test counters.

**Verified — [Share equivalent decisions](TODO-DONE.md#share-equivalent-decisions).**
The [native comparison and walk](docs/benchmarks/native-batches.md) keep
renderer cuts fixed and Work break owners movable. Production emission
and private trials share one traversal. The exchange patch is gone.

**Verified — [Move production batch scheduling into Work](TODO-DONE.md#move-production-batch-scheduling-into-work).**
[One scan](docs/benchmarks/work-batches.md) chooses joins and splits
for both production compilers and private trials. Rendering supplies
packet facts and emits ranges. The native cut loops and prefix patch
are gone. Keep the [bounded state-only follow-up](docs/benchmarks/work-batches.md#optimization-decisions)
for the next change to the shared scan.

**Verified — [Simplify comparisons](TODO-DONE.md#simplify-comparisons).**
[Work comparisons](docs/benchmarks/work-comparisons.md) share one check
for scheduling and fixed layouts. Cases own the answers and policy
observations. Every plan is freed before its declarations are reused.

**Work must own reusable scheduling algorithms inside VRX.**
When a decision follows from dependencies, legal cuts, classes, widths and
capacity, implement it once in [Work](vendor/vrx/src/work/). Rendering
establishes those facts from packets, resources and device limits, then
emits the chosen plan. Keep a decision local only where the semantics
differ. Show the smallest counterexample, such as the [different cut rules](docs/benchmarks/scheduling-state.md#order-and-cut-traces)
for fixed renderer intervals and movable Work break owners.

Major internal refactoring is expected. Redesign private types, layouts
and callers together. Preserve [one VRX library](docs/architecture.md#work-within-vrx),
independent C11 Work builds and public behavior. The first migration
preserves the current order. Experimental reordering stays private.

- [ ] **Separate contracts from research history.** Document the
  [retained checks](TODO-DONE.md#simplify-comparisons). Keep current guarantees
  and reproduction entry points in [Work](vendor/vrx/WORK.md) and
  [renderer](vendor/vrx/README.md) documentation. Link detailed comparisons
  from the [benchmark index](docs/benchmarks.md). Remove superseded
  experiments only after preserving unique controls, evidence and
  reproduction instructions. Check existing links and anchors.

**Done when** a before-and-after comparison identifies which decisions or
dependencies were removed and why each remaining specialization is needed.
Verify unchanged public plans, diagnostics, reads, lifetimes, outputs,
effects and command streams against matched controls. Preserve the private
selection results and [consumer isolation](docs/benchmarks/consolidation.md#source-and-linked-size).
Apply [verification by change](#verification-by-change) and [package checks](#package-checks).
Report source and linked sizes, work, allocations and peak scratch separately
for production and tests.

**Improve the shared algorithm in Work.** Extra traversals, allocations
and runtime dispatch are acceptable. Measure them against the
[native baseline](docs/benchmarks/native-batches.md#work-and-storage).
They do not block ownership or justify a second renderer implementation.
For added overhead, identify the dominant cost, consult the
[research guide](docs/research.md#sharing-an-algorithm-across-layouts)
and read relevant primary research. Cite the applicable results and
assumptions there. Optimize in Work and verify on the same inputs.
For remaining costs, record a bounded follow-up with a workload, metric
and stopping condition. Preserve correctness, failure handling and
resource limits.

Revisit a Bloom filter only if [definition lookups](vendor/vrx/src/work/compile.c)
show many expensive misses and an exact index is too costly. Verify
possible hits exactly.

## Work graph compilation consolidation

**Authoritative design — [One graph compiler in Work](docs/work-graph-compilation.md).**
Make rendering a consumer of the same private graph compiler as portable
Work. Use the design for implementation and review, including the required
deletions and each step's exit conditions.

Start after [Compiler architecture consolidation](#compiler-architecture-consolidation)
(22). Preserve its [shared scheduler](TODO-DONE.md#move-production-batch-scheduling-into-work)
and [independent comparisons](TODO-DONE.md#simplify-comparisons). Take the
first unverified step in order. Verify it before moving on.

- [ ] [Move graph state into Work](docs/work-graph-compilation.md#1-move-graph-state-into-work)
- [ ] [Make portable Work use the complete driver](docs/work-graph-compilation.md#2-make-portable-work-use-the-complete-driver)
- [ ] [Replace the renderer graph compiler](docs/work-graph-compilation.md#3-replace-the-renderer-graph-compiler)
- [ ] [Close the migration](docs/work-graph-compilation.md#4-close-the-migration)

**Done when** Work alone controls graph state, projection, ordering,
rollback and retry for both production callers. Verify the removal of both
independent drivers and preserve public behavior, renderer diagnostics,
command streams and isolated C11 builds. Apply the design's
[evidence and stopping rule](docs/work-graph-compilation.md#evidence-and-stopping-rule)
and [verification by change](#verification-by-change). Keep the
[per-frame performance study](#per-frame-graph-compilation) separate.

## Renderer performance priorities

Use this order for renderer performance requests. The following studies
remain independent of Work compiler research.

| Priority | Work | Decision |
|---|---|---|
| 1 | [First-index addressing](#first-index-addressing) | [First index](docs/benchmarks/backends.md#addressing-and-t2) cut 10k index binds to one and saved 104–106 µs in Vulkan replay. Asteroid frame costs varied. |
| 2 | [Per-frame graph compilation](#per-frame-graph-compilation) | [10k unique Vulkan compilation](docs/benchmarks/integrated-9.md#permanent-external-comparisons) took 304 µs explicit, 965 µs with a fresh graph and 879 µs with a reused plan. |
| 3 | [GPU time and upload placement](#gpu-time-and-upload-placement) | [Matching upload placement](docs/benchmarks/placement.md#native-vrx-and-bgfx) reversed the RTX GPU time gap against bgfx at extra CPU cost. |

[Compact recording adoption](#compact-recording-adoption),
[packet traversal](#check-compiler-packet-traversal), [GPU-generated commands](#gpu-generated-commands),
[frame scheduling](#gpu-bound-frame-scheduling) and [dynamic work expansion](#dynamic-work-expansion)
require their stated triggers before resuming. Keep ordinary packets, full
submission validation and grouped indirect draws in production.
[Flecs extraction and revision costs](#flecs-extraction-and-revision-costs) and
the [Radeon image discrepancy](#radeon-image-discrepancy) remain independent.

Request work by name. Use the [ID lookup](#milestone-id-lookup) for older reports.
When evidence challenges this plan, [propose a revision](AGENTS.md#roadmap-critique).

<a name="deterministic-command-tests"></a>
<a name="compiler-command-counts"></a>
<a name="vulkan-command-recording"></a>

**Verified — [13 Deterministic command tests](TODO-DONE.md#13-deterministic-command-tests).**
[Compiler command counts](TODO-DONE.md#131-compiler-command-counts) and
[Vulkan command recording](TODO-DONE.md#132-vulkan-command-recording)
check legality and command bounds separately. The [test guide](vendor/vrx/README.md#tests)
distinguishes GPU-free recording from real-device execution.

<a name="work-compiler"></a>
<a name="work-model"></a>
<a name="reference-execution"></a>
<a name="9b1-define-and-check-equivalence"></a>
<a name="work-equivalence"></a>
<a name="independent-work-compiler"></a>
<a name="rendering-specialization"></a>
<a name="follow-up-from-7f2"></a>
<a name="cycle-diagnostics-for-combined-dependencies"></a>

**Verified — [12 Work compiler](TODO-DONE.md#12-work-compiler).**
[Rendering specialization](TODO-DONE.md#124-rendering-specialization)
includes the combined dependency diagnostic from 7F.2.

<a name="9b-research-algebraic-grouping-and-scheduling"></a>
<a name="grouping-and-scheduling"></a>
<a name="9b2-compare-early-grouping-and-compact-draw-records"></a>
<a name="early-draw-grouping"></a>
<a name="9b3-check-graph-contraction-and-incremental-updates"></a>
<a name="graph-contraction-and-incremental-updates"></a>

**Verified — [9B Grouping and scheduling](TODO-DONE.md#9b-grouping-and-scheduling).**
[Work equivalence](TODO-DONE.md#9b1-work-equivalence),
[early draw grouping](TODO-DONE.md#9b2-early-draw-grouping) and
[graph contraction and incremental updates](TODO-DONE.md#9b3-graph-contraction-and-incremental-updates)
inform the [implementation decisions](docs/benchmarks/grouping-review.md#decisions).
[Pass adjacency](#pass-adjacency) and [Flecs costs](#flecs-extraction-and-revision-costs)
remain separate timing studies.

## GPU experiments

All three use the verified
[GPU-driven rendering controls](TODO-DONE.md#9-add-gpu-driven-rendering-incrementally).
The command and expansion studies can proceed independently of frame scheduling.

<a name="9a-evaluate-gpu-bound-temporal-scheduling"></a>

### GPU-bound frame scheduling

**Suspended.** Resume [admission](#check-whether-shared-costs-change-admission)
only with a new application trace where two optional requests share a producer
outside the required work. First replay the requests against cost bounds at
the existing budgets. Continue measuring only if a duplicate charge could
change the accepted requests. Keep the current trace as a negative control.
An idle RTX alone does not reopen this study.

[Earlier frame budget tests](docs/benchmarks/temporal.md#decision) selected the same work with different cost
estimates. Test whether counting shared dependencies once improves delivery when optional jobs have different
costs. Keep selection experimental. The application declares priorities, deadlines, acceptable age,
invalidations and quality limits.

**Verified — [9A.1 Establish the bottleneck](TODO-DONE.md#9a1-establish-the-bottleneck).**
The [paired controls](docs/benchmarks/bottleneck.md#results) establish GPU-bound
1440p and 4K rendering on RTX with scheduling off. Keep the CPU-limited control.
Changing from two to six readers also changes the frustum and submitted instance
count. Hold that choice fixed within each comparison.

**Verified — [9A.2 Fix the rendering strategy](TODO-DONE.md#9a2-fix-the-rendering-strategy).**
Keep resident materials, fully regenerated candidates and preceding-block sums.
Generate one command per frustum and reuse it across its readers on both backends.
Both scans passed the [bottleneck checks](docs/benchmarks/strategy.md#dynamic-frames). The
[other workloads](docs/benchmarks/strategy.md#selected-controls) have separate
controls. Only the six-view configurations qualified for admission testing.
Recheck the [bottleneck](docs/benchmarks/bottleneck.md#what-this-qualifies)
before using a new trace for GPU-bound policy comparisons.

<a name="check-whether-shared-costs-change-admission"></a>

- [ ] **Check whether shared costs change admission.** Keep the [six-view plan](benchmarks/vrx/gpu/bottleneck/plan.h)
  as the full-update control. It exports every view and roots every overflow flag. Identify which
  producers remain required with no optional updates. Declare legal optional requests, reader
  freshness and observable effects before measuring. Hold frusta, versions and rendering strategy
  fixed within each comparison. Measure or bound the marginal cost of a shared prerequisite
  separately from [aggregate pre-render time](docs/benchmarks/strategy.md#implications-for-scheduling).
  Replay identical requests and priorities at 8.33 ms and 16.67 ms on SDL GPU and native Vulkan.
  Vary only independent job costs versus charging each shared prerequisite once. Record the
  selected work, budget margins and sensitivity to unchanged-run variation. Report a repeatable
  changed choice, identical choices throughout, or insufficient precision for each case.
  A trace with identical choices cannot distinguish the estimates. Keep uncertain cases open.
  - **Suspended, 2026-12-31.** The [original replay](docs/benchmarks/admission.md#admission-results)
    reproduced all 288 pairs with no changed choice. Preserve the
    [68 stable cases](docs/data/vrx-9a/admission/decision.csv).
    The [display repeat](docs/benchmarks/admission.md#private-display-control)
    from `e2190cd` matched the `cc82332` controls. Both estimates kept
    only view 0. All four heavy SDL 4K margins at 8.33 ms remain
    [uncertain on both displays](docs/data/vrx-9a/display/decision.csv).
    Adding the [first optional view](docs/benchmarks/admission.md#unresolved-mandatory-cost)
    put the frame at least 2.20 ms over budget. The [first duplicate charge](docs/benchmarks/admission.md#pricing-one-additional-frustum)
    occurs at four views in the tight layout and never in the enclosing layout.
    Resolving the main-view margin alone cannot qualify policy timing.
    If a future decision requires those margins, repeat only those four
    cases with the desktop absent or served by another GPU. Verify the
    adapter and client activity before and during collection. Missing
    utilization readings cannot establish isolation.
    Keep [both orders and instrument controls](benchmarks/vrx/gpu/admission/display.md),
    including the separate two-stamp check. Report duration, completion
    spacing and host spacing separately. Require agreement on prefix
    and mandatory overrun across repeats and the [original bounds](benchmarks/vrx/gpu/admission/README.md#measurement-and-decision-rule).
    If gaps disappear, restore sharing and repeat before assigning cause.
- [ ] **Compare policies.** Start with a [repeatable change in admission](#check-whether-shared-costs-change-admission)
  before attributing delivery differences to shared costs. The [current trace](docs/benchmarks/admission.md#roadmap-decision)
  fails this prerequisite. Require an application trace with a genuinely optional producer shared
  by two admitted requests and a changed feasible choice beyond variation at a fixed budget.
  Retain identical-choice cases as controls.
  Hold the chosen rendering strategy fixed. Replay identical bursts and sustained
  overload at 8.33 ms and 16.67 ms budgets on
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
  P50/P95/P99 latency, scheduler time, process CPU, GPU time and peak retained memory. Pair each request
  with its own completion for latency claims. Report [completion gaps and slot retirement bounds](docs/benchmarks/strategy.md#implications-for-scheduling)
  separately and measure observation overhead. Establish run-to-run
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

<a name="check-device-support"></a>

**Verified — [10.1 Check device support](TODO-DONE.md#101-check-device-support).**
The [validated layouts](docs/benchmarks/generated.md#what-the-drivers-accepted)
qualify RTX for vertex and fragment pipeline selection. RADV execution
sets support compute only. Both drivers accepted fixed-pipeline geometry.

<a name="isolate-state-changes"></a>

**Verified — [10.2 Isolate state changes](TODO-DONE.md#102-isolate-state-changes).**
The [untimed controls](docs/benchmarks/generated-state.md#observable-selections)
matched 96 pairs and caught all 64 valid swaps. Keep fixed and GPU-counted
runs, identical maximal groups and the independent scene reference.
Of the two physical GPUs, only the RTX supports both graphics binding stages.

<a name="verify-execution"></a>

**Verified — [10.3 Verify execution](TODO-DONE.md#103-verify-execution).**
The [generated-only checks](docs/benchmarks/generated-execution.md)
verified both count axes and 84 images, detected 12 whole-group
reversals and checked 72 scratch reuses through the execution fence.
The 10.2 controls reproduced byte for byte. No cost or adoption result.

<a name="measure-end-to-end-costs"></a>

- [ ] **Measure end-to-end costs.** Compare direct Vulkan grouped indirect draws
  with generated state selection on the [10.2 workloads](docs/benchmarks/generated-state.md#matched-groups).
  Keep the fixed and supported counted cases, both views and the four state
  distributions where supported. Match group offsets and counts, including
  empty groups. Leave changes to partitioning or skipping groups for a
  separate question.
  - **Before timing**, audit each path against the scene, including per-group
    counts, tails, overflow, order, effects and images. [Identical images](docs/benchmarks/generated-execution.md#independent-counts)
    can hide different work. Time each path separately with its own required
    generation and synchronization. Exclude diagnostic overlap, host gates and
    readbacks. Keep scratch alive through execution.
  - **One comparison per supported case.** Fix the warm-up, sample count and
    decision rule before collection. Run four matched pairs, alternating
    which path runs first. Interleave four pairs of identical runs to measure
    variation. Record GPU clients and display use. Report CPU grouping and replay, GPU generation,
    preprocessing and execution, synchronization, peak and retained bytes,
    completed FPS and latency tails. Repeat the [disabled controls](#draw-validation-and-packet-traversal)
    for changes to shared paths.
  - **Stop after those pairs.** Report a gain or loss only if it repeats beyond
    unchanged variation in both orders. Record unsupported cases separately.
    If results conflict, fall within variation or lack valid controls, leave
    the affected comparison open with its evidence. Keep grouped execution.
    Resume only when a specific change to the workload or measurement can resolve it.
  - **10.4 deferred, 2026-12-31.** The [verified cases](TODO-DONE.md#104-measure-end-to-end-costs)
    showed 44 losses and no gains. The [four open RTX cases](docs/benchmarks/generated-costs.md#open-comparisons)
    are fixed 5 high and fixed 7 low with constant state, counted 7 low
    with geometry changes and counted 7 high with both changes. The
    [prescribed pairs](docs/data/vrx-10/costs/cases.csv) are exhausted.
    Keep grouped execution. If a decision depends on those cases, client
    isolation could test the observed generation and fence variation.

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

### Flecs extraction and revision costs

Keep [persistent descriptions](vendor/vrx/README.md#persistent-render-descriptions) optional. Preserve the
[binding optimizations](docs/benchmarks/elements.md#binding) and group known opaque materials only where order
permits.

- [ ] **One current view.** Extend the [persistent description comparison](benchmarks/external/elements.py)
  to cover a full gather,
  [exact updates to the existing Flecs cache](benchmarks/flecs/src/Vrx.c) and the same updates with
  [immutable publication](benchmarks/external/elements.c). Replay all clustered and scattered rates at 100k
  slots on both backends. Hold the plan, allocator, grouping and draws fixed. Upload 8 MB in one region per
  frame. Audit [view-only changes](docs/benchmarks/contraction.md#ordered-views-after-edits) outside timing.
  A changed slot list alone cannot certify visibility or depth order.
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

When revisiting graph publication, separate live sorting from sorting
and combining dependency pairs. [Public repeated reads](docs/benchmarks/specialization.md#separating-public-inspection-from-scheduling)
cost 1–1.5% more in 12.4 while the compact path was slightly faster.
Keep the [combined cycle diagnostic](docs/benchmarks/specialization.md#graph-projections)
and both projection controls when comparing insertion order.

#### Compact recording

<a name="whole-frame-recording-choice"></a>

[14.1 Isolated compact recording](TODO-DONE.md#141-isolated-compact-recording)
verified consecutive runs and stable material distribution.
[14.2 Whole-frame recording choice](TODO-DONE.md#142-whole-frame-recording-choice)
verified one representation per generation and measured both paths through
the same entry point. Production packets remain unchanged.

##### Compact recording adoption

**Deferred.** [14.3 Isolate code placement](TODO-DONE.md#143-isolate-code-placement)
matched the ordinary compile path's function entries for fresh Vulkan
asteroid bins. Both median ratios fell within identical-run ranges,
but the [rotated loss did not follow placement](docs/benchmarks/frame-recording.md#matched-entries-and-fixed-compilers).
Keep ordinary packets despite the [72/72 eligible gains](docs/benchmarks/frame-recording.md#fixed-physical-work).

Reopen only for a change that can separate selection from the ordinary
code it executes. For example, route both entry points to one unchanged
ordinary compiler object, verify loop bytes and offsets, and reproduce
the unforced regression alongside. Establish recovery before widening.

- [ ] **Before adoption**, repeat the five ordinary controls against
  `cc82332` without forced placement. Require recovery and repeatable material and asteroid gains
  in the [whole-frame comparison](docs/benchmarks/frame-recording.md#ordinary-packets-against-cc82332),
  including [plan validation, generation and tails](docs/benchmarks/frame-recording.md#instance-generation-and-submission-validation),
  before the [wider matrices](#permanent-external-comparisons). Keep current
  packets if ordinary paths regress beyond variation. Require the
  [shared checks](#shared-renderer-checks) at closure.

<a name="direct-costs-after-9"></a>

#### Draw validation and packet traversal

Keep ordinary packets and the full submission validator as controls.
Any representation change must preserve every record, offset, lifetime
and rejection guarantee. Require repeatable gains across layouts and
completed frames before adoption.

[15.1 Isolate draw validation](TODO-DONE.md#151-isolate-draw-validation)
reproduced both increases. Keep the current walk. The
[private range proof](docs/benchmarks/draw-validation.md#a-proof-per-input-fragment)
helped long selections but regressed on unique geometry and singleton
mixed inputs. For any future validation change, check both mixed
producers at 2,001 draws before measuring completed frames.

##### Check compiler packet traversal

**Conditional.** [9.6](docs/benchmarks/integrated-9.md#correcting-traversal)
already measured gather separately and ran both counter settings and the
10k control. The [fixed-stride gather](vendor/vrx/src/compiler/schedule.c)
is unchanged from `0a50051` through `cf79a7b`. Resume only for a change to
production packet layout or traversal, or a reproduced gather regression. A change
in submission validation alone does not trigger this comparison.

- [ ] Time [compiler packet traversal](docs/benchmarks/integrated-9.md#correcting-traversal)
  separately with 100k repeated inputs and four extra workers. Use the
  existing fixed-stride proof as the baseline. Retain the [mixed-worker
  arena checks](vendor/vrx/tests/arrays.c), 10k repeated latency control and both counter settings.
  Distinguish gather time from submission validation and completed frames.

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
  [already adjacent chain](vendor/vrx/tests/support/graph_images.h) and both
  [required intervening overwrites](vendor/vrx/tests/support/compute_images.h).
  The [later draw](docs/benchmarks/contraction.md#renderer-counterexamples) reads the new
  vertices in one case and waits for the matrix overwrite by explicit order in the other.
  Include the observable clear as a control where adjacency cannot save a pass.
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
  triggered, compare shared typed heap operations with the [ready queue](vendor/vrx/src/work/graph.h) and
  [lifetime sweep](vendor/vrx/src/graph/lifetimes.c). Preserve smallest-ready-ID order, latest-reader
  intervals, tie breaks and scratch reuse. Require identical results, no extra allocations and no
  repeatable scheduling regression.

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

The [10k resident case](docs/benchmarks/backends.md#addressing-and-t2)
already demonstrated fewer binds. The open question is whether changing
only replay preserves addressing and improves delivery on current workloads.

- [ ] Compare first index with slice binding on the same T2. Derive the
  first index from the validated byte offset and index width. Keep base
  vertex and shader-visible IDs unchanged. Check effective addresses,
  bounds and bind counts with the [command tests](#deterministic-command-tests)
  before timing. Verify images on both backends.
  Use 10k unique resident meshes as the positive control. Measure binds,
  replay and completed FPS on both backends. Before enabling first index
  or changing the indexed draw, isolate asteroid wall-time variation with
  fixed bins, alternating handles and widths, dynamic slices and both
  counter settings. Keep slice binding if the result is inconclusive.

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

For integration decisions and renderer milestone closure after replay,
synchronization or strategy changes, run the
[five-path core, graph, threading and scaling controls](benchmarks/external/README.md#integrated-controls)
with temporal scheduling off.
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

For targeted measurements, compare with the unchanged path. At renderer
milestone closure, compare matching workloads with both the preceding milestone
and the [original baseline](TODO-DONE.md#1-establish-correctness-and-performance-baselines).
Update the relevant [benchmark report](docs/benchmarks.md) and link raw snapshots
under the [retention policy](AGENTS.md#vrx-benchmark-retention). Document changed
measurement boundaries and missing data.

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

For Work, follow the [model](docs/work-model.md) and [module contract](vendor/vrx/WORK.md).
For rendering, follow the [implemented pipeline](docs/architecture.md#current-recording-and-ordering)
and [target dependencies](docs/architecture.md#target-module-dependencies). Keep packets
in recording, dependencies and lifetimes in graph, physical plans and T2 in compiler,
allocation and retirement in resources, validation and execution in backend.

Use the [agent workflow](AGENTS.md#vrx-roadmap-workflow) and [verification scope](AGENTS.md#verification-scope)
to select applicable checks.

### Verification by change

Before starting an experiment, name the decision, the evidence still
missing and what each outcome would change. Reuse matching evidence.
If every outcome leads to the same action, skip the experiment.
For new timings, fix the baseline, variable, output checks, sample limit
and decision rule first. Start with the affected stage. At the limit,
record any uncertainty and the specific change needed to resolve it.
Keep required correctness and closure checks in force.

For changes to compiler algorithms or their ownership, compare production
and test source sizes separately. Report changes in linked code size,
algorithmic complexity, allocations and peak scratch under matched inputs
and build flags. Use these costs to explain tradeoffs. Avoid line-count targets.

When replacing an internal interface, check all live callers, including
benchmarks and unit tests outside the library. Update stale callers and
run their affected checks. Remove obsolete tests or probes when their
unique coverage has been preserved. Update runners and links in the same
change. Keep [historical controls](AGENTS.md#vrx-benchmark-retention)
reproducible at their pinned revisions. A failing check alone is never
evidence that it is obsolete.

| What needs verification | Required evidence |
|---|---|
| Work theory or standalone compiler policy | Check the argument against worked examples and counterexamples. Compare plans, costs and rejections with the independent reference under matched constraints. Use [C11 package checks](#package-checks) without renderer SDKs, GPU execution or FPS thresholds. |
| Moving an existing scheduling rule into Work at unchanged behavior | Verify both production callers, the isolated Work build and both [headless targets](vendor/vrx/README.md#tests). Measure the affected stage and storage. No speedup or FPS threshold is required for the ownership change. |
| Correctness or retention of a known optimization | Run the affected deterministic tests. Check legality and command bounds separately. For changes affecting device execution, include the relevant untimed image, buffer, synchronization and lifetime checks. No FPS threshold. |
| A new renderer algorithm, representation or execution strategy | Add a targeted comparison against the unchanged path at equivalent output. Measure affected CPU stages, GPU intervals or memory with matched inputs and both orders. [Equal commands can hide CPU regressions](docs/benchmarks/grouping-review.md#disabled-regression). |
| Renderer strategy adoption or renderer milestone closure | Verify completed frames, latency tails, CPU, GPU and retained memory against matched controls. Use the [permanent comparisons](#permanent-external-comparisons) where applicable and complete the [shared renderer checks](#shared-renderer-checks) at closure. |

Keep explicit task criteria in force. Test-only work such as
[deterministic command tests](#deterministic-command-tests) closes on its
own checks when renderer behavior is unchanged. Record inconclusive timing
separately. A command count alone cannot establish a frame-time gain.

### Package checks

- **Model and reference.** Run the [independent C11 tests](vendor/vrx/WORK.md)
  against the [worked cases](docs/work-model.md#checks-for-an-independent-reference).
- **Work module.** Verify [isolated C11 compilation and reference agreement](vendor/vrx/WORK.md#build-and-test)
  without a rendering SDK or GPU. For library integration, also run
  `sh vendor/vrx/tests/archive.sh` with the SDK headers to build VRX and
  link a Work consumer against `libvrx.a` alone.
- **VRX integration.** Run affected VRX tests when adding renderer fixtures. Run
  `bash vendor/vrx/tests/run.sh --equivalence` for the [bounded comparison](docs/work-equivalence.md).
  For [Grouping and scheduling](TODO-DONE.md#9b-grouping-and-scheduling), also run
  `bash vendor/vrx/tests/run.sh --models` for the [plan and view checks](docs/work-equivalence.md#contiguity-and-view-edits).
  For renderer milestone closure, including [Rendering specialization](TODO-DONE.md#124-rendering-specialization) and
  [Grouping and scheduling](TODO-DONE.md#9b-grouping-and-scheduling), use the shared checks below.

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
| 23 | [Work graph compilation consolidation](#work-graph-compilation-consolidation) |
| 22 | [Compiler architecture consolidation](#compiler-architecture-consolidation) |
| 21 | [Choose algorithms from work properties](TODO-DONE.md#21-choose-algorithms-from-work-properties) |
| 20 | [Architectural consolidation](TODO-DONE.md#20-architectural-consolidation) |
| 19 | [Scalable work scheduling](TODO-DONE.md#19-scalable-work-scheduling) |
| 18 | [Test Work scheduling on unordered draws](TODO-DONE.md#18-test-work-scheduling-on-unordered-draws) |
| 17 | [Include Work in VRX](TODO-DONE.md#17-include-work-in-vrx) |
| 16 | [Work compiler research](TODO-DONE.md#16-work-compiler-research) |
| 16.1 | [Schedule with batch classes and capacity](TODO-DONE.md#161-schedule-with-batch-classes-and-capacity) |
| 16.2 | [Compare storage choices](TODO-DONE.md#162-compare-storage-choices) |
| 16.3 | [Share grouping across data layouts](TODO-DONE.md#163-share-grouping-across-data-layouts) |
| 16.4 | [Verify the rendering specialization](TODO-DONE.md#164-verify-the-rendering-specialization) |
| 15 | [Draw validation and packet traversal](#draw-validation-and-packet-traversal) |
| 15.1 | [Isolate draw validation](TODO-DONE.md#151-isolate-draw-validation) |
| 15.2 | [Check compiler packet traversal](#check-compiler-packet-traversal) |
| 14 | [Compact recording](#compact-recording) |
| 14.1 | [Isolated compact recording](TODO-DONE.md#141-isolated-compact-recording) |
| 14.2 | [Whole-frame recording choice](TODO-DONE.md#142-whole-frame-recording-choice) |
| 14.3 | [Isolate code placement](TODO-DONE.md#143-isolate-code-placement) |
| 13 | [Deterministic command tests](TODO-DONE.md#13-deterministic-command-tests) |
| 13.1 | [Compiler command counts](TODO-DONE.md#131-compiler-command-counts) |
| 13.2 | [Vulkan command recording](TODO-DONE.md#132-vulkan-command-recording) |
| 12 | [Work compiler](TODO-DONE.md#12-work-compiler) |
| 12.1 | [Work model](TODO-DONE.md#121-work-model) |
| 12.2 | [Reference execution](TODO-DONE.md#122-reference-execution) |
| 12.3 | [Independent work compiler](TODO-DONE.md#123-independent-work-compiler) |
| 12.4 | [Rendering specialization](TODO-DONE.md#124-rendering-specialization) |
| 9B | [Grouping and scheduling](TODO-DONE.md#9b-grouping-and-scheduling) |
| 9B.1 | [Work equivalence](TODO-DONE.md#9b1-work-equivalence) |
| 9B.2 | [Early draw grouping](TODO-DONE.md#9b2-early-draw-grouping) |
| 9B.3 | [Graph contraction and incremental updates](TODO-DONE.md#9b3-graph-contraction-and-incremental-updates) |
| 9A | [GPU-bound frame scheduling](#gpu-bound-frame-scheduling) |
| 9A.1 | [Establish the bottleneck](TODO-DONE.md#9a1-establish-the-bottleneck) |
| 9A.2 | [Fix the rendering strategy](TODO-DONE.md#9a2-fix-the-rendering-strategy) |
| 9A.3 | [Check whether shared costs change admission](#check-whether-shared-costs-change-admission) |
| 10 | [GPU-generated commands](#gpu-generated-commands) |
| 10.1 | [Check device support](TODO-DONE.md#101-check-device-support) |
| 10.2 | [Isolate state changes](TODO-DONE.md#102-isolate-state-changes) |
| 10.3 | [Verify execution](TODO-DONE.md#103-verify-execution) |
| 10.4 | [Measure end-to-end costs](#measure-end-to-end-costs) |
| 11 | [Dynamic work expansion](#dynamic-work-expansion) |
| 8D.5, 8D.6 | [Scoped allocation and in-place heaps](#scoped-allocation-and-in-place-heaps) |
