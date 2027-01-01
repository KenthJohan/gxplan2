# VRX design references

These sources inform the [implementation roadmap](../TODO.md). The [engineering findings](engineering-findings.md) summarize what VRX has measured.

## Compiler contracts and validation

| Principle and source | Application to VRX |
|---|---|
| [Halide, SIGGRAPH 2012](https://people.csail.mit.edu/jrk/halide12/) separates the definition of a feed-forward image pipeline from its execution order and storage. | One set of declarations can support several schedules. VRX must also preserve strict order, observable effects and reads of old values across overwrites. |
| [LLVM MemorySSA](https://llvm.org/docs/MemorySSA.html) links memory definitions and uses. Each definition versions the entire memory state. | VRX tracks ranges explicitly. A partial write inherits only uncovered regions. Following the entire predecessor would retain unnecessary work and extend [lifetimes](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/plans.md#plan-and-lifetime-checks). |
| [Pnueli, Siegel and Shtrichman, ICALP 1998](https://cs.nyu.edu/home/people/in_memoriam/pnueli/transval-icalp98.html) validate individual compiler translations against their source. | VRX checks selected properties of T2 against independent draw data. The [matrix exchange](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/dynamic-lists.md#array-transform-validation) shows why the value at each draw matters even when the stream is well formed. These checks cover only part of program equivalence. |

### Decisions in the work model

| Question and precedent | Decision and limit |
|---|---|
| Must two schedules agree on one trace? [CompCert's semantic preservation theorem](https://compcert.org/man/manual001.html) permits choosing among source behaviors. | Check membership in the [allowed traces](work-model.md#observations-and-correctness). We deliberately include live input identity and read provenance. This is stronger than observing only external events and final values. |
| Can a conditional write supply a read? The [isl manual, Dependence Analysis](https://libisl.sourceforge.io/user.html) distinguishes possible and definite sources. An intervening possible write can defeat a definite dependence. | Resolve [each requested cell](work-model.md#which-value-does-a-read-select) by version. A possible overwrite alone proves neither initialization nor preservation. A caller can explicitly read the old value and define both outcomes. |
| Does a new version need a new location? [MLIR bufferization](https://mlir.llvm.org/docs/Bufferization/) considers using a destination in place when its old value is no longer needed. | Compare [shared and separate storage](work-model.md#two-reads-across-a-replacement) under each order. Here the binding is fixed for a comparison. No implicit copy repairs a destroyed input. |
| Can a graph express every storage choice? [Streeter and Smith, ICAPS 2005, §3.1](https://cdn.aaai.org/ICAPS/2005/ICAPS05-007.pdf) distinguish fixed precedence from a choice of direction for a resource conflict. | With [two writers](work-model.md#two-writers-sharing-one-location) the exclusive use lasts through the last reader. Ordering the writers alone is insufficient. Apply the [quotient test](#contiguous-blocks-in-a-dependency-graph) to each resolved graph. |

## Algebraic grouping and scheduling

The [grouping and scheduling review](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping-review.md#decisions) applies the [architectural goal](architecture.md#architectural-goal) to repeated work. Which intermediate records can VRX avoid building? Separate four questions. Does a transformation preserve the declared observations? Can the backend express it within its limits? Which legal order and partition does the policy choose? Does it improve frame delivery including preparation and storage costs?

The [current compiler](architecture.md#current-recording-and-ordering) works at two scales. Between groups, dependencies define a partial order and a schedule is a linear extension of it. Within a group, phase rules determine the order. For example, opaque draws sort lexicographically by pipeline, material, depth and sequence within each interval. Compatible adjacent draws may then batch. A [reusable plan](../vendor/vrx/README.md#reusable-execution-plans) fixes the group schedule for each root choice while leaving each frame's draw lists and bindings dynamic.

### Scheduling with batch limits

Two restricted versions of the [Work objective](work-model.md#three-separate-decisions)
give useful comparisons. Fix the live dependency graph and resolve storage
constraints first. Assume no mandatory breaks in either case.

| Restriction | Corresponding scheduling problem |
|---|---|
| Capacity covers all records | [Precedence-constrained class sequencing](https://www.sciencedirect.com/science/article/pii/S0305054820301805). For nonempty work, the minimum batch count is one plus the minimum number of class changes. |
| One class, indivisible operations, finite capacity | [Simple assembly line balancing, type 1](https://assembly-line-balancing.de/salbp/). Each operation's record count is its size. A batch is a station. Order the operations inside each station by their dependencies. |

**Capacity example.** Four independent live operations have stable IDs
1–4, sizes 1, 1, 2, 2 and one class. Each writes a distinct required
output. Capacity is three. Each bracket below contains operation IDs.

| Constraints | Stable ID order | Best feasible partition |
|---|---|---|
| Indivisible, any order | `[1 2] [3] [4]` | `[1 3] [2 4]` |
| Indivisible, require 1 → 2 → 3 → 4 | `[1 2] [3] [4]` | Same three batches |
| Same required order, allow internal cuts and carry the snapshot | `[1 2 3a] [3b 4]` | Same two batches |

Six records require at least two batches. In the fixed indivisible order
there is no legal cut after the third record. The final row splits
operation 3 over two batches while preserving one logical execution.
All rows have zero class changes. This distinguishes ordering, capacity
and permission to split without any timing measurement.

For storage, [OLLA](https://arxiv.org/abs/2210.12924) studies joint lifetime
and placement optimization for neural networks. Work can isolate the
tradeoff on small inputs by comparing feasible orders within each supplied
binding before comparing the bindings.

### Sharing an algorithm across layouts

**Implemented precedent.** [Portable Work](../vendor/vrx/src/work/compiler/internal.h) and
[rendering](../vendor/vrx/src/rendering/constraints/internal.h) choose the dense index type
before including [graph state](../vendor/vrx/src/work/graph/state.h).
The [portable instantiation](../vendor/vrx/src/work/compiler/prepare.c) and renderer
define a pair type and a `static inline` function named `work_graph_key`
before including the [traversal](../vendor/vrx/src/work/graph/traversal.h).
Work uses a sorted rank and the renderer reads a work ID through a declaration
index. Adjacency, rollback, the heap, graph walks and
[dependency pair reduction](../vendor/vrx/WORK.md#rendering-specialization)
have one source. Each translation unit compiles its own
typed version. [PostgreSQL's sort template](https://raw.githubusercontent.com/postgres/postgres/master/src/include/lib/sort_template.h)
also parameterizes function names and types when multiple versions are needed.

The [graph driver](../vendor/vrx/src/work/graph/compile.h) uses typed rules
for whole stages. Both production callers supply constant tables. Both optimized
[consumer links](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-driver.md#source-and-linked-size) resolved
those calls directly, as did the [renderer graph object](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/renderer-graph.md#source-and-linked-size)
with GCC. The [32-bit test](../vendor/vrx/tests/work/driver.c) and
[renderer](../vendor/vrx/src/rendering/constraints/projection.c) use the driver without a storage search.

For example, one translation unit can read `items[i].length` and another
can read `lengths[i]` through the same accessor name. The shared loop
sees a direct function call in each build. This lets the compiler inline
the access without a function pointer or a layout switch per item.

**Fixed-order grouping.** The [portable comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-scheduling.md#grouping-comparison)
established that widths, permitted gaps, breaks, class equality and a
count limit suffice. The [production scan](../vendor/vrx/src/work/scheduling/prefix.h)
also owns the cursor. A typed reader supplies one run at a time and
a sink consumes complete batches.

| Input layout | Facts supplied to Work |
|---|---|
| [Work records](../vendor/vrx/src/work/compiler/batch.c) | Operation breaks, class and snapshot support. Consecutive permitted gaps form a run of width-one units. Retain the width of each larger indivisible span. |
| [Compact test runs](../vendor/vrx/tests/work/grouping.c) | Consecutive equal-width units. Preserve the operation, starting ordinal and offset within a run. |
| [Production packets](../vendor/vrx/src/rendering/compiler/batch.h) | N width-one units for a divisible indexed packet, one isolated width-N unit otherwise. Supply cached state only with a proof. Keep physical offsets, host byte budgets and directional copies local. |

For a compatible run of positive width `w`, the maximum fitting part
in `r` slots is a whole number of units. Only round down if the run
exceeds the free space. If the first unit cannot fit an empty batch,
no partition can include it. Preserve all step observations across
both joins and splits. See the [fixed-order proof](../vendor/vrx/WORK.md#how-a-plan-is-chosen).

| Primary evidence | Application and limit |
|---|---|
| [Shaikhha, Dashti and Koch, §§5–6](https://arxiv.org/pdf/1610.09166) compared compiled query pipelines with common optimizations. Intermediate step representations and inlining changed the generated loops. Selectivity and early termination affected which implementation performed best. | Keep the cursor in one loop and consume whole batches. Inspect what the C compiler actually inlines. GCC outlined the sink when only the scan was forced inline. The query results motivate the comparison. VRX needs its own CPU measurements. |
| [Abadi, Madden and Ferreira, §§4.3 and 5](https://www.cs.umd.edu/~abadi/papers/abadisigmod06.pdf) operated directly on run-length encoded columns when operators could process repeated values together. The benefit depends on runs and the operator. | The repeated property here is permission to cut between records in one operation. Read those gaps once along a unit run and pass its length to Work. Payloads and shader IDs may all differ. A closed gap, class change or required break limits this reasoning. |

The [matched CPU results](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-batches.md#optimization-decisions)
supersede the earlier recommendation to keep native cut loops.
The [original packet experiment](work-equivalence.md#work-on-typed-packets)
grew text. The common scan still costs code space. One source preserves
identical decisions across the layouts, and the portable 17-record probe
shows the value of representing legal gaps in runs. These results cover
fixed input orders and warm CPU stages.

#### Intrusive and non-intrusive traversal

The [Linux linked list](https://docs.kernel.org/core-api/list.html) is
intrusive because each item embeds a `struct list_head`. Embedded links
can also be indices. [Work graph records](../vendor/vrx/src/work/graph/state.h)
embed one-based links. Both callers keep their operation payloads in
separate arrays. Compile-time specialization can work
with either embedded or external state.

In [16.3](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-scheduling.md#grouping-comparison) the scan needed
only the next span in an existing order. An external `order[k]` selected
`spans[order[k]]` without moving the inputs. Building it solely for
grouping added a write and a read per run. Indexing the ends of explicit
record spans can avoid rediscovering gaps on another pass over the
same order. Work already has an operation order and can scan records
directly within each operation.

If a future operation needs relinking, compare an external `next[i]` with an
embedded `spans[i].next` of the same index width. Keep [borrowed inputs](../vendor/vrx/WORK.md#input-and-ownership)
immutable.

### What early grouping saved

The [9.6 resident materials comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#permanent-external-comparisons) has [one render group](../benchmarks/external/graph.h). There is only one possible group schedule. [Grouping in the producer](../benchmarks/external/draws.h) reduced 10,000 T1 packets to 256 and 800,000 packet bytes to 20,480. Both paths still processed 10,000 instances, issued 256 draws and uploaded 800,000 bytes.

| Native Vulkan on RTX 5080 | Compile µs, ordinary → grouped | GPU µs, ordinary → grouped | Host FPS, ordinary → grouped |
|---|---:|---:|---:|
| Explicit | 115.7 → 13.1 | 43.4 → 43.5 | 2,305 → 5,174 |
| Fresh graph | 792.2 → 44.2 | 43.3 → 43.5 | 844 → 4,398 |
| Reused plan | 681.5 → 37.5 | 43.4 → 43.4 | 937 → 4,553 |

From the [archived graph trials](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-9/integrated/graphs/summary.csv.gz), select `phase=time`, `api=vrx-vulkan`, `scene=materials`, modes `resident` and `binned`, variants `slices`, `fresh` and `plan`. Take the median across both orders of each 101-frame window's stage P50 and host FPS through final drain. See the [build and timing method](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#what-was-measured).

The [producer](../benchmarks/external/sdl.c) can repack matrices and renumber inputs because these shaders do not observe logical IDs. [Clustered asteroids](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/external.md#grouping-before-recording) already have long runs and can lose the saving to packing. In [9B.2](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping.md#hashed-materials), a compact header and 12-byte members retained all 10,000 original selections in 143,144 B of T1. The [singleton experiment](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping.md#separating-reordering-from-draw-reduction) also found a benefit from fewer binding changes at a fixed call count. Preserve the order proof separately from the cost comparison. The [disabled plan cost](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping.md#disabled-costs) argues against putting the prototype in every recording path.

### Ordering and grouping laws

| Established idea | Application and limit |
|---|---|
| [Mazurkiewicz traces](https://www.csa.iisc.ac.in/~deepakd/atc-common/wolfgang-aat.pdf#page=166) describe equivalent sequences under adjacent swaps of independent actions. | Derive independence from declared access ranges, versions, effects and [phase order](../vendor/vrx/README.md#ordering-and-reference-execution). Equal materials prove neither independence nor permission to batch. Preserve depth and sequence ties, painter order and interval boundaries. |
| [List homomorphisms](https://www.infosun.fim.uni-passau.de/publications/docs/GL00acta.pdf#page=9) allow independent work on pieces of a sequence. | Let `G` collect ordered lists by key. For consecutive ranges of the required order, `G(X ++ Y) = G(X) ⊕ G(Y)`, where `⊕` concatenates corresponding lists. This is associative. Interleaved workers must merge by the required order. Emitting each key once also requires legal contiguity and [draw compatibility](../vendor/vrx/README.md#draw-contract) within device limits. |
| [Eager and lazy aggregation](https://www.vldb.org/conf/1995/P345.PDF) move grouping across other query operations when semantics permit. | Compare factoring common draw state before recording with [sorting](../vendor/vrx/src/rendering/compiler/sort.c) and [batching](../vendor/vrx/src/rendering/compiler/batch.c) after recording. Expanding a compact group must recover the ordered instances, multiplicity, payload selection and any shader-visible IDs. |
| [Incremental view maintenance](https://www.vldb.org/conf/1991/P577.PDF) updates a derived relation from changes to its inputs. | Maintain [ordered occurrences per view](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contraction.md#ordered-views-after-edits). An equal-valued replacement still retracts the old source. Visibility and depth can change independently of the description table. Charge [Flecs extraction and revision retention](../TODO.md#flecs-extraction-and-revision-costs) separately. |

### Contiguous blocks in a dependency graph

For a fixed DAG, a partition admits a topological order with every block contiguous **if and only if its quotient graph is acyclic**. A contiguous execution orders the blocks. Conversely, topologically order the quotient and expand each block in an internal topological order. If A₁ must precede B and B must precede A₂, contracting the two A operations creates a cycle. See [acyclic DAG partitioning](https://people.bordeaux.inria.fr/julien.herrmann/pub/conf/ccgrid2017.pdf).

With adjacency matrix `A` and one block membership per row of `P`, the quotient is `Pᵀ A P` over the Boolean semiring (OR and AND) with the diagonal cleared. [GraphBLAS](https://graphblas.org/) describes how to express graph operations in sparse linear algebra. The [three-way check](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contraction.md#three-independent-checks) enumerated every subset of edges `i → j` with `i < j` and every partition through five vertices. Permutations, sparse contraction and Boolean multiplication agreed on 34,571 feasible pairs out of 54,253. Two disjoint edges can force opposite orders between blocks even when either block alone can stay together.

VRX [finds live producers](../vendor/vrx/README.md#dependencies-and-liveness) by following data dependencies from outputs and effects. Preserve ordering paths across culled groups and add hazards for shared storage before testing blocks. A feasible order can differ from VRX's smallest-ready-ID schedule. [Physical pass merging](../vendor/vrx/README.md#physical-render-passes) also requires compatible attachment actions and retains each logical group's validation boundary.

## Scheduling and pass merging

- [Granite’s render graph design](https://themaister.net/blog/2017/08/15/render-graphs-and-vulkan-a-deep-dive/) and [`RenderGraph::reorder_passes`](https://github.com/Themaister/Granite/blob/master/renderer/render_graph.cpp) consider prerequisites of a later merge candidate before scheduling the first pass. Scheduling shadows before the G-buffer can leave lighting adjacent. For the [Flecs example](../examples/flecs_render_graph/src/graph.c), the [fixed-ID check](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contraction.md#renderer-counterexamples) found that generating arrows first permits a single pass. The scene-first schedule puts the dispatch between the renders.
- [AMD RPS](https://gpuopen.com/learn/rps_1_0/) weighs barrier batching and memory use when scheduling. Moving a producer earlier can lengthen the lifetime of its output. The [pass adjacency experiment](../TODO.md#pass-adjacency) isolates scheduling from merging and measures both costs.
- The [Khronos subpass sample](https://docs.vulkan.org/samples/latest/samples/performance/subpasses/README.html) uses tile counters on a Mali-G76 with a deferred renderer. That result depends on attachment formats and tile storage. Count passes and load/store actions separately from measured device traffic on SDL GPU and native Vulkan.
- [Vulkan synchronization rules](https://docs.vulkan.org/spec/latest/chapters/synchronization.html) require dependencies beyond submission order for memory hazards. VRX [plan stage masks](../vendor/vrx/README.md#reusable-execution-plans) describe conservative dependencies. Check actual barriers on replay for each candidate order.

## Resource lifetimes and binding

- [Frostbite FrameGraph, GDC 2017](https://gdcvault.com/play/1024045/FrameGraph-Extensible-Rendering-Architecture-in) models passes and resources together. [Filament’s frame graph](https://github.com/google/filament/blob/main/filament/src/fg/FrameGraph.cpp) culls unused work before computing first and last users. [Unreal RDG](https://dev.epicgames.com/documentation/en-us/unreal-engine/render-dependency-graph-in-unreal-engine) uses transient lifetimes for aliasing. In [8.3](../TODO-DONE.md#83-transient-resource-ownership-and-pooling), compare the live intervals within each schedule with the capacity still held by earlier submissions.
- [SDL GPU cycling](https://wiki.libsdl.org/SDL3/CategoryGPU) can rotate the internal resource behind a handle. Test partial writes and delayed completion before relying on old bytes or counting a resource as reusable.
- [Princeton’s interval sweep](https://algs4.cs.princeton.edu/93intersection/IntervalIntersection.java.html) visits endpoints in order. [Plan binding](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#binding) compares an offset scan like [VRX’s graph analysis](../vendor/vrx/src/rendering/constraints/dependencies.c) with pairwise tests within a backing. VRX byte ranges are half-open. Adjacent reservations are disjoint, and the legality of overlaps depends on the declared slots.

## Draw preparation and reuse

- [bgfx view modes](https://bkaradzic.github.io/bgfx/internals.html) order draws within views. The [VRX comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/placement.md#native-vrx-and-bgfx) uses sequential views, which preserve submission order. [Bevy’s phase items](https://docs.rs/bevy/latest/bevy/render/render_phase/trait.PhaseItem.html) distinguish batchable bins from individually sorted items. Compare producer grouping separately and preserve painter’s order where required.
- [Unreal’s mesh drawing pipeline](https://dev.epicgames.com/documentation/unreal-engine/mesh-drawing-pipeline-in-unreal-engine?lang=en-US) caches draw preparation for stable meshes. VRX plans reuse a schedule while still binding frame inputs. [8B](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#holding-the-plan-fixed) holds the plan fixed to measure the additional value of retaining descriptions as the number and distribution of edits change.

## GPU-generated work

- **Indirect draws** — The [Khronos multi-draw indirect sample](https://docs.vulkan.org/samples/latest/samples/performance/multi_draw_indirect/README.html) packs geometry into common buffers and varies instance counts with CPU or GPU visibility. Match packing, shader-visible IDs and device capabilities in [9](../TODO-DONE.md#9-add-gpu-driven-rendering-incrementally) before comparing broader designs such as [The Forge’s visibility buffer](https://github.com/ConfettiFX/The-Forge).
- **Indexed command counts** — [Vulkan device count and maximum](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdDrawIndexedIndirectCount.html), [device limits](https://docs.vulkan.org/spec/latest/chapters/limits.html), [SDL packed calls](https://wiki.libsdl.org/SDL3/SDL_DrawGPUIndexedPrimitivesIndirect) and [first-instance portability](https://wiki.libsdl.org/SDL3/SDL_GPUIndexedIndirectDrawCommand). Check enabled features on the actual device. A fixed SDL call can expand internally. Keep nonzero first instance specific to tested shader semantics.
- **[Device-generated commands](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_device_generated_commands.html)** — Check [enabled features](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceDeviceGeneratedCommandsFeaturesEXT.html) and [stage masks and limits](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceDeviceGeneratedCommandsPropertiesEXT.html) separately.
  A [pipeline execution set](https://docs.vulkan.org/refpages/latest/refpages/source/VkIndirectExecutionSetPipelineInfoEXT.html) excludes dynamic buffer descriptors. [Updates](https://docs.vulkan.org/refpages/latest/refpages/source/vkUpdateIndirectExecutionSetPipelineEXT.html) constrain pipeline state and interfaces.
  Check [token layout](https://docs.vulkan.org/refpages/latest/refpages/source/VkIndirectCommandsLayoutCreateInfoEXT.html), [index input modes](https://docs.vulkan.org/refpages/latest/refpages/source/VkIndirectCommandsIndexBufferTokenEXT.html), [count records](https://docs.vulkan.org/refpages/latest/refpages/source/VkDrawIndirectCountIndirectCommandEXT.html), [preprocessing limits](https://docs.vulkan.org/refpages/latest/refpages/source/VkGeneratedCommandsMemoryRequirementsInfoEXT.html) and [execution requirements](https://docs.vulkan.org/refpages/latest/refpages/source/VkGeneratedCommandsInfoEXT.html) for each path.
  [Execution](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdExecuteGeneratedCommandsEXT.html) requires the initial execution set state to be bound. The [untimed controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated-state.md#matched-groups) use implicit preprocessing and a fresh allocation per execution.
  [Explicit preprocessing](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdPreprocessGeneratedCommandsEXT.html) snapshots a recording command buffer. Match the execution state and inputs, synchronize [preprocessing writes with indirect reads](https://docs.vulkan.org/spec/latest/chapters/device_generated_commands/generatedcommands.html) and retain scratch through execution. Check [DrawIndex](https://docs.vulkan.org/refpages/latest/refpages/source/DrawIndex.html) separately from logical IDs and instance indices.
  The Vulkan 1.3 profile requires [dynamically uniform indices into push constants](https://docs.vulkan.org/refpages/latest/refpages/source/RuntimeSpirv.html). Use storage for requests indexed by invocation within a workgroup.
- **GPU Work Graphs** — [Direct3D 12 programming model](https://devblogs.microsoft.com/directx/d3d12-work-graphs/), [Vulkan execution and ordering rules](https://docs.vulkan.org/spec/latest/chapters/executiongraphs.html), [Vulkan extension status](https://docs.vulkan.org/refpages/latest/refpages/source/VK_AMDX_shader_enqueue.html)
- **Comparison methods** — [AMD compute rasterizer sample](https://gpuopen.com/learn/work_graphs_learning_sample/) compares node dispatch strategies with both monolithic and multipass indirect execution.
