# VRX completed work

[Open tasks](TODO.md#where-to-start) · [Engineering findings](docs/engineering-findings.md) · [Current baseline](docs/benchmarks/baseline.md)

[Recording paths](#compare-recording-paths) · [First-index addressing](#first-index-addressing) · [API and compiler](#24-vrx-source-layout-and-apis) · [Recording and validation](#151-isolate-draw-validation) · [Command tests](#13-deterministic-command-tests) ·
[Work model](#12-work-compiler) · [GPU experiments](#104-measure-end-to-end-costs) · [GPU-driven rendering](#9-add-gpu-driven-rendering-incrementally) ·
[Windows and Flecs](#proposed-api-for-out-of-order-recording-across-windows) · [Storage and plans](#8d-consolidate-internal-data-structures) · [Render graph](#7i-readable-render-graph-api-and-flecs-example) ·
[Backends](#6l-gpu-execution-efficiency-and-upload-placement) · [CPU and GPU studies](#6-measure-cpu-optimizations-independently) · [Foundations](#5-separate-batching-allocation-planning-and-t2-emission)

For milestones through 24, each date links to the [full record at `6733fa9`](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md) with the original criteria, revisions,
checks and limitations. Offline, use `git show 6733fa9:TODO-DONE.md` and search for the heading.
For the earliest checklists, see `6c40f85:TODO.md` for 6 through 6G.4 and `6c40f85:TODO-DONE.md` for 1–5.
[Restore the archive](docs/benchmarks.md#restore-the-archive) to rerun historical tools.

## Compare recording paths

Verified 2027-01-02 from `028811a` against `6733fa9` for [per-frame graph compilation](TODO.md#per-frame-graph-compilation).
The [paired controls](benchmarks/external/README.md#recording-paths) held producers fixed across explicit
passes, fresh graphs and reused plans on SDL GPU and native Vulkan. Matched effective commands, graph work
IDs, strict images and device buffers for 10k unique, ordinary and binned materials, repeated inputs and
50k asteroids. Kept slice binding and full submission validation. Separated setup, resolution, dependencies,
binding, traversal and emission. Recorded [completed FPS and P99](docs/benchmarks/recording-paths.md)
in both orders with and without probes.

Reuse saved 33–89 µs of unprobed compilation on unique meshes in the checkout. Resolution and binding
remained substantial. One ordinary resident material control reversed the saving. The [23.4 losses](docs/benchmarks/recording-paths.md#locating-the-earlier-losses)
included preparation, submission and drain costs. Short tails and identical-binary variation limit attribution.
Keep reuse opt-in. [Samples](docs/data/recording-028811a/) cover one offscreen RTX 5080. No production change.

## First-index addressing

**Keep slice binding.** The private direct replay derives first index from the validated byte offset
and element width. [Indirect arguments](vendor/vrx/README.md#cpu-generated-indexed-indirect-draws)
and [indexed run offsets](vendor/vrx/README.md#compatible-indexed-runs) remain slice-relative.

### Measure replay and frame delivery

Verified 2027-01-02 at `a75f9ef` with the [paired runner](benchmarks/external/README.md#first-index-replay).
On the RTX 5080, SDL GPU and native Vulkan matched strict images, effective addresses, identical T2
and used staging bytes. Synchronization validation passed through slot reuse. The [80 timing pairs](docs/benchmarks/first-index.md)
covered both orders and draw counter settings. For 10k unique resident meshes, 10,000 index binds
fell to one and replay, wall and completed FPS improved in 16/16 pairs.

For 50k asteroids, first index improved replay in 32/32 fixed and dynamic pairs and FPS in 21/32.
Alternating handles or widths prevented reuse. With alternating widths, wall time rose in 11/16 pairs. Together with two
extra binds on mixed draws, these results leave general adoption inconclusive. The [samples](docs/data/first-index-a75f9ef/)
and [offline checks](docs/benchmarks/first-index.md#verify-the-samples) cover one offscreen device.
Mixed draws have command counts only. No production change.

### Verify addressing before timing

Verified 2027-01-02 for [first-index addressing](#first-index-addressing) from `495b038` with the
[private replay trial](vendor/vrx/src/rendering/backend/first_index.h). Each [command target](vendor/vrx/README.md#headless-command-checks)
passed 24 paired [cases](vendor/vrx/tests/addressing/draws.c) in each of the production, exchange and
selection builds. Both paths consumed identical T2 and staging bytes. Direct → indirect → direct
shared one nonzero slice. Every draw matched the
expected byte range and bounds, zero base vertex, vertex and instance IDs, records and indirect arguments
for 16-bit and 32-bit indices. Full validation rejected corrupt operands and mapped words before replay.

[Native index binds](vendor/vrx/README.md#index-addressing-at-replay) went from one to three for that
single T2 bind and from three to one for three direct slices. Ignoring the native offset in a temporary
build failed the mixed range check on both backends. Vulkan run fetches and all six archived command
reports matched. Production kept slice binding pending the [device comparison](#measure-replay-and-frame-delivery).

## 24 VRX source layout and APIs

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#24-vrx-source-layout-and-apis) ·
VRX ships one archive. Work still builds independently as C11. All 32 CPU smoke cases matched on outputs and memory. Short runs could not resolve throughput losses.

## 24.3 Simplify the public API

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#243-simplify-the-public-api) ·
At `6733fa9`, callers release plan frames separately from revisions and use explicit recording and submission roles. Both backends, examples and Flecs passed.

## 24.2 Name functions for the work they perform

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#242-name-functions-for-the-work-they-perform) ·
Renamed private functions and hooks by action. Work calls, projections and six headless reports matched the control. No timing study.

## 24.1 Organize sources by responsibility

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#241-organize-sources-by-responsibility) ·
Moved 78 files by responsibility while preserving the standalone Work build and both command targets.

## 23 Work graph compilation consolidation

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#23-work-graph-compilation-consolidation) ·
From `ea437e3` through `fb37504`, one Work driver took over graph state, projection, ordering, rollback and retry. Both callers retained their observable behavior.

## 23.4 Close the migration

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#234-close-the-migration) ·
Audited every caller and matched 19,441 calls, 994 projections and six headless reports. The sparse bridge live stage cost 16.57% more. Per-frame costs remain open.

## 23.3 Replace the renderer graph compiler

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#233-replace-the-renderer-graph-compiler) ·
At `fb37504`, inspection, frame compilation and plan setup use the Work driver. Rendering retains its constraints and command lowering.

## 23.2 Make portable Work use the complete driver

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#232-make-portable-work-use-the-complete-driver) ·
At `6f877ae`, portable compilation moved validation through retry into one driver. Small timing changes varied by run order.

## 23.1 Move graph state into Work

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#231-move-graph-state-into-work) ·
At `5c82eaf`, Work took ownership of adjacency and graph operations at both index widths. Checks covered failure, cycle witnesses, rollback and reuse.

## 22 Compiler architecture consolidation

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#22-compiler-architecture-consolidation) ·
Through `ae5a57d`, both compilers shared scheduling rules while preserving plans, reads, effects and commands. Graph ownership followed in 23.

### Separate analysis, selection and execution

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#separate-analysis-selection-and-execution) ·
Traced free and constrained choices in both compilers. Only the winning candidate publishes results. Each domain supplies its proofs and executor limits.

### Share equivalent decisions

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#share-equivalent-decisions) ·
Unified packet classification and traversal for trials and emission. Movement and capacity still require separate proofs.

### Move production batch scheduling into Work

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#move-production-batch-scheduling-into-work) ·
Work now decides fixed-order joins, splits and cuts for both compilers. Command reports matched. State-only and split renderer costs rose in CPU comparisons.

### Simplify comparisons

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#simplify-comparisons) ·
Shared fixtures replaced global state and duplicate policy paths. Each driver owns its workspace and releases plans explicitly. Code size grew.

### Separate contracts from research history

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#separate-contracts-from-research-history) ·
Separated current guarantees and runnable checks from research reports. Verified documentation, links and reproduction paths.

## 21 Choose algorithms from work properties

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#21-choose-algorithms-from-work-properties) ·
Private selection reached 6,667 batches on 10,000 free unit events. Mixed inputs can pay for both searches and still miss the optimum. Production policy stayed unchanged.

## 20 Architectural consolidation

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#20-architectural-consolidation) ·
Shared pair reduction and test setup where contracts agreed. Isolated C11 projections and both command logs matched byte for byte.

## 19 Scalable work scheduling

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#19-scalable-work-scheduling) ·
Stable class grouping reached the minimum in all 3,052 free unit cases. The result requires certified independence and equivalent batching rules.

## 18 Test Work scheduling on unordered draws

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#18-test-work-scheduling-on-unordered-draws) ·
One legal exchange saved a draw and binds in nine unordered cases across frame paths. Quadratic scoring limited the change to tests.

## 17 Include Work in VRX

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#17-include-work-in-vrx) ·
Combined two Bake projects into one VRX archive. Standalone Work and 990 graph and plan projections still matched.

## 16 Work compiler research

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#16-work-compiler-research) ·
Checked scheduling, binding costs and grouping against independent references and headless rendering. Timing and adoption were outside the study.

## 16.4 Verify the rendering specialization

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#164-verify-the-rendering-specialization) ·
Both native mappings preserved legal counts and splits, including a three-slice packet. Code size grew. The mappings stayed in tests.

## 16.3 Share grouping across data layouts

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#163-share-grouping-across-data-layouts) ·
One fixed-order prefix rule matched both layouts under equality classes, permitted cuts and a count limit.

## 16.2 Compare storage choices

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#162-compare-storage-choices) ·
Exhaustive witnesses separated gains from reordering and extra storage. The retained policy missed a two-batch solution at four locations.

## 16.1 Schedule with batch classes and capacity

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#161-schedule-with-batch-classes-and-capacity) ·
Retained one safe adjacent exchange with stable ties. Exhaustive checks established minimal partitions for each chosen order.

## 15.1 Isolate draw validation

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#151-isolate-draw-validation) ·
Full validation stayed in production. A private range proof cut the two-view walk by 70% but lost every unique and singleton mixed pair.

## 14.3 Isolate code placement

[2027-01-01](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#143-isolate-code-placement) ·
Varying code placement failed to isolate the Vulkan asteroid loss. Keep ordinary packets pending attribution.

## 14.2 Whole-frame recording choice

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#142-whole-frame-recording-choice) ·
Whole-frame selection improved preparation through compile in all 72 grouped pairs. Singleton costs, plan validation and disputed ordinary regressions blocked adoption.

## 14.1 Isolated compact recording

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#141-isolated-compact-recording) ·
Isolated compact packets improved grouped recording and compilation. Both command targets and device outputs matched. Inline asteroid validation cost more.

## 13 Deterministic command tests

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#13-deterministic-command-tests) ·
Both headless targets reproduced compiler decisions and caught injected faults. Device output and retirement checks remain separate.

## 13.2 Vulkan command recording

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#132-vulkan-command-recording) ·
Verified Vulkan dependencies, argument offsets and individual, fixed and counted calls. Coverage ends before queue submission.

## 13.1 Compiler command counts

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#131-compiler-command-counts) ·
Checked legal T2 orders, partitions and command bounds independently. The tests distinguish missed grouping from incorrect draws.

## 12 Work compiler

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#12-work-compiler) ·
At `cc82332`, the model, reference, equivalence checks, C11 compiler and renderer comparison passed. VRX imposes additional execution constraints.

## 12.4 Rendering specialization

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#124-rendering-specialization) ·
Matched 990 projections across graph paths, including dependencies and retry. External timing covered RTX only.

## 12.3 Independent work compiler

[2026-12-30](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#123-independent-work-compiler) ·
Independently built the C compiler and compared its schedules, storage and cuts with feasible answers. Storage search can be exponential.

## 12.2 Reference execution

[2026-12-30](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#122-reference-execution) ·
The interpreter matched 11 hand counts. Tests covered 1,364 layouts and rejected 25 trace faults. Search uses small programs and fixed bindings.

## 12.1 Work model

[2026-12-30](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#121-work-model) ·
Defined finite deterministic work in terms of reads, outputs, effects and ordering. The model separates liveness, safe storage and execution capabilities.

## 10.4 Measure end-to-end costs

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#104-measure-end-to-end-costs) ·
Verified cases only. Generated execution lost 28 RTX and 16 RADV comparisons. Four unresolved RTX cases keep [10.4 open](TODO.md#measure-end-to-end-costs).

## 10.3 Verify execution

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#103-verify-execution) ·
Matched 84 images, detected 12 reversals and checked 72 fenced reuses on a single queue. Execution checks were untimed.

## 10.2 Isolate state changes

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#102-isolate-state-changes) ·
Matched 64 RTX and 32 RADV pairs with state changes isolated. Only RTX exercised graphics pipeline selection.

## 10.1 Check device support

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#101-check-device-support) ·
Both devices accepted six fixed-pipeline layouts. RADV restricted pipeline and shader object binding to compute. This step checked capability only.

## 9A.2 Fix the rendering strategy

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#9a2-fix-the-rendering-strategy) ·
Fixed the strategy per workload on one RTX. Six views shared a generated command per frustum. Counted sparse draws gained throughput with unresolved P99.

## 9A.1 Establish the bottleneck

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#9a1-establish-the-bottleneck) ·
Both backends passed all 64 high-resolution pairs on one RTX. CPU controls separated device time from completion rate. Scheduling stayed off.

## 9B Grouping and scheduling

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#9b-grouping-and-scheduling) ·
Reproduced equivalence, grouping and contraction results. The disabled path increased ordinary plan cost. Production stayed unchanged.

## 9B.3 Graph contraction and incremental updates

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#9b3-graph-contraction-and-incremental-updates) ·
Three methods agreed on 54,253 partitions. Two incremental views matched 2,736 rebuilds. Pass adjacency and Flecs publication costs remain separate questions.

## 9B.2 Early draw grouping

[2026-12-31](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#9b2-early-draw-grouping) ·
Compact recording reduced T1 bytes at fixed draws on RTX. Unique geometry and strict UI favored ordinary packets. Plan regressions blocked adoption.

## 9B.1 Work equivalence

[2026-12-30](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#9b1-work-equivalence) ·
The bounded oracle accepted 150 legal streams and both modes rejected invalid cases. This checked command replay only.

## 9. Add GPU-driven rendering incrementally

[2026-12-30](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#9-add-gpu-driven-rendering-incrementally) ·
At `0a50051`, matched outputs supported explicit workload choices. Applications control visibility and grouping. SDL lacks device counts.

## 9.1 Persistent GPU tables and resident instance addressing

[2026-12-29](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#91-persistent-gpu-tables-and-resident-instance-addressing) ·
At `ff7a2b0`, resident selections matched repacking across slots and retries. Validation rejected stale occupants and binding swaps.

## 9.2 Incremental GPU table updates

[2026-12-29](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#92-incremental-gpu-table-updates) ·
At `23b318a`, verified per-destination updates and recovery. Clustered edits favored 64-record pages. Scattered changes favored repacking on RTX.

## 9.3 CPU-generated indirect draws

[2026-12-29](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#93-cpu-generated-indirect-draws) ·
At `76a9887`, both backends validated one uploaded or copied indexed argument per call through retry and retirement.

## 9.4 Compute visibility and argument generation

[2026-12-29](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#94-compute-visibility-and-argument-generation) ·
Through `b687378`, two views matched CPU references across empty, partial, full and overflowing frames with guarded reads.

## 9.5 Multi-draw indirect, GPU counts and occlusion

[2026-12-30](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#95-multi-draw-indirect-gpu-counts-and-occlusion) ·
Through `2ffd8f3`, verified fixed runs, supported device counts and conservative occlusion. GPU counts require native support.

## 9.6 Integrated verification and strategy selection

[2026-12-30](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#96-integrated-verification-and-strategy-selection) ·
At `0a50051`, matched five paths. Use instancing for populated repeated views, fixed runs for mixed work and supported counts for large sparse unique runs.

## Proposed API for out-of-order recording across windows

[2026-12-28](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#proposed-api-for-out-of-order-recording-across-windows) ·
One renderer shares resources across up to 16 windows. Target checks reject stale handles. Releasing a target can stall other views.

## Incremental Flecs example

[2026-12-27](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#incremental-flecs-example) ·
Incremental and full extraction preserved images through replacement, table moves and handle reuse on both RTX backends. Timing was outside scope.

### Flecs systems for the incremental example

[2026-12-27](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#flecs-systems-for-the-incremental-example) ·
Moved drawing into Flecs systems. Both RTX backends reproduced the original 70 windows and titles on repeat.

## 8D. Consolidate internal data structures

[2026-12-26](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#8d-consolidate-internal-data-structures) ·
Shared helpers preserved commands, outputs and retirement against `24470ed`. Kept the smaller joined payload. 8D.5 and 8D.6 remain conditional.

## 8D.4 Share atomic reference counting

[2026-12-26](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#8d4-share-atomic-reference-counting) ·
Checked shared atomic retention through saturation, cancellation and concurrent release. Each object was destroyed once.

## 8D.3 Evaluate one payload per joined operation

[2026-12-26](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#8d3-evaluate-one-payload-per-joined-operation) ·
Kept one payload per joined operation after checking commands, retries and memory. Some device-heavy and asteroid cases cost more.

## 8D.2 Unify graph join layout calculations

[2026-12-26](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#8d2-unify-graph-join-layout-calculations) ·
Shared checked layout calculations across graph paths. Overflow, relocation on retry and clearing after peak use passed with unchanged capacity rules.

## 8D.1 Share checked array growth and reservation

[2026-12-26](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#8d1-share-checked-array-growth-and-reservation) ·
Shared checked growth for 13 arrays. Overflow and failed reservations preserved data and counts for retry. Peak capacity stays retained.

## 8C. Evaluate temporal scheduling and frame budgets

[2026-12-26](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#8c-evaluate-temporal-scheduling-and-frame-budgets) ·
Scheduling met deadlines with bounded age and backlog on small targets. Burst gains reversed on SDL and sustained error exceeded application controls. Keep selection experimental.

### Retained view image checks

[2026-12-26](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#retained-view-image-checks) ·
Retained views matched full rebuilds through three slots, layout replacement and overlapping readers on RTX and Radeon.

## 8B. Persistent render descriptions and incremental ECS updates

[2026-12-26](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#8b-persistent-render-descriptions-and-incremental-ecs-updates) ·
Immutable revisions survived handle reuse, replacement and cancellation. Publication and view costs outweighed extraction savings at 10% changes. Persistence remains optional.

## 8. Optimize physical passes and transient memory

[2026-12-25](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#8-optimize-physical-passes-and-transient-memory) ·
Reused schedules, merged compatible passes and pooled storage while preserving live order, exports and in-flight lifetimes. Adjacency and small writes remain open.

## 8.5 Integrated verification

[2026-12-25](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#85-integrated-verification) ·
Both backends passed 60 debug cases and 472 timed windows at matched work. Timing covered one GPU and short tails.

## 8.4 Upload placement and staging budgets

[2026-12-25](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#84-upload-placement-and-staging-budgets) ·
Adaptive quotas avoided retries. Direct matrices helped fixed bins but raised RTX completion P99. Kept regular staging public.

## 8.3 Transient resource ownership and pooling

[2026-12-25](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#83-transient-resource-ownership-and-pooling) ·
Verified per-slot pooling and Vulkan image aliasing across lifetimes and exports. The mixed upload slowdown remained unexplained.

## 8.2 Physical render-pass optimization

[2026-12-25](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#82-physical-render-pass-optimization) ·
Merged compatible groups while preserving live schedules, lifetimes and independent validation of geometry and transforms.

## 8.2.2 Merge compatible render passes

[2026-12-25](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#822-merge-compatible-render-passes) ·
One clear and two compatible loads became one pass with one store. Copies, dispatches and independent clears kept passes separate.

## 8.2.1 Validate array transforms before pass merging

[2026-12-25](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#821-validate-array-transforms-before-pass-merging) ·
Fresh graphs and reused plans reject incorrect array transforms before unmap. Extra checks raised submission cost on RTX.

## 8.1 Execution plans and lifetime analysis

[2026-12-24](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#81-execution-plans-and-lifetime-analysis) ·
Compatible frames reuse schedules and lifetimes by root choice. Changes to required dependencies or sharing require a new definition.

## 8.1.3 Verify reuse and measure frame cost

[2026-12-24](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#813-verify-reuse-and-measure-frame-cost) ·
Nine compatible frames reused one dependency build. Repeated reads benefited on RTX while the 10k resident case lost throughput.

## 8.1.2 Populate dynamic draw lists

[2026-12-24](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#812-populate-dynamic-draw-lists) ·
Joined per-worker draw lists validate generations, coverage and sharing before culling. Empty lists preserve live clears and effects.

## 8.1.1 Compile a reusable plan

[2026-12-24](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#811-compile-a-reusable-plan) ·
Verified schedules per root set against fresh analysis, including 648 partial updates. This step covered plan metadata only.

## 7I. Readable render graph API and Flecs example

[2026-12-24](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7i-readable-render-graph-api-and-flecs-example) ·
Named selections and compiler counts simplified the Flecs example. Historical controls preserved command and table bytes.

### 7I.1 Publish graph counts from compilation

[2026-12-24](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7i1-publish-graph-counts-from-compilation) ·
The compiler published declared and scheduled counts. All 84 title comparisons preserved commands and upload bytes without a second graph build.

### 7I.2 Record each graph operation once

[2026-12-24](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7i2-record-each-graph-operation-once) ·
Workers record each operation once. Joining resolves forward references and versions. Frozen selections rejected substitutions before unmap.

### 7I.3 Verify the example and graph workloads

[2026-12-24](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7i3-verify-the-example-and-graph-workloads) ·
Both backends matched paused scenes and graph audits. Compact frames retained some compile and arena costs. Timing covered RTX only.

## 7H. Generic instance data and unified frame allocation

[2026-12-22](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7h-generic-instance-data-and-unified-frame-allocation) ·
At `33e85b4`, one allocator served four data kinds. Independent checks protected instance layouts and selections. Inline array matrices stayed.

## 7H.4 Compact asteroid data and integrated verification

[2026-12-22](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7h4-compact-asteroid-data-and-integrated-verification) ·
At `33e85b4`, both layouts passed 1,344 RTX attempts. Radeon Vulkan showed small color differences.

## 7H.3 Instance addressing and independent validation

[2026-12-22](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7h3-instance-addressing-and-independent-validation) ·
At `4a01bee`, frozen selections rejected record substitutions before unmap. A second check based on `80247d1` caught draws reading the wrong version across copies and dispatches. Ordered shared inputs lost throughput.

## 7H.2 Unified frame allocation and layout ownership

[2026-12-22](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7h2-unified-frame-allocation-and-layout-ownership) ·
Unified typed reservations through joins and culling. Invalid layouts failed. Small writes remained slower.

## 7H.1 Isolate the command validation regression

[2026-12-22](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7h1-isolate-the-command-validation-regression) ·
Draw checks and code placement contributed to unique resident validation costs. The audit exposed an index substitution fixed in 7H.3.

## 7G. Flecs render graph example

[2026-12-20](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7g-flecs-render-graph-example) ·
Paused images and graph inspection matched on both RTX backends. Inspection required a second schedule. Window checks used one display.

## 7. Add dependency-driven scheduling and the render graph

[2026-12-20](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7-add-dependency-driven-scheduling-and-the-render-graph) ·
Both backends executed live copies, compute and draws in dependency order on one queue. Explicit frames preserved caller sequencing.

## 7F. Integrated verification

[2026-12-20](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7f-integrated-verification) ·
Kept sorted public reasons and compact compiler publication after matching physical work. Timing covered one RTX system.

## 7F.2 Integrated execution

[2026-12-20](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7f2-integrated-execution) ·
All 364 audits passed. Compact live publication improved repeated reads while builder peak stayed unchanged.

## 7F.1 Graph construction and storage

[2026-12-20](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7f1-graph-construction-and-storage) ·
Repeated and unique graph tests exposed retained scratch after peaks and workload-dependent storage costs. Measurements covered CPU construction.

## 7E. Compute and synchronization

[2026-12-20](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7e-compute-and-synchronization) ·
Both backends preserved intermediate reads, writes and generated draw data in one queue. Cross-queue overlap was outside scope.

## 7D. Scheduled copies

[2026-12-20](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7d-scheduled-copies) ·
Scheduled transfers preserved untouched gaps and intermediate reads. Adjacent writes merged only when no reader intervened.

## 7C. Compiler integration

[2026-12-20](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7c-compiler-integration) ·
Joined versions and assigned phases from live schedules. Sealed retries and stale table rejection passed with unchanged explicit work counts.

## 7B. Dependencies and liveness

[2026-12-19](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7b-dependencies-and-liveness) ·
Checked range hazards, observable roots, culling, cycle diagnostics and deterministic order without consuming frame state.

## 7A. Logical work and resources

[2026-12-19](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#7a-logical-work-and-resources) ·
Verified stable identifiers, forward references, imports and subresource overlap. Submission checked records and coverage independently.

## 6L. GPU execution efficiency and upload placement

[2026-12-19](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6l-gpu-execution-efficiency-and-upload-placement) ·
Direct matrices with cached records helped fixed bins on RTX and Radeon. Kept cached coherent staging public. Small writes remained costly.

## 6K. Add a permanent native Vulkan backend

[2026-12-19](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6k-add-a-permanent-native-vulkan-backend) ·
SDL GPU and native Vulkan shared T2, validation and retirement rules. Both backends passed the integrated checks.

## 6K.4 Integrated comparison and regression coverage

[2026-12-19](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6k4-integrated-comparison-and-regression-coverage) ·
Both modes and index formats passed. First index helped unique geometry on RTX. Asteroid frame results varied.

## 6K.3 Native Vulkan execution

[2026-12-19](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6k3-native-vulkan-execution) ·
One-queue Vulkan matched 12 image readbacks and passed retry and retirement checks. Forced RADV passed offscreen only on this desktop.

## 6K.2 Shared renderer and backend contracts

[2026-12-19](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6k2-shared-renderer-and-backend-contracts) ·
All 53 binding summaries matched. Retained the encoding and zero vertex and instance offsets to preserve shader-visible IDs.

## 6K.1 Direct Vulkan reference

[2026-12-19](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6k1-direct-vulkan-reference) ·
The direct Vulkan control passed 501 readbacks. Device-local staging cut RTX asteroid GPU time at higher CPU cost.

## 6. Measure CPU optimizations independently

[2026-12-18](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6-measure-cpu-optimizations-independently) ·
Verified the 6A–6J controls, retained optimizations and costs. The two external comparison follow-ups closed in 6K.1.

## 6J. Renderer ownership and public API ergonomics

[2026-12-18](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6j-renderer-ownership-and-public-api-ergonomics) ·
Managed rendering took ownership of pipelines and copied bindings. Explicit and managed execution shared compilation and submission. Measurements covered one GPU.

## 6I. External renderer comparisons

[2026-12-18](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6i-external-renderer-comparisons) ·
At `b2c1d33`, 15,318 frames and 222 readbacks passed. Batching helped repeated work on RTX. Direct SDL led matched renderer CPU time.

## 6H. Flecs and VRX integration experiments

[2026-12-17](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6h-flecs-and-vrx-integration-experiments) ·
Verified extraction through one million particles. A shared worker pool improved frame rate at higher CPU cost in synthetic scenes.

## 6G. Real GPU performance and integration

[2026-12-17](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6g-real-gpu-performance-and-integration) ·
Compared CPU and GPU changes across physical work, submission, tails and memory. The controls informed Flecs and external comparisons.

### 6G.6. Integrated regression evaluation

[2026-12-17](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6g6-integrated-regression-evaluation) ·
Matched reference output and physical work. Retained local proofs and sealed planning. Repacking gains depended on device.

## 6G.5. Resource lifetime and memory stress

[2026-12-16](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6g5-resource-lifetime-and-memory-stress) ·
Over 60 generations, inline and delayed bytes matched. Cancellation released pins and 48 submissions retired safely.

## 6G.4. Mixed scenes and rendering policies

[2026-12-16](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6g4-mixed-scenes-and-rendering-policies) ·
At `7a0d4c5`, reference images and native binds agreed. Fixed bindings helped packed meshes. Draw offsets stayed zero.

## 6G.3. Scheduling, backend replay and application contention

[Records](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6g3-scheduling-backend-replay-and-application-contention) ·
Separate tests measured scheduling under contention and backend replay costs.

### 6G.3B. Parallel scheduling and Flecs simulation contention

[2026-12-16](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6g3b-parallel-scheduling-and-flecs-simulation-contention) ·
At `90840fa`, delayed and competing workloads supported the four-worker and 16,384-draw emission thresholds. Shared pools followed in 6H.

### 6G.3A. Backend replay and validation

[2026-12-16](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6g3a-backend-replay-and-validation) ·
At `7e6aafd`, direct SDL and VRX work matched. Most replay cost persisted in SDL. Per-command timers distorted validation.

## 6G.2. Upload strategies and staging budgets

[2026-12-16](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6g2-upload-strategies-and-staging-budgets) ·
At `16d7ae7`, verified residency, gaps and upload planning on both devices. Kept one span for sealed tables.

## 6G.1. GPU scaling and measurement boundaries

[2026-12-16](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6g1-gpu-scaling-and-measurement-boundaries) ·
At `90b54b3`, native work matched T2 across 8,080 frames. Replay dominated CPU time for 100k unique draws on RTX.

## 6F. Allocation planning and T2 emission

[2026-12-16](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6f-allocation-planning-and-t2-emission) ·
At `344ea8c`, bulk reservation and parallel emission preserved 32 streams. Large lists benefited at higher aggregate CPU cost.

## 6E. Parallel phase compilation

[2026-12-15](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6e-parallel-phase-compilation) ·
At `ffc3bcf`, eight workers roughly halved four-phase compile time with identical streams. High dispatch costs still favor inline execution.

## 6D. Gathering, sorting and opaque binning

[2026-12-15](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6d-gathering-sorting-and-opaque-binning) ·
At `08a0f20`, dense placement, stable radix sorting and state runs preserved 32 streams. Depth bands cost more in small scenes.

## 6C. Validation and recording efficiency

[2026-12-14](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6c-validation-and-recording-efficiency) ·
At `3985558`, typed recording and pre-sort validation preserved T2 streams and counts. The extra range stream gave no benefit.

## 6B. Upload allocation and fragmentation

[2026-12-14](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6b-upload-allocation-and-fragmentation) ·
At `8714fca`, direct placement reduced 8,192 interleaved writes to two copies. Gapped writes still needed 8,192 copies to preserve untouched bytes.

## 6A. Benchmark controls and hardware profiling

[2026-12-13](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#6a-benchmark-controls-and-hardware-profiling) ·
At `01f6112`, 7,676 paired trials matched counts and footprints. Host cache and DRAM counters were unavailable.

## 5. Separate batching, allocation planning and T2 emission

[2026-12-13](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#5-separate-batching-allocation-planning-and-t2-emission) ·
At `ab511f0`, verified phase plans and ordered allocation. Four-phase T2 fell from 110,700 to 29,100 bytes.

## 4. Separate recording, scheduling and phase ordering

[2026-12-13](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#4-separate-recording-scheduling-and-phase-ordering) ·
At `ce4fd9a`, explicit phases preserved required order under shuffled submission. Persistent workers exposed gathering and ordering costs.

## 3. Replace replicated uploads with destination-aware copies

[2026-12-13](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#3-replace-replicated-uploads-with-destination-aware-copies) ·
At `bbac609`, destination slices cut nonempty transfers to one third. Small writes used more CPU.

## 2. Establish resource identity, ownership and lifetimes

[2026-12-13](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#2-establish-resource-identity-ownership-and-lifetimes) ·
At `d7ba7bb`, generations and pins protected buffers through two outstanding fences and slot reuse. Larger descriptors cost CPU and memory.

## 1. Establish correctness and performance baselines

[2026-12-13](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/TODO-DONE.md#1-establish-correctness-and-performance-baselines) ·
At `9aa885e`, the oracle checked 22 CPU rows and 480,000 pixels matched. State-first sorting failed transparent and painter order, so explicit ranks defined the reference.
