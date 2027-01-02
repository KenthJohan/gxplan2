# VRX engineering findings

Evidence through **[Compare recording paths](../TODO-DONE.md#compare-recording-paths)**,
reviewed 2027-01-02. The [renderer baseline](benchmarks/baseline.md) at
`6733fa9` starts the next performance comparisons. Its clocks do not isolate
the portable Work compiler. The [benchmark index](benchmarks.md) links the
comparisons and original controls. Use the [Work](../vendor/vrx/WORK.md)
and [renderer](../vendor/vrx/README.md) contracts for current behavior.
[Architecture](architecture.md#work-compiler) describes how both callers use
[one graph driver](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-closure.md#ownership-and-deletions).

Four RTX cost comparisons remain open in
**10.4 [Measure end-to-end costs](benchmarks/generated-costs.md)**.
Four mandatory margins remain open in
**9A.3 [Check whether shared costs change admission](benchmarks/admission.md)**
after the [private display control](benchmarks/admission.md#private-display-control).
The [roadmap](../TODO.md#where-to-start) tracks open decisions.
The [9.6 review](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9-review.md) covers the earlier
renderer at `0a50051`.

## What the compiler can safely optimize

**Keep recording, scheduling and replay separate.** Workers can record out of order. The compiler must establish legal order before optimizing state changes so that outputs and effects survive any recording order. Giving the renderer sole responsibility for submission and cancellation removed a pointer from each recording. On x86-64 this [saved 8 B per recording](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/public-api.md#source-and-linked-size) while linked renderer core text grew 64 B across the API change. A global sort cannot express all pass, phase and ordering constraints. The [compiler and validation references](research.md#compiler-contracts-and-validation) explain the model. [Reuse measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/reuse.md#paired-frame-cost) support keeping plan reuse opt-in because binding can cost more than rebuilding the schedule.

| Decision | Evidence and limits |
|---|---|
| Find live producers by version, then constrain storage reuse. | [Seven of ten groups survived](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph.md#graph-checks) 128 shuffled declarations. Two readers had to precede an overwrite. A disjoint reader could follow it. Follow data backwards and bridge [explicit order paths](work-model.md#a-dead-step-between-ordered-effects) through omitted groups. The [standalone comparisons](../vendor/vrx/WORK.md#compiler-verification) checked graph ancestry against all logical orders, including unsafe ones. Comparing only the chosen plan can conceal an extra ordering constraint. |
| Share one graph lifecycle on native indices. | [One VRX archive](architecture.md#work-within-vrx) keeps C11 Work independent of rendering. [All four entries](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-closure.md#ownership-and-deletions) preserved 19,441 calls, 994 projections and six command reports. Reduce renderer pairs only at publication. Folding a later read into an earlier order edge changes the [cycle witness](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#graph-projections) from A/B to A/C. Pairing results saved one allocation and 8 B per successful plan with unchanged scratch. Typed code still [costs space](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-closure.md#source-and-linked-size), including 1,920 B more renderer core text. |
| Measure the complete build alongside each traversal. | The [8,192-writer bridge](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-closure.md#cpu-comparison) keeps two writers. Live ordering and publication rose 16.57% (4.39 µs) against Milestone 22. Each sort resets all nodes. The clocks include code layout and cannot isolate its contribution. Combined stages rose 1.12%. Inspection and compact builds moved less than 0.2%. The [Step 3 increase](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/renderer-graph.md#cpu-cost) on 64 separate writers did not recur against the original control. [Paired RTX frames](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-closure.md#paired-completed-frames) moved at most 0.7% in median completed FPS per path. Fresh 10k repeated resident throughput still fell 3–10% on both backends across both orders. [Replaying those frames](benchmarks/recording-paths.md#locating-the-earlier-losses) put the change in mean compile time below 1 µs against 4–15 µs longer completion intervals. Preparation, fence waits and submission varied by order. Longer drains also raised asteroid P99 on SDL plans that bypass the graph driver. |
| Separate rollback from permission to choose a storage direction. | [Two writers](work-model.md#two-writers-sharing-one-location) admit two shared orders out of six. With a dead reader D of P and explicit D → Q, choosing Q first after culling is legal. Declaring Q → P creates a cycle before culling. The [driver](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-driver.md) recovered nested cell alternatives and staged dependencies only after acceptance, saving 24–216 B on 1,645 unsafe calls against Step 1. [Cumulatively](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-closure.md#traversals-and-heap) a separate step table and 16-arc initial block cost up to 320 B more temporary storage. Four-cell compilation rose 5.41%. [Cell search](../vendor/vrx/WORK.md#how-a-plan-is-chosen) remains exponential. [Fresh VRX and plan setup](work-equivalence.md#reusable-plans) require proven directions. Enabling cell search there would change admission. |
| Test the whole partition on a fixed live DAG. | [Exhaustive search](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contraction.md#three-independent-checks), sparse contraction and Boolean multiplication agreed on 34,571 feasible cases out of 54,253 through five vertices. Two disjoint edges can force opposite block orders even if each block alone can stay together. Include explicit paths through culled work and reader protection before contraction. Keep storage alternatives separate. |
| Keep research policy selection in tests. | A fixed choice at the public entry still [linked the class merge and counters](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/consolidation.md#source-and-linked-size). Clang inlined the merge. Check source-attributed instructions as well as symbols. Sharing compiler stages with the test driver cut optimized consumer text by 1,952–2,367 B on x86-64 at unchanged allocations and scratch. Test code grew while one enumeration per input replaced a 48 KiB control table. The [10,000-event allocation check](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/consolidation.md#work-and-storage) counted five positive requests and 20,004 zero-size calls in both builds. Count calls separately from requested bytes. |
| Keep one exchange for general Work inputs. | At fixed binding and executor, [154 of 2,145 inputs improved](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-scheduling.md#scheduling-comparison) and none regressed, counting permutations. Recheck lifetimes even when both steps are ready. Trials can revisit every pair of sources sharing a location. Three events with two breaks took two batches versus one globally. In the [private renderer comparison](work-equivalence.md#work-scheduling-on-unordered-draws), VRX supplied unordered intervals and exact native costs. B A A saved one draw and one vertex bind in all nine cases. The other 303 streams matched. Constant scratch still costs a quadratic scan on unit packets. |
| Select by a proven bound at fixed binding. | [Grouping alone](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-selection.md#scaling-comparison) improved just one of 2,145 original inputs. [Selection without hints](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-selection.md#selection-comparison) tied exchange on all of them and beat it on 604 of 3,052 free cases. One free interval of 10,000 unit events reached 6,667 batches versus 9,999 for exchange. From the first safe order, selection and scheduling took O(n log n) work and 160,000 extra bytes on x86-64. Existing declarations suffice for this objective. A class count cannot tell whether equal classes are adjacent. |
| Compare whole candidates from the same order. | In [mixed Work](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/scheduling-state.md#order-and-cut-traces), grouping saved one batch and moving a break owner saved two. With two free triples around a fixed owner, grouping won instead. VRX cuts stay fixed. Keeping candidates in merge scratch and reading trial positions removed trial writes to both orders without more heap. [At 10,000 events](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/scheduling-state.md#work-and-storage), exchange wrote two ranks instead of 39,998. Index tests remain and both searches can still run. Restore Work lifetimes once at emission, even if the last trial lost. |
| Share selection within a proven interval. | [Native A B C A](work-equivalence.md#selection-on-native-packets) took four draws in production and after one exchange. Stable grouping reached three in all nine free cases. Strict order required four. [Field controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/native-batches.md#boundaries-and-counterexamples) show that a state-only interval can span distinct classes. Compare bindings directly on admitted units. Keep permission, fixed cuts and capacity separate. The same Work scan prices trials and emits the winner through different sinks. |
| Keep native selection private. | On [1,024 free A B C A intervals](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-batches.md#batch-cpu-time) the selector took 64.7 µs versus production’s 18.4 µs after sorting. Certified grouping takes O(n log n) work and 32 B per packet of merge scratch. A split middle packet can still force quadratic exchange. Revisit adoption only with bounded search costs and matched frame results. |
| Compare exhaustive minima before spending storage on fewer batches. | At capacity two, [separating the writers](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-scheduling.md#storage-comparison) reduced the minimum from four batches to two. In partial replacement, reordering alone reached three batches at three locations. Two batches required a fourth location. Naming the update last left the policy at three batches on both budgets, hiding the gain. Count distinct live locations and exclude unsafe bindings. These bounds depend on the program and executor. |
| Share the longest fitting prefix at fixed order. | [Four layouts](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-scheduling.md#grouping-comparison) matched exact cuts, minima and rejections on 9,216 profiles. Both production compilers now use [one scan](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-batches.md#decision-traces). Keep wider spans intact at irregular gaps. On 4,096 operations with 17 records and every gap legal, reading consecutive gaps as runs cut prepared scoring from 109 to 43 µs against the previous portable compiler. Single records improved less. The workload shares a hot record array. Directional copies require different compatibility. |
| Specialize the reader and output together. | The [archived packet mapping](work-equivalence.md#work-on-typed-packets) preserved cuts but [cost 12.47 µs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-batches.md#optimization-decisions) for 4,096 state-only units versus 2.39 µs in the renderer. Work now keeps the cursor, specializes certified units and emits whole ranges. Final paired state cost rose 7% and split cost 2% with no additional heap. Renderer core text grew 832 B. Keep class proofs and byte charges local. Check code placement and generated calls before tuning the remaining state cost. |
| Check actual commands against all feasible answers. | An interval cut separates [sets of draws](work-equivalence.md#moving-interval-boundaries). Pinning it to the marked input admitted a false two-call minimum after sorting and forbade a valid join inside the interval. A [reversed effect or early equal-valued overwrite](work-equivalence.md#fault-controls-and-verification) can preserve exit bytes. Decode bindings, records, tags and cuts independently. Share declarations and exhaustive facts across policies, then release each plan before reusing its input. On [19,428 bounded cases](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-comparisons.md#work-and-storage), computing predecessors once cut order visits by 74% while retaining 16 faults per policy. The standalone reference grew with inlining. |
| Check command bounds separately from legality and speed. | At capacity two the [T2 comparison](work-equivalence.md#compiler-command-counts) caught extra splits, binds and uploads despite correct observations and matching counters. Five strict inputs took four optimized draws. Switching materials and back used four buffer binds. Switching pipelines and back used twelve. Derive bindings for each legal order and check the global draw minimum separately. The [expanded matrix](work-equivalence.md#orders-and-commands) found 36 optimized production misses and nine after exchange. [Ordinary plans](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping-review.md#disabled-regression) took 2.2–3.3% longer to compile at unchanged counts and bytes. |
| Check native calls at the consumer. | Across [312 production and 402 private streams](work-equivalence.md#vulkan-command-recording), two storage bindings shared one Vulkan set and sampler-free materials needed no native bind. Duplicating a vertex bind preserved the draw. Losing the dependency between a reader and an equal-valued overwrite preserved the arguments. Check overlapping ranges and barrier scopes before counting calls. One three-slot T2 run recorded three individual calls or one fixed or counted call, even at device width eight. Only [device execution](../vendor/vrx/tests/support/visibility_images.h) can check the generated counts and pixels. |
| Charge ordering and draw reduction separately. | [Both modes](work-equivalence.md#batch-counts) kept A B A at equal pipeline and material. UI needed three calls. Unordered A A B needed two at capacity two. At capacity one, [mesh ordering](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping-review.md#order-and-capacity) saved 3,333 binding pairs across 10k disjoint triangles at fixed T1 and calls. Both backends gained host FPS including dense key preparation. Vulkan median P99 rose. Cheap keys and unordered intervals limit this result. |
| Match simultaneous writes by declaration and result. | Reversing two disjoint writes in the [regions case](../vendor/vrx/WORK.md#verification) preserved both orders and six partitions. A positional comparison rejected the same definitions. Keep [record, read and event order](work-model.md#observations-and-correctness) observable even when the final values agree. |
| Keep logical identities distinct when sharing physical storage. | A [culled vertex bind](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/transients.md#lifetime-and-output-checks) followed by the correct one passed the draw comparison. Validate backing at every frozen binding. Round live intervals to physical pass boundaries and keep exports live through exit, even after their last internal consumer. |
| Keep reservations authoritative. | [Logical coverage](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/logical.md#declaration-and-placement-checks) survived all eight placements on both devices, even with no native storage copies. Propagate only uncovered bytes to predecessors. On [one central patch](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#coverage-storage-and-lifetime), a four-word cell plan was smaller. With 1,024 words VRX retained 1,204 B for declarations and range analysis versus 123,320 B for the more detailed cell plan. Reconsider for fragmented access only with matched source and last-use checks. [Two adjacent updates](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/scheduled-copies.md#scheduled-execution-checks) merged unless an intervening draw needed the old value. |
| Preserve operation order, group identity and input boundaries. | A [compute dispatch](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compute.md#scheduled-execution-checks) observed 20 and 3 between writes that left 20 and 30 with zero render passes. [Exchanging draws across an overwrite](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/instance-addressing.md#group-verification) changed 312 pixels despite valid addresses, IDs, draw counts and final bytes. Compare effective geometry against [frozen draw selections](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/dynamic-lists.md#selection-and-memory-cost) before unmap. This caught valid vertex offset exchanges across copies and dispatches at 56 B per emitted graph draw on x86-64. Check fully consumed indexed inputs at every [logical boundary](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/passes.md#physical-boundaries-and-rejection), including markers inside a physical pass. |
| Check the effective matrix at every graph array draw. | [Swapping pushes](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/dynamic-lists.md#array-transform-validation) changed 624 pixels despite identical final vertex bytes. [Independent snapshots](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/transforms.md#rejection-and-retry) catch swaps and stale inherited values before unmap on both backends. They cost 64 B per array draw. At 100k draws sharing one matrix on RTX, [submit P50 rose 1.79–2.23 ns per draw](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/transforms.md#submission-cost) and completed FPS fell in all 32 pairs. One-draw throughput varied. Merging can carry a correct matrix across groups. Preserve exact checks when assessing storage for repeated values. |
| Tie lifetime to completion and publication to successful execution. | [Pins](architecture.md#current-buffer-lifecycle) outlive release and sealed retries. A [graph acquisition skip](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compute.md#submission-outcomes) fenced an empty submission and skipped independent effects. [Explicit window passes](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/windows.md#order-and-lifetime) can skip one unavailable target while others execute. Bind the destination on the pass, validate its draw boundary and track stores per target. Releasing a window drains shared work, which can briefly stall other views. On [Vulkan](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/native-execution.md#output-and-lifetime-checks) render fences protect slot resources. Presentation semaphore reuse waits for image reacquisition. |

## Which optimizations earned their place

**Pool compatible transient resources within a frame slot.** Across nine
[variable-size frames](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/transients.md#capacity), five buffer
outputs and two color outputs matched independent allocation on SDL GPU
and Vulkan. Peak retained capacity across three slots fell from 157,128
to 107,400 B at the same 34,072 B peak live demand. A fence limits reuse
between frames. Larger buffers retain their tails as sizes fall. An alias
on Vulkan still needs a new image and view. In the [four-draw RTX case](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integration-8.md#cost-of-each-choice),
pooling halved retained payload to 49,224 B. Even when culling left
identical capacity, reusing objects cut Vulkan process CPU from 251 to
9.6 µs per frame. Measure driver costs separately from payload.

**Merge adjacent stored color loads at fixed order.** A clear and two
compatible loads [became one pass](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/passes.md#pass-counts-and-traffic)
while each logical group kept its own ordering and validation boundary.
In [two RTX sweeps](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/passes.md#repeat-and-limits), three draws
gained 23% / 25% completed FPS on SDL / Vulkan. Only about 0.1 µs of the
2–4 µs submit saving came from validation. With 768 inputs the optimized
gain fell to 3–4%, and unbatched reference gains were below 1% with
variable tails. With [copies, transient reuse and one observable group](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integration-8.md#work-and-storage),
four groups became two passes and device P50 fell 24% / 28%. Attachment
counts alone cannot establish memory traffic. Keep copies, dispatches
and observable groups separate. When an effect's target retires before
readback, [query the draw directly](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#observable-draw).
All 720 deliberate omissions on two GPUs preserved passes, copies and
images but lost every sample.

**Publish only what the consumer uses.** Public inspection needs sorted pairs,
reasons and lifetime intervals. Frame-local compilation needs only live
indices and copy cuts. [Reusable plans](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/plans.md#plan-and-lifetime-checks)
retain both representations per root choice. For [100k reads
of one dispatch output](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/execution.md#publication-and-frame-cost),
compact publication lowered completed frame time from 18.19 to 14.47 ms on
SDL and 17.76 to 14.43 ms on Vulkan on RTX. Builder scratch still peaked at
28.2 MB. [Combining reasons at insertion](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph.md#graph-construction-and-storage)
halved CPU construction time for repeated reads but cost 256 KiB and time
for 16,384 unique pairs. Split fields penalized chains. Saving key differences
helped ordering without consistent frame gains. Require equivalent diagnostics
before revisiting representation.

**Keep reservation separate from publication.** At frame boundaries
the [13 independent arrays](vrx-storage.md#array-reservations) can share
checked growth while their owners commit live counts and handle rollback.
Changing the phase count before reserving its end offset left a failed
gather describing more offsets than it owned. [Failure injection and
peak reuse](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/arrays.md#failure-and-retry) verified retry without
discarding earlier capacity. After 10k mixed draws an optimized plan
used 368 B of the measured arrays at two draws but retained 1,368,040 B.
The [paired comparisons](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/arrays.md#final-comparison) found no
repeatable frame regression beyond control variation on RTX.

For [graph joins](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/joins.md#allocation-and-scratch), calculate
aligned offsets before growth and bind views only after it succeeds.
The same plan scratch holds alias indices and then operands. With one
copy and 128 versions, sorting needed 1,024 B against 144 B for operands.
With [one payload per declaration](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/payloads.md#allocation-and-retention),
returning to two versions used 632 B of a retained 15,624 B block.
Binding remained allocation-free. The recording owns the block.
GPU retirement stays with resources.

**Keep reference counting separate from publication.** A reader must
already have a live owner before acquiring an immutable revision.
Only the last releaser destroys it. With [two readers and 100k slots](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/refcount.md#allocation-and-retention),
retaining both readers and their plan selections allocated nothing.
Replacing one material held another 28,104 B until both readers finished.
The directory and the detached page account for the entire increase.
This measures requested CPU storage for one replacement. GPU bindings
still need pins and fence retirement.

**Use the declared kind and index to select a joined payload.**
The [group sweep](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/payloads.md#group-count-and-traversal)
saved 8 B per join plus 88 B per declared group on x86-64, even
when all work was culled. At 256 copies the wider device stride cost
0.03–0.04 ns per warm read. The plan retained 22,536 B less after
returning to one copy. [Completed frame costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/payloads.md#sensitivity-to-cpu-and-allocation)
varied with workload and run settings on RTX. Recheck device-heavy
plans at representative counts before trading storage for a denser
device traversal.

**Validate in arena order, then order within legal intervals.**
[Sorted pointer traversal](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/validation.md#milestone-6c-validation-and-recording-efficiency)
roughly doubled validation cost. [Direct placement for dense sequences and
stable radix for sparse ones](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/ordering.md#milestone-6d-gathering-sorting-and-opaque-binning)
preserve uniqueness checks. Local compatibility proofs [saved 218–430 µs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated.md#local-compatibility-and-bindings)
in seven mixed scenes. Prefer state order where legal. At 3200 × 2400
[depth bands](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/policies.md#depth-bands-and-fragment-cost) cut
expensive shading from eight passing layers to two with clustered materials.
Cycling materials kept eight layers and raised draws from eight to 64.

**Plan emission once per frame and assign disjoint outputs.** Reserve generated tables together.
Keep [parallel emission](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/emission.md#milestone-6f-allocation-planning-and-t2-emission)
at four or more workers and 16,384 planned draws. Earlier dispatch by bytes
or sampler changes raised aggregate CPU and sometimes tails. A fast pool
[paid for three dispatches](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contention.md#dispatch-latency-and-imbalance)
at 16,384 packets under contention. Adding 20 µs per launch erased the
median gain. Keep inline execution available.

**Resolve instance owners by checked ID.** Keep byte offsets and validate
alignment from the reservation origin even on cache hits. With [10k permuted
arrays feeding one RTX draw](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/instance-addressing.md#lookup-choice),
binary search and probing the next owner reached about 520 and 550 FPS.
Checked IDs reached about 1,850 before independent checks and 1,800 with
them. The [matched repeat](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/reuse.md#attribution-and-limits)
still lost 10–19% against the 7H.1 bitmap. Selection capacity checks took
about 0.02 µs warm. Walking 10k packets took 10–11 µs for owners and
14 µs for exact selections. Owner locality also affected packet and
submission validation. Preserve exact checks across splits. Track
[unused capacity](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/reuse.md#large-and-mixed-frames) separately
when one indexed draw shares a frame with many arrays.

## Where frame time goes

[6G.1 scaling](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/scaling.md#scaling-results) used a Ryzen 7 7800X3D and RTX 5080 with SDL Vulkan, one recording thread, inline compilation and an offscreen target. Each row has 100k inputs and 14.6 MB of uploads. Times are first-run continuous medians in ms. CPU ends at submission and includes replay. GPU covers copies and rendering and can overlap CPU work.

| Scene | Native draws | CPU | SDL replay | GPU |
| --- | ---: | ---: | ---: | ---: |
| Identical | 1 | 3.58 | 0.006 | 0.58 |
| 256 materials | 256 | 3.85 | 0.079 | 0.59 |
| Four phases | 4 | 3.80 | 0.005 | 0.59 |
| Mixed | 20,204 | 7.73 | 2.33 | 0.90 |
| Unique | 100,000 | 23.11 | 14.80 | 2.19 |

**Reduce physical draws where legal.** Preparation and recording consumed
71% of CPU time for identical geometry. Replay consumed 64% for unique
geometry. [Automatic batching](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/external.md#what-batching-buys)
cut renderer wall time from 1.01–1.05 to 0.26 ms for 10k repeated inputs at
fixed upload volume. Unique geometry and strict UI kept every draw.
[Managed and explicit paths](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/ownership.md#execution) performed
similarly after setup on five single-producer scenes. Keep shared execution
and explicit retry.

**Keep instanced draws for fixed CPU visibility.** At 10k visible inputs,
[one indirect call per physical draw](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/driven.md#final-indirect-comparison)
lost 15–21% completed FPS for 2,001 mixed draws and 19–29% for 10k
unique draws on RTX across both VRX backends and independent Vulkan
with draw counters off. Filling 10k commands took 6–7 µs. Native VRX
replay rose from 575 to 677 µs and GPU time from 201 to 246 µs. Extra
transfers and driver costs remain coupled. One-draw gains varied.
Freeze transfer sources and destinations through validation. For GPU
writes freeze the command, bounded record slice and candidate selection
and audit the actual records after completion.

**Choose the visibility producer with the application.** At 10k candidates
per view, [two populated frusta](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/visibility.md#results-at-fixed-command-count)
saved host scans, table generation and validation on RTX. Retaining
a [reusable CPU instancing plan](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#full-upload-visibility)
still gave GPU single 28–32% higher completed FPS at 21–24% more
device time across [three light series](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9-review.md#fresh-runs-and-recomputation).
Three slots cost 1.03 MB of outputs. With competing simulation,
populated gained 33–38%. Sparse moved from a 5.5% loss to a 4.3%
gain with worse P50 both times. The [four paired repeats](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md#table-and-visibility-results)
confirmed the populated tradeoff. Even four native wins with a known
prefix saved as little as 8.7 µs against 12.5 µs unchanged. Keep CPU
plans for known ranges and sparse repeated geometry. These full uploads
do not measure sharing resident candidates. Preserve the records, guard
and overflow from one update. No occupancy threshold follows from this.

**Compare both prefix algorithms on the target device.** A stable
[block hierarchy](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#prefix-scaling) removes
quadratic preceding sums without another device allocation, at one
extra dispatch and compute dependency per view. At 1,024 candidates
it hurt delivery on both GPUs. RTX saw no repeatable crossover through
2,048 blocks. At 1,025 blocks on native RADV it gained 4.1–4.6%
single and 2.7–3.2% paired across [two light campaigns](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#final-compiler-confirmation).
At 2,048, device gains persisted but single throughput did not.
Those tests upload every candidate. With [16,384 candidates generated
on the GPU](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md#dynamic-frames), neither scan improved
delivery beyond variation in 36 RTX comparisons. Keep preceding sums
at 128 blocks on both backends.

**Group only a producer's compatible commands.** With fixed state,
fixed multi-draw beat individual calls in all [84 original light
pairs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/runs.md#repeatability-and-selection) on RTX and
all 42 pairs in each [integrated campaign](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9-review.md#material-findings).
Per-view instancing still beat splitting repeated geometry. At 20,000
unique slots with 2,496 occupied, compaction alone lost about 7%.
Device count consumption paid for it, gaining 25–30% over fixed.
At 2,500 slots with the same empty fraction the gain varied.
Even at 20,000, [P99 changed direction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#final-compiler-confirmation).
Against fixed, [native counted](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md#counted-against-fixed)
gained 28.8% completed FPS and improved P95 in the longer sparse unique
windows. P99 still reversed. Both mixed cases fell inside unchanged
variation. Keep fixed on SDL and for mixed runs on both backends. Zero
padding, count words, records and both overflow flags belong to one
update. Preserve order, effects and stable IDs.

**Charge occlusion for producing its evidence.** One [projected triangle](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/runs.md#occlusion-results)
needed no depth producer. [Current-frame coverage](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#current-frame-coverage)
at medium and high coverage saved 7–11% device time against frustum
alone with light probes on RTX. It still used more GPU time than drawing
everything on the CPU instanced path. Low opportunity gave no repeatable
benefit. Stale coverage missed 14,470 pixels across a cut. Keep it
application-specific. Charge other scenes for depth and synchronization.

**Exploit proven packet layout. Preserve every validation check.**
Direct indexed packets are the unique shortest T1 representation.
Aggregate bytes prove a fixed stride per worker. [100k repeated inputs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#correcting-traversal)
with four workers regained about 7% of compilation and 2% of completed
FPS across two campaigns. A single input of 10k instances showed no
repeatable gain. The [in-place requirement fix](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/driven.md#implied-requirements-and-expansion-cost)
and [owner resolution split](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/visibility.md#validation-regression-and-correction)
removed separate graph and compiler costs.

**Count records, selections, owner changes and physical draws separately.**
[Full submission and repeated walks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/draw-validation.md#the-same-mapping-before-replay)
both reproduced the 10k unique Vulkan and populated two-view increases.
The first has one owner. On sealed streams, each additional draw of the
same mesh cost about 10 ns and changing geometry added about 12 ns.
With two views the increase scaled with records at fixed calls. Alternating
owners added 60 µs for 10k inputs in one draw. Keep driver replay,
residency and independent simulation separate. [Proving the range once per
input fragment](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/draw-validation.md#a-proof-per-input-fragment)
while comparing every word cut the two-view walk by 70% but lost all
unique and ungrouped mixed pairs on real mappings. Keep the current
walk. Any new approach needs both mixed producers at 2,001 draws,
multiple layouts and completed frames. The precise code generation
cause remains open.

**Separate backend costs.** [Direct SDL](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/replay.md#direct-sdl-recording)
explained most of the replay increase from 1k to 100k unique draws. At
[1M resident inputs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/backends.md#scaling), VRX wall stayed under
10 ms for one draw and reached 668 / 144 ms for unique SDL / Vulkan draws.
[SDL buffer tracking](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/scheduled-copies.md#scaling-and-sdl-tracking)
made 2.24 billion comparisons on both SDL paths. Verify any change with
unmodified timing builds. Keep direct Vulkan and compare actual memory
flags. Across ten offscreen workloads in the 6L main sweep, cached native
VRX with explicit frames had median completed FPS gains of 20.3% on RTX
and 16.3% on Radeon over [sequential bgfx](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/placement.md#native-vrx-and-bgfx).
Against [direct Vulkan](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/placement.md#direct-vulkan-control),
completed FPS was 33.3% and 32.5% lower and process CPU per frame was
50.1% and 48.0% higher, respectively. Keep both controls. The [bgfx harness](../benchmarks/external/bgfx.c)
tests one [view mode](research.md#draw-preparation-and-reuse). Keep those
6L explicit results separate from [one-group graphs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integration-8.md#same-producers-across-recording-paths).
At matched placement on RTX, strict fresh graphs reached 71% / 63% of
explicit SDL / Vulkan FPS. Reused plans reached 97% / 96% of fresh FPS.
With 256 packets for 10k objects and 256 sampled textures, plan compilation
took 313–314 µs against 43 µs fresh. [Isolating the imports](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#isolating-declarations-from-packet-count)
identified the all-pairs scan. With ordered intervals and indexed reads,
[plan compilation fell to 37 µs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#matched-recording-paths).
Explicit still took 12–13 µs. Hold producer grouping and shader work fixed
before attributing any remaining differences to recording or reuse.

**Retain slice binding and explicit T2 operands.** [First index on RTX](benchmarks/first-index.md#unique-resident-meshes)
cut 10k resident index binds to one and improved completed FPS in all
16 pairs across SDL GPU, Vulkan and both counter settings. With [1,000
asteroid bins](benchmarks/first-index.md#isolating-asteroid-wall-time),
first index improved replay in 32/32 fixed and dynamic pairs and FPS in 21/32.
Packing and validation could outweigh the savings. Alternating widths
kept every bind and increased wall time in 11/16 pairs. [Direct → indirect →
direct](../vendor/vrx/README.md#index-addressing-at-replay) on one nonzero
slice took three native binds instead of one. Reconsider only with matched
delivery and tail evidence for the actual mix of reuse and transitions.
[Fusing the draw](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/backends.md#addressing-and-t2)
saved 4 B with inconsistent asteroid wall time.
[Material caching](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/vulkan.md#descriptors-and-instance-base)
cut resident asteroid recording from 69 to 51 µs. [Pushing the base](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/placement.md#shader-binding-and-synchronization-controls)
helped Radeon unique throughput and hurt RTX. Recheck both in native VRX.

**Measure throughput and competing work together.** Eight compiler workers
[roughly halved unique compile time](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contention.md#real-frames-with-competing-simulation)
but changed completed FPS from 39.8 to 40.9 with independent simulation.
[Matched thread budgets](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/backends.md#thread-budgets) favored four
workers plus the coordinator when idle at greater aggregate CPU cost.
[One tick per frame](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/flecs.md#simulation-overlap) favored a shared
eight-worker queue over a four/four split for FPS. Tick P99 rankings reversed.

**Separate demand from retention.** After 100k draws, [post-idle RSS](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/memory.md#command-buffers-and-process-memory)
at 1k was about 1 GB above a fresh run despite flat Vulkan heap estimates.
[Repeated peaks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated.md#memory-at-repeated-peaks) plateaued
without identifying the allocator. Record fresh and reused capacity separately.

## What changes upload cost

The [staging controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/staging.md#milestone-6g2-upload-strategies-and-staging-budgets)
used RTX 5080 and integrated Radeon. Numbers below refer to RTX unless specified.

| Decision | Evidence and limits |
|---|---|
| Keep reusable geometry resident when memory allows. | [100k uploads](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/staging.md#resident-geometry-and-dynamic-updates) fell from 14.6 to 8.0 MB. Identical GPU time dropped from 588 to 340 µs. Unique CPU time barely moved. Include initial setup and resident bytes. |
| Reuse unchanged transforms when their lifetime justifies storage. | With [100k transforms in one draw](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/driven.md#full-uploads-and-unchanged-records) on RTX, keeping three copies plus generations cost 20.4 MB and cut uploads from 8 to 1.6 MB. Completed FPS rose from about 1,680 to over 3,400 after [caching the binding proof](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/driven.md#independent-review-and-correction). A full table copy moved 14.4 MB including the extra device copy and fell below 1,580 FPS. [Unique geometry](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/draw-validation.md#what-a-full-walk-costs) still pays for each draw and binding change. Separate the per-view index stream, validate every selection and measure updates against repacking. |
| Track edits per physical table and measure page size on the GPU path. | With three outstanding revisions, the [1% trace](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/driven.md#incremental-updates) touches 1,274 slots instead of 1,000. Skips can widen the gap. Replacement needs a new generation and allocation. Keep CPU extraction thresholds independent. Sorted disjoint writes remove quadratic coverage checks. Replay still scales with range count. At 10% scattered, 7,919 ranges remained and compute scatter halved GPU time but lost 11–14% FPS to CPU packing. At 1–25% clustered, pages of 64 gained 11–49% completed FPS on RTX. At 50% the [earlier 3–6% gain](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#final-compiler-confirmation) disappeared in [longer paired traces](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md#table-and-visibility-results) despite 29% less GPU time. Keep pages at 10% clustered and repack at 50%, full rewrite or 10% scattered. Audit the [full measured edit trace](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md#table-equivalence) for exact image signatures. |
| Mirror when all destinations fit. Share staging for unknown demand. | [Another 256 B](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/staging.md#placement-boundary-and-small-writes) at the 851,968 B threshold cut 8,192 interleaved copies to two. [Known producer bounds](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/upload-budgets.md#scheduled-quotas) let adaptive quotas lower median and P99 latency on both devices and backends. At 3 MiB fixed thirds rejected 300/500 manifests, then failed 50 live suffix allocations. [Combined execution](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integration-8.md#cost-of-each-choice) saved three regions only with coalescing. Keep quotas private. Retain all entry writes if any work survives. Size records after scheduling. [Repacking](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/staging.md#repacking-crossover) at 8 MiB and 128 writes helped Radeon and hurt RTX. |
| Cache CPU-read records. Restrict direct placement to write-only experiments. | [Reading mapped local records](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/placement.md#fixed-asteroids) cost 125–152 ms on RTX and about 18 ms on Radeon. [Fixed bins with recorded inputs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/upload-budgets.md#native-placement) isolate packing and submission from Flecs. Direct matrices kept peak Vulkan allocation flat and cut physical transfers from 4 to 0.8 MB. Recorded throughput rose 19% on RTX and 16% on Radeon. RTX completion P99 increased in both orders. Direct entry stores cannot replace scheduled overwrites. |
| Reserve in bulk while retaining logical requests. | [Sealed suffix planning](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/staging.md#planning-the-sealed-suffix) fell from about 142 to under 1 µs for 100k unique draws. Only the last claim certifies a contiguous suffix. For [8,192 ordinary writes](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/upload-budgets.md#small-writes), dropping descriptor checks saved 2.55–4.38 µs with one worker. Moving entry points did not explain the [historical gap](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/frame-allocation.md#ordinary-write-descriptors). At eight workers blocks of 128 cut producer time from 955–1,462 to 36–37 µs. Keep validation. |

## Where Flecs extraction pays

- [Reserve by worker or extraction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/flecs.md#parallel-extraction-and-allocation).
  Four-worker asteroid packing took 44–50 µs in bulk versus 4.85–5.30 ms
  per-entity at equal physical copies. Keep [thread placement and grid preparation](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/flecs.md#isolating-the-6g6-regressions)
  fixed when isolating extraction.
- [Share consecutive draw state](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compact-recording.md#fixed-physical-work)
  only where a producer knows compatibility. Keep each selection and logical
  ID. Holding member order, rank and 256 calls fixed on 10k hashed inputs
  gave 35 µs of Vulkan recording with shared headers, 248 µs with private
  singletons and 138 µs with ordinary packets. T1 fell from 800,000 to 143,144 B.
  With the [format fixed at begin](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/frame-recording.md#fixed-physical-work),
  preparation through compile fell in 72/72 material, asteroid and split
  pairs across SDL and Vulkan, including four-worker merge. Generation
  cost more in all 72. The earlier 14–19% inline asteroid validation
  increase persisted on plans (16–20%), shrank on explicit draws (2–3%)
  and reversed with four workers. One SDL split P99 rose 89%. Keep ordinary
  packets for unique geometry and strict UI.
  [Optional members in ordinary loops](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping-review.md#disabled-regression)
  slowed all 24 plan pairs. [Linking separate code](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compact-recording.md#ordinary-paths-against-cc82332)
  cost 37,888 B of text and lost 8/24 on compilation, with no consistent
  penalty across layouts. In the [integrated experiment](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/frame-recording.md#ordinary-packets-against-cc82332)
  choosing permissions per group raised partition time in 23/24 pairs.
  Specializing one plan source preserved ordinary planner bytes and
  brought plan compile increases to 12/24 against 14/24 for self. Keep
  the choice private. [Fresh Vulkan bins](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/frame-recording.md#targeted-repeats)
  still compiled slower in 8/8 rotated release pairs, 3/8 normal.
  At [250 matched function entries](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/frame-recording.md#matched-entries-and-fixed-compilers)
  the private/base compile ratios were 1.0379 and 0.9573, both within
  their four identical-run ranges. Moving each fixed build to the private
  offsets gave 0.9917 and 0.9331. The loss did not follow those offsets.
  Entry alignment leaves different instructions and internal loop positions.
  Keep adoption deferred until selection can be varied with the ordinary
  code held fixed and the original loss reproduced alongside.
  [Matrix bins](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/external.md#grouping-before-recording)
  require permission to renumber. They can lose to existing runs on clustered asteroids. [Retaining simple keys](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#holding-the-plan-fixed)
  cost 646 kB and 5.4% completed FPS in binned 10k materials on both
  RTX backends. Regenerate cheap keys. Keep descriptions optional.
- Maintain ordered occurrences per view only with complete change information.
  [Two views after 1,368 edits](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contraction.md#ordered-views-after-edits)
  matched fresh derivations even across equal-valued replacements. Changing
  visibility or a depth tie invalidated one view with zero description writes.
  Flat lists shifted 126,679 rows for 2,199 insertions and as many retractions.
  Measure order maintenance separately if it dominates after extraction
  and publication are isolated. Keep full rebuilding available.
  [Column culling](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/flecs.md#visibility-and-reuse)
  reduced two-view uploads from 16 to 9.6 MB. At 100k slots [dirty CPU extraction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/flecs.md#incremental-extraction-and-replay)
  helped through 10% changed, varied at 25% and lost to rebuilding at 50–100%.
- Separate extraction from immutable publication. In the [8B single-view runs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#flecs-updates),
  gathering only the changed 10% reduced extraction time, but completed FPS fell by
  10–11% clustered and 21–23% scattered. The [timed path](../benchmarks/external/elements.c)
  also published revisions, checked changed runs and resolved handles per view.
  An [incrementally updated cache](../benchmarks/flecs/src/Vrx.c) isolates
  extraction for a current view. Older readers need preserved snapshots
  of handles and pose alongside the table. The [two draw systems](../examples/flecs_incremental/README.md#how-flecs-draws-both-views)
  read a saved snapshot and live components respectively. Adding a tag
  rotated one tile with zero incremental description writes. Both modes
  still [uploaded 15,840 B](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-flecs-incremental/views.csv) for 198 instances.
  At 1% scattered, pages of 64 fetched about 62 times the requested records.
  Keep exact destinations and a full rebuild control. That CPU comparison still uploads every matrix.
  [GPU residency](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/driven.md#resident-tables) is independent of CPU persistence.
- [Compact 2D bodies](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compact-asteroids.md#paired-frame-cost)
  cut 96-body uploads from 8,456 to 3,848 B. Paused offscreen FPS varied at
  96 and gained 5–8% at 512 on RTX. Projection updates add a synchronous
  476 B mesh outside timing. [Radeon Vulkan](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compact-asteroids.md#cross-device-projection)
  differed by up to 26 pixels. An experimental matrix-vector multiply matched
  all 84 comparisons. Its frame cost remains unmeasured.

## Open questions and evaluation practice

- **Evaluate scheduling separately from merging.** At fixed IDs the
  [overlay plan](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contraction.md#renderer-counterexamples) admits
  generation first. This reduces planned passes from two to one and extends
  arrow use from steps 2–3 to 1–3. An observable clear still needs two passes.
  Both overwrite controls protect the old read. The second draw reads
  the new vertices in one case. Explicit order alone makes it wait for the
  matrix replacement in the other. Keep both controls. The [adjacency comparison](../TODO.md#pass-adjacency)
  must check actual barriers, memory overlap and frame costs on both backends.
- [Recorded selections](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/recording.md#paired-frame-cost) let
  access expansion reuse checked packet ranges and joined name indices.
  Rebuilding logical draws lost 21% resident FPS. Direct expansion brought
  the 10k resident graph to 0.77–0.78 ms CPU against 0.27 ms explicit on RTX.
  Both emit one draw. On Vulkan, [scheduling took 91 µs and resolution
  254 µs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/recording.md#what-changed-inside-a-frame).
  [Setup analysis](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/plans.md#plan-and-lifetime-checks) now shares
  producer discovery across root choices. Only inherited regions extend
  earlier lifetimes. Empty lists can keep extra producers live because
  schedules cover all declared reads. [Plan frames](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/dynamic-lists.md#frame-validation)
  reject a growing read that would cross an unordered write. They reuse
  the schedule when setup already covers that read.
- [Count rebuilds and measure binding separately](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/reuse.md#what-changes-each-frame).
  On RTX, 100k reads of one output recovered setup in one frame and gained
  26% completed FPS. The 10k indexed case lost 14–15% because checks for
  three ranges per input cost more than expansion and scheduling. With 128
  producers, pairwise sharing checks and linear permission scans coincided
  with twice the process CPU on Vulkan even as GPU work masked the loss.
  The [integrated repeat](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integration-8.md#paired-results)
  reproduced both binding losses. At 100k reads, reuse beat fresh recording
  in both orders. Fresh beat 7I only in the forward run there.
  In [isolated allocator trials](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#repeated-reads-and-allocation)
  it lost in both orders. Forcing a 128 KiB mmap threshold added about
  315,700 faults to both fresh builds over 101 frames. The gap persisted
  with single-digit counts at 32 MiB and defaults. Leave glibc unchanged.
  [Matched single-group frames](benchmarks/recording-paths.md#which-stages-account-for-the-difference)
  on RTX put 103 of 104 µs of fresh scheduling for 10k unique meshes in
  renderer dependency declaration. Reuse skipped expansion and scheduling
  but spent 268 µs resolving inputs and 273 µs checking bindings. Without
  probes it saved 33–89 µs of compilation in the checkout across both orders
  and backends. P99 varied. At fixed resident geometry, producer binning cut
  material packets from 10k to 256 at the same 256 draws, with more packing
  and less recording and resolution. One ordinary Vulkan control reversed
  the reuse saving. Keep reuse opt-in and measure packet costs separately
  from graph ordering. These controls have only one render group.
  [Check representatives and sort by offset](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#binding).
  Grouping two sets of 128 ranges by backing still left 16,256 pairs.
  An ordered scan needed 504 sort comparisons and 254 interval checks.
  Keep exact subresource and restricted range validation. Skip whole-buffer
  rechecks only when the join proved the same selection. In [paired runs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#paired-results)
  128 producers used 12.6% / 6.4% less process CPU than fresh on RTX.
  With 10k resident inputs the plan still lost 3–4% FPS despite reducing
  binding from about 300 to 196 µs.
- [Compact compilation](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/reuse.md#compact-repeat) saved
  0.6–0.8 µs with variable throughput. In [eight more pairs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#compact-tails)
  the 96-body scene lost FPS on both backends every time, despite lower
  process CPU. Measure waits separately. The default graph arena retains
  512 KiB per worker. Use compile counts for titles and reserve public
  inspection for dependency reasons. [Culling three views](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/execution.md#live-work-and-entry-uploads) saved 12 KiB of
  generated records but left 65,664 entry bytes.
  [Reversing the 7F.2 sequence](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/passes.md#four-view-warm-ups)
  moved a 1.6–2.0 ms native submission spike between unrelated scenes.
  Check both orders and the native call before attributing a frame spike
  to planning or sharing. [Reusable scratch](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph.md#scratch-ownership) retained
  2.4 MB after a peak. [Exact sizing](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph.md#exact-access-reservation)
  saved 14.4 MB but was sensitive to heap history.
- [Submission validation](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/command-validation.md#independent-repeat)
  for 10k unique draws rose about 21 / 20 µs on SDL / Vulkan from 6L to 7G.
  [Code placement](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/command-validation.md#code-placement) shifted
  identical code by up to 16 µs. [Per-command clocks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/replay.md#validation-cost-and-probe-overhead)
  inflated 2.65 ms to 20.06 ms. Measure ordinary totals, vary placement and
  count nested records and requests separately.
- Leave [temporal selection](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/temporal.md#decision) with the application.
  With two views sharing a map, priority halved the frames at age two
  under bursts. At a fixed SDL completion limit its 174 vs 234.5 misses
  per 512 frames reversed to 238.5 vs 221 on repeat against round-robin.
  Sustained image error exceeded both controls. CPU and GPU estimates
  admitted identical work. Revisit with more independent jobs and overlapping
  frames. Measure age from the source and [pin readers and writers](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/temporal.md#required-work-and-retirement)
  through completion. Verify that retained-view references expose the faults
  being tested. [Overlapping materials and camera translation](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/temporal.md#retained-views)
  made reversed depth and stale camera change 40 and 176 pixels on both devices.
- Establish the bottleneck by varying shader cost at fixed rendering work.
  [Continuous RTX frames](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/bottleneck.md#variation-and-attribution)
  with six views and three slots increased median completion spacing
  by at least 7.92 ms at 1440p and 17.96 ms at 4K in both orders on
  both backends. Unchanged spreads stayed below 0.20 and 0.11 ms.
  With dense CPU preparation GPU time rose by at least 0.84 ms while
  completion spacing stayed near 2.05 ms. Slot waits can [grow as replay
  shrinks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/runs.md#time-and-storage). Retest after a strategy
  change. Synthetic fragment work dominated these offscreen frames.
  [Widening visibility](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/bottleneck.md#scene-and-observations)
  preserved images but raised submitted instances from 27,648 to 42,240.
  Keep the frustum fixed when testing shared costs.
- Price only producers outside the [required work](benchmarks/admission.md#what-is-actually-optional).
  Every declared prefix needs its overflow root. With expiring secondary
  exports the main view still needs the entire enclosing frustum. In
  the tight layout two optional camera pairs each added [7.62–8.90 µs](benchmarks/admission.md#marginal-cost-and-precision)
  of GPU preparation on RTX. Only 10/32 increments cleared variation
  on the whole command buffer. Counting once changed no selected views
  at 8.33 or 16.67 ms on either backend. On [heavy SDL 4K](benchmarks/admission.md#unresolved-mandatory-cost)
  adding a second view exceeded 8.33 ms by at least 2.20 ms. The first
  [duplicate charge](benchmarks/admission.md#pricing-one-additional-frustum)
  occurs at four views in the tight layout. Check that sharing could change
  the accepted requests before collecting more timings.
- **Isolate competing work on the adapter.** On [heavy SDL 4K](benchmarks/admission.md#private-display-control)
  a private X server still shared the RTX with active clients. All 16
  main-view GPU duration medians fit 8.33 ms. All 16 completion spacing
  medians and all 16 host spacing medians without the layer exceeded it.
  The [gaps between buffers](benchmarks/admission.md#locating-the-gap)
  often alternated despite early host submission. Subtract intervals for
  the same frame before summarizing. These stamps cannot identify which
  client ran. Resolving the mandatory margin requires an unshared GPU
  for the contention control and cannot establish a scheduling benefit.
  Separate device demand, delivery spacing and request latency.
  Measure request latency through completion of that same frame.
  On [heavy SDL 4K](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md#implications-for-scheduling)
  the P99 completion gap was 20.22 ms. Observing retirement at slot
  reuse gave an 80.05 ms upper bound including subsequent host work.
- **Observe the selection at the draw.** [Changing state between views](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#separating-occupancy-from-capacity)
  leaves an existing call boundary in place. Within each view, [matched
  Vulkan runs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated-state.md#observable-selections) detected
  all 64 valid swaps using pipeline specialization, fetched vertices and
  provoking vertices. Both GPUs executed geometry changes. Only RTX
  supported graphics execution sets. RADV's 4,096 slots cover compute.
  Retain the [fixed-offset uniform and dynamic stride](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated.md#controls-for-isolating-state-changes)
  on both arms. Size scratch in 64 bits for each layout and capacity.
  The [largest RTX query](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated.md#what-the-drivers-accepted)
  exceeded 4 GiB. For sparse unique geometry,
  [known group offsets](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated-state.md#matched-groups)
  required partitioning the compact prefix. An empty group still
  consumed a sequence. Skipping it changes physical work and needs a
  separate comparison.
- **Test order and counts independently.** [Pairwise overlap](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated-execution.md#ordered-effects)
  detected 12 whole-group reversals with all identity pixels intact.
  Zero sequences and four empty tokens cleared the same image. Full
  and overflow matched visually while their flags differed. Check the
  [counts and tails](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated-execution.md#independent-counts)
  against the scene. Mixed counts exposed invalid per-lane indexing
  of push constants despite clean validation. Use storage for those
  requests. [Two prepared slots](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated-execution.md#preprocessing-and-retirement)
  remained live through their execution fences. Reusing the ranges
  with fresh generation passed 72 times on one queue. Keep host gates
  and ordered diagnostics outside timing.
- **Keep grouped indirect draws when the CPU knows the state partition.**
  With 10,000 resident candidates, identical ordered groups and two
  slots, [explicit generated execution](benchmarks/generated-costs.md#decision-by-distribution)
  lost completed FPS beyond control variation in 28 RTX and 16 RADV
  cases. No repeatable gain. In RTX scene 3 low with 40 groups
  changing both pipeline and geometry, replay fell from 10.45 to 5.62 µs.
  Preprocessing took 47.22 µs and two slots added 611,392 B. Request
  P99 through fence observation rose from 237 to 520 µs. The
  [four open RTX cases](benchmarks/generated-costs.md#open-comparisons)
  include identical grouped runs with nearly unchanged execution time
  but generation medians of 124 and 47 µs. Client isolation could test
  contention. Reconsider adoption only with repeated completed gains
  that justify preprocessing, storage and tails. This comparison leaves
  implicit preprocessing costs and GPU-only knowledge of state untested.
- [Work Graphs](research.md#gpu-generated-work) address expansion.
  Neither [hardware driver](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9-review.md#hardware-inventory-for-follow-up)
  exposed shader enqueue.
  Compare irregular expansion against the best supported scan and
  grouped consumer at equal child work. The [meshlet result](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#separate-vulkan-experiments)
  includes index compression and cannot isolate expansion or state selection.

Use [one host clock](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contracts.md#verification-and-reproduction) for nested intervals. Combining two monotonic sources made a measured frame exceed its enclosing interval. For each evaluation, compare against matched controls and verify output, native counts, resource lifetimes and rejection paths. Report hardware, warm-up, sample counts, median and tails. Separate serialized latency from continuous throughput. Alternate run order for small differences and inspect repeatability before changing defaults. Record tradeoffs, including aggregate CPU and retained memory. Keep raw evidence in [benchmarks](benchmarks.md) and actionable tasks in the roadmap.
