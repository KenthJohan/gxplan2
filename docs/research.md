# VRX design references

These sources inform the [implementation roadmap](../TODO.md). The [engineering findings](engineering-findings.md) summarize what VRX has measured.

## Compiler contracts and validation

| Principle and source | Application to VRX |
|---|---|
| [Halide, SIGGRAPH 2012](https://people.csail.mit.edu/jrk/halide12/) separates the definition of a feed-forward image pipeline from its execution order and storage. | One set of declarations can support several schedules. VRX must also preserve strict order, observable effects and reads of old values across overwrites. |
| [LLVM MemorySSA](https://llvm.org/docs/MemorySSA.html) links memory definitions and uses. Each definition versions the entire memory state. | VRX tracks ranges explicitly. A partial write inherits only uncovered regions. Following the entire predecessor would retain unnecessary work and extend [lifetimes](benchmarks/plans.md#plan-and-lifetime-checks). |
| [Pnueli, Siegel and Shtrichman, ICALP 1998](https://cs.nyu.edu/home/people/in_memoriam/pnueli/transval-icalp98.html) validate individual compiler translations against their source. | VRX checks selected properties of T2 against independent draw data. The [matrix exchange](benchmarks/dynamic-lists.md#array-transform-validation) shows why the value at each draw matters even when the stream is well formed. These checks cover only part of program equivalence. |

## Scheduling and pass merging

- [Granite’s render graph design](https://themaister.net/blog/2017/08/15/render-graphs-and-vulkan-a-deep-dive/) and [`RenderGraph::reorder_passes`](https://github.com/Themaister/Granite/blob/master/renderer/render_graph.cpp) consider prerequisites of a later merge candidate before scheduling the first pass. Scheduling shadows before the G-buffer can leave lighting adjacent. In the [Flecs example](../examples/flecs_render_graph/src/graph.c), generating arrows before drawing the scene could leave the overlay adjacent. Once the scene runs first, the overlay still has to wait for the arrows.
- [AMD RPS](https://gpuopen.com/learn/rps_1_0/) weighs barrier batching and memory use when scheduling. Moving a producer earlier can lengthen the lifetime of its output. The [VRX experiment](../TODO.md#follow-up-from-822) isolates scheduling from merging and measures both costs.
- The [Khronos subpass sample](https://docs.vulkan.org/samples/latest/samples/performance/subpasses/README.html) uses tile counters on a Mali-G76 with a deferred renderer. That result depends on attachment formats and tile storage. Count passes and load/store actions separately from measured device traffic on SDL GPU and native Vulkan.
- [Vulkan synchronization rules](https://docs.vulkan.org/spec/latest/chapters/synchronization.html) require dependencies beyond submission order for memory hazards. VRX [plan stage masks](../vendor/vrx/README.md#reusable-execution-plans) describe conservative dependencies. Check actual barriers on replay for each candidate order.

## Resource lifetimes and binding

- [Frostbite FrameGraph, GDC 2017](https://gdcvault.com/play/1024045/FrameGraph-Extensible-Rendering-Architecture-in) models passes and resources together. [Filament’s frame graph](https://github.com/google/filament/blob/main/filament/src/fg/FrameGraph.cpp) culls unused work before computing first and last users. [Unreal RDG](https://dev.epicgames.com/documentation/en-us/unreal-engine/render-dependency-graph-in-unreal-engine) uses transient lifetimes for aliasing. In [8.3](../TODO-DONE.md#83-transient-resource-ownership-and-pooling), compare the live intervals within each schedule with the capacity still held by earlier submissions.
- [SDL GPU cycling](https://wiki.libsdl.org/SDL3/CategoryGPU) can rotate the internal resource behind a handle. Test partial writes and delayed completion before relying on old bytes or counting a resource as reusable.
- [Princeton’s interval sweep](https://algs4.cs.princeton.edu/93intersection/IntervalIntersection.java.html) visits endpoints in order. [Plan binding](benchmarks/elements.md#binding) compares an offset scan like [VRX’s graph analysis](../vendor/vrx/src/graph/dependencies.c) with pairwise tests within a backing. VRX byte ranges are half-open. Adjacent reservations are disjoint, and the legality of overlaps depends on the declared slots.

## Draw preparation and reuse

- [bgfx view modes](https://bkaradzic.github.io/bgfx/internals.html) order draws within views. The [VRX comparison](benchmarks/placement.md#native-vrx-and-bgfx) uses sequential views, which preserve submission order. [Bevy’s phase items](https://docs.rs/bevy/latest/bevy/render/render_phase/trait.PhaseItem.html) distinguish batchable bins from individually sorted items. Compare producer grouping separately and preserve painter’s order where required.
- [Unreal’s mesh drawing pipeline](https://dev.epicgames.com/documentation/unreal-engine/mesh-drawing-pipeline-in-unreal-engine?lang=en-US) caches draw preparation for stable meshes. VRX plans reuse a schedule while still binding frame inputs. [8B](benchmarks/elements.md#holding-the-plan-fixed) holds the plan fixed to measure the additional value of retaining descriptions as the number and distribution of edits change.

## GPU-generated work

- **Indirect draws** — The [Khronos multi-draw indirect sample](https://docs.vulkan.org/samples/latest/samples/performance/multi_draw_indirect/README.html) packs geometry into common buffers and varies instance counts with CPU or GPU visibility. Match packing, shader-visible IDs and device capabilities in [9](../TODO-DONE.md#9-add-gpu-driven-rendering-incrementally) before comparing broader designs such as [The Forge’s visibility buffer](https://github.com/ConfettiFX/The-Forge).
- **Indexed command counts** — [Vulkan device count and maximum](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdDrawIndexedIndirectCount.html), [device limits](https://docs.vulkan.org/spec/latest/chapters/limits.html), [SDL packed calls](https://wiki.libsdl.org/SDL3/SDL_DrawGPUIndexedPrimitivesIndirect) and [first-instance portability](https://wiki.libsdl.org/SDL3/SDL_GPUIndexedIndirectDrawCommand). Check enabled features on the actual device. A fixed SDL call can expand internally. Keep nonzero first instance specific to tested shader semantics.
- **Device-generated commands** — [Vulkan command layouts, execution sets and preprocessing](https://docs.vulkan.org/refpages/latest/refpages/source/VK_EXT_device_generated_commands.html)
- **GPU Work Graphs** — [Direct3D 12 programming model](https://devblogs.microsoft.com/directx/d3d12-work-graphs/), [Vulkan execution and ordering rules](https://docs.vulkan.org/spec/latest/chapters/executiongraphs.html), [Vulkan extension status](https://docs.vulkan.org/refpages/latest/refpages/source/VK_AMDX_shader_enqueue.html)
- **Comparison methods** — [AMD compute rasterizer sample](https://gpuopen.com/learn/work_graphs_learning_sample/) compares node dispatch strategies with both monolithic and multipass indirect execution.
