# VRX storage inventory at 8C

This is a snapshot of `vendor/vrx/include/` and `vendor/vrx/src/` at `24470ed`. The [8D archive](../TODO-DONE.md#8d-consolidate-internal-data-structures) records subsequent changes. The [library contracts](../vendor/vrx/README.md) and [frame lifecycle](architecture.md#current-frame-lifecycle) define observable behavior.

**Thirteen arrays can share reservation logic.** Each has one owner that can replace the allocation before using it. Other storage has additional constraints such as stable addresses, coupled capacities, ordered publication or GPU completion. Those constraints determine what can be shared.

The [8C selection experiment](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/temporal.md#decision) left the production trees unchanged. Its [test support](../vendor/vrx/tests/support/temporal.h) compares two requests directly, keeps one pending update and tracks readers and writers in fixed flight slots. It introduced no production queue, heap or retained-version store.

## Array reservations

These are 13 of the 19 direct `realloc` sites. All capacities below count elements. A successful resize may move the array. Callers must finish using old views before growth and derive new ones afterward. Counts describe live elements and can reset independently of capacity.

### Six arrays that double

| Site and field | Element | First capacity | Owner and lifetime |
|---|---|---:|---|
| [batch.c](../vendor/vrx/src/rendering/compiler/batch.c) `phase->batches` | `vrx_batch_t` | 8 | One phase owns a batch span. The command list retains each phase's capacity across compiles. |
| [coalesce.c](../vendor/vrx/src/rendering/compiler/coalesce.c) `copies->commands` | `vrx_t2cmd_upload_buffer_t` | 8 | The list retains physical upload commands separately from logical requests. |
| [graph.c](../vendor/vrx/src/rendering/constraints/projection.c) `g->arcs` | `vrx_arc_t` | 16 | Analysis owns one-based adjacency indices. Root selection rewinds appended arcs and restores both heads. |
| [dependencies.c](../vendor/vrx/src/rendering/constraints/dependencies.c) `c->pairs` | `reuse_t` | 8 | Storage analysis compacts unresolved conflicts in place and frees the array after each root choice. |
| [lifetimes.c](../vendor/vrx/src/rendering/constraints/lifetimes.c) `s->spans` | `span_t` | 16 | The sweep reuses the sorted prefix as a max-heap and frees scratch after lifetime analysis. |
| [lifetimes.c](../vendor/vrx/src/rendering/constraints/lifetimes.c) `s->items` | `vrx_lifetime_t` | 8 | The sweep transfers its output to the published graph. Graph destruction releases it. |

### Seven arrays that reserve a known count

Each grows to the requested count only at a new peak. The [upload plan](../vendor/vrx/src/rendering/resources/upload.h) retains the first four until [ring teardown](../vendor/vrx/src/rendering/resources/frame_allocator.c). These snapshots let [submission validation](../vendor/vrx/src/rendering/backend/validate.c) check T2 independently. A later failure can roll back live counts while retaining capacity already acquired.

| Site and field | Element | Required capacity |
|---|---|---|
| [instances.c](../vendor/vrx/src/rendering/compiler/instances.c) `plan->selections` | `vrx_selection_t` | Scheduled packet count when indexed tables exist. Only indexed selections become live. |
| [instances.c](../vendor/vrx/src/rendering/compiler/instances.c) `plan->draws` | `vrx_frozen_draw_t` | Emitted graph draws after batching and splitting. |
| [instances.c](../vendor/vrx/src/rendering/compiler/instances.c) `plan->models` | `float[16]` | Emitted graph draws minus indexed tables, including repeated matrices. |
| [compiler/graph.c](../vendor/vrx/src/rendering/compiler/lower.c) `plan->operations` | `vrx_operation_t` | Live graph steps including copies and dispatches. |
| [schedule.c](../vendor/vrx/src/rendering/compiler/schedule.c) `s->offsets` | `uint32_t` | Declared phases or graph groups plus one end offset, retained by the command list. |
| [encoder.c](../vendor/vrx/src/rendering/recording/encoder.c) `r->phases` | `vrx_phase_desc_t` | Total explicit phases across passes, retained until frame teardown. |
| [transient.c](../vendor/vrx/src/rendering/resources/transient.c) `f->bindings` | `vrx_transient_binding_t` | Declared transient slots including culled slots, retained by each frame slot independently of native objects. |

The six doubling capacities use `size_t`. The seven exact capacities use `uint32_t`, even where callers compute the request in `size_t`. The byte size and the stored element count must both fit.

## Specialized resizes

| Remaining site | Why the owner controls resizing |
|---|---|
| [compile.c](../vendor/vrx/src/rendering/compiler/compile.c) `w->phases` | Each phase owns a reusable batch array. Zero only the new suffix and free all nested arrays at list teardown. |
| [compiler/graph.c](../vendor/vrx/src/rendering/compiler/lower.c) `s->graph_passes` and `s->graph_phases` (two sites) | The first pointer can move before the second allocation succeeds. Publish the shared `graph_capacity` only after both succeed. |
| [emit.c](../vendor/vrx/src/rendering/compiler/emit.c) `list->buffer` | T2 uses byte offsets. Inline writes grow from 256 B. Parallel emission sizes the stream before assigning bounded, disjoint writers. |
| [recording/graph.c](../vendor/vrx/src/rendering/recording/declarations.c) `r->joined` | One block backs multiple aligned views. The recording retains peak capacity until frame teardown. |
| [graph/graph.c](../vendor/vrx/src/rendering/constraints/projection.c) `deps` | Graph publication shrinks the array after sorting pairs and folding their reason bits. |

The [schedule](../vendor/vrx/src/rendering/compiler/schedule.c) also replaces `entries` and `scratch` together using two fresh `malloc` calls. It keeps both old arrays until both new allocations succeed. [Sorting](../vendor/vrx/src/rendering/compiler/sort.c) can exchange the two spans and store interval proofs in spent scratch entries.

## Joined recordings

[Fresh recording and plan reuse](../vendor/vrx/src/rendering/recording/declarations.c) calculate bytes and bind pointers separately. Both clear the active bytes on each join. All views into the [joined block](../vendor/vrx/src/rendering/recording/declarations.h) expire on the next join, even if capacity suffices. The column order at 8C is shown below.

```text
Fresh    header | work names | version names | devices | work | renders | versions
                | array pointers | passes | edges | roots | accesses | dispatches
Plan     header | devices | renders | versions | array pointers | scratch
                | transient inputs if needed
```

In the plan path [alias sorting and operand resolution](../vendor/vrx/src/rendering/compiler/instantiate.c) use scratch at different times. Its size is the larger of two `uint32_t` indices per version and the largest single group's operand array. When the schedule has transients, the final column holds one input per version. Measure block growth separately from allocations inside binding.

**8D.3 estimate.** Each declared work group reserves a 160 B render input and an 88 B device input on x86-64, including groups later culled. A union selected by work kind would occupy 160 B at 8 B alignment. That removes 88 B per declared group regardless of draw count, but increases the stride for device-only traversal. Actual retained capacity depends on earlier peaks. See the [measured comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/payloads.md) for the later layout and the changes to these 8C consumers.

| Consumer | Dependency on the layout |
|---|---|
| [Recording](../vendor/vrx/src/rendering/recording/declarations.c) and [logical expansion](../vendor/vrx/src/rendering/recording/logical.c) | Resolve selected draws, link render inputs, validate passes and enumerate reads by declaration index. |
| [Compilation](../vendor/vrx/src/rendering/compiler/compile.c), [binding](../vendor/vrx/src/rendering/compiler/instantiate.c) and [lowering](../vendor/vrx/src/rendering/compiler/lower.c) | Read the matching payload for named diagnostics, operand checks, draw counts and device commands. |
| [Asteroid controls](../benchmarks/vrx/gpu/asteroids/controls.c) and [binding variants](../benchmarks/vrx/gpu/graph/variants.py) | The first indexes both columns directly. The second matches the literal expression `s->renders + i` when generating a diagnostic build. |
| [Graph audit](../benchmarks/vrx/gpu/graph/audit.h) and [interval probes](../benchmarks/vrx/gpu/graph/intervals.h) | Report retained capacities separately from active bytes. Check the [working tree](../benchmarks/vrx/gpu/graph/README.md#working-tree-verification) and [binding controls](../benchmarks/vrx/gpu/graph/README.md#binding-controls) when changing layout. |

## Other storage and ownership

| Storage | Growth, address stability and retirement |
|---|---|
| [Logical declarations](../vendor/vrx/include/vrx/vrx_logical.h) and [names](../vendor/vrx/src/rendering/recording/logical.c) | Standalone expansion borrows declarations and owns sorted ID indices, groups and access arrays. Keep inputs stable through logical release. Dense lookup and binary search preserve declaration indices. |
| [Workers and T1](../vendor/vrx/src/rendering/recording/packet.h) | The recording owns a fixed pass lookup, 64 B aligned workers and fixed byte arenas. Packet references point to a 16 B header followed by a 64 B indexed or 120 B array payload. Addresses stay stable through sealed retries. |
| [Graph logs](../vendor/vrx/src/rendering/recording/declarations.c) | First graph begin allocates a log per worker. Draw selections grow from the front while linked events and variable copies grow from the back. Reset at begin and free with the frame. |
| [Graph uses](../vendor/vrx/src/rendering/constraints/dependencies.c) | Dense version results link into a fixed use array and individually allocated inherited fragments and roots. Links need stable addresses through analysis. A cleanup chain releases fragments together. The [earlier scratch study](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph.md#scratch-ownership) used whole versions without terminal roots and exercised no inherited fragments. |
| [Graph order](../vendor/vrx/src/rendering/constraints/projection.c) and [lifetimes](../vendor/vrx/src/rendering/constraints/lifetimes.c) | Analysis reuses dense queue storage for traversal, a smallest-ready-ID heap and inverse live steps. The lifetime sweep needs a distinct latest-reader heap. Both reuse existing memory. |
| [Inspection](../vendor/vrx/include/vrx/vrx_graph.h) and [execution](../vendor/vrx/src/rendering/constraints/projection.h) | Inspection stores ordered group pointers, dependencies and lifetime ranges. Compact execution stores step indices and copy cuts. Plans keep both projections per root choice. |
| [Execution plans](../vendor/vrx/src/rendering/compiler/execution.c) | Stable linked blocks own copied declarations and strings. Each revision owns schedules, slot representatives and chained read indices. Check role, version and containment even for culled groups. The final reference releases the revision. |
| [Element revisions](../vendor/vrx/src/rendering/recording/elements.c) | Each directory entry references a 64-slot copy-on-write page and carries a change mask. Readers retain immutable directories. A page survives until its last directory releases it. Slot identity includes generation. |
| [Compile jobs](../vendor/vrx/src/rendering/compiler/plan.h) and [emission](../vendor/vrx/src/rendering/compiler/emit.c) | Up to eight jobs use bounded results, cuts and writers. Join all started jobs before publication or rollback. |
| [Frame allocation](../vendor/vrx/src/rendering/resources/frame_allocator.c) and [coverage](../vendor/vrx/src/rendering/resources/upload.c) | Three fenced slots use bounded mappings. Paired staging and destination claims, the request log, owner indices, useful ranges and optional stable permutations preserve upload identity. Compiler rollback restores the producer prefix. |
| [Buffers](../vendor/vrx/src/rendering/resources/registry.c) and [bindings](../vendor/vrx/src/rendering/resources/bindings.h) | The buffer registry has 32 slots including three frame buffers. Pipelines, materials and compute share a 256-slot pool design. Recording pins protect live objects. Pending submission references survive handle reuse until completion. |
| [Transients](../vendor/vrx/src/rendering/resources/transient.c) | Up to 224 logical slots use bounded lane and assignment arrays. Per-frame-slot native pools use best fit and can retain capacity after retirement. Reuse respects physical pass boundaries and exported lifetimes. |
| [Renderer](../vendor/vrx/src/rendering/renderer.c) and [submission](../vendor/vrx/src/rendering/backend/submit.c) | The managed renderer owns the frame, command list and registrations. Validated bindings and pending slots distinguish cancellation, skipped work and submitted work requiring completion. |
| [SDL GPU](../vendor/vrx/src/rendering/backend/sdlgpu/internal.h) and [Vulkan](../vendor/vrx/src/rendering/backend/vulkan/internal.h) | Native owners manage setup, borrowed views, mappings and fences per slot. Vulkan descriptor caches follow submission, command pools follow slot reuse and presentation semaphores follow swapchain images. |

## Type and allocation census

The [type index](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-8d/types-24470ed.csv) lists definitions by source path and line at `24470ed`. The 86 production files contain 216 named records (98 in public headers and 118 in the implementation), six nested records, 44 enums, four ID aliases and two callback typedefs. Anonymous enums use their first constant as a label. Tests, benchmarks, forward declarations and external types are excluded.

Record sizes and alignments are in bytes from Clang 19 on x86-64 Linux, using GNU C11 and the VRX include directory. Flexible array tails and pointed-to storage are excluded. Sizes describe this build only. Use `sizeof` and `_Alignof` for the target build.

The 85 direct host allocation sites comprise 52 `calloc`, 13 `malloc`, 19 `realloc` and one `posix_memalign`. These counts describe source locations. Runtime frequency, retained bytes and native allocations require separate measurements. Recheck the sites from the repository root with the following command.

```sh
git grep -nE '\b(calloc|malloc|realloc|posix_memalign)[[:space:]]*\(' 24470ed -- vendor/vrx/src
```
