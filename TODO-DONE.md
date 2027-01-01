# VRX completed work

[Active roadmap](TODO.md) · [Engineering findings](docs/engineering-findings.md) · [Benchmark index](docs/benchmarks.md)

[Restore the historical reports, tools and raw measurements](docs/benchmarks.md#restore-the-archive)
before repeating a historical command. Use the [current baseline](docs/benchmarks/baseline.md)
for new comparisons.

Each entry below records a verified scope. To audit the original tasks, verification logs and exceptions through 6G.4, use `git show 6c40f85:TODO.md` for Milestone 6 and `git show 6c40f85:TODO-DONE.md` for Milestones 1–5. The revisions below identify the implementation commits.

## 24 VRX source layout and APIs

Verified 2027-01-01 on `work-model` from `7d3d8c2` through the working tree above `038d028`.
[Source layout](#241-organize-sources-by-responsibility) ·
[Private names](#242-name-functions-for-the-work-they-perform) ·
[Public API](#243-simplify-the-public-api) ·
[Closure report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/public-api.md)

The [package layout](docs/architecture.md#package-layout) and calls now
express [Milestone 23 ownership](docs/work-graph-compilation.md#target-ownership).
One VRX archive includes independently compilable C11 Work. Work owns the
graph lifecycle and fixed-order scheduler. Rendering supplies constraints
and lowers the schedule to commands. Frames borrow the selected schedule
from a retained plan revision.
No forwarding interfaces, scheduling changes or new performance study.

All [package](TODO.md#package-checks) and [renderer checks](TODO.md#shared-renderer-checks)
passed. The [standard smoke](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/public-api.md#standard-smoke-comparison)
matched all 32 previous CPU cases on outputs and memory. Short timings
cannot resolve the [earlier throughput losses](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-closure.md#limits-and-repeated-losses).

## 24.3 Simplify the public API

Verified 2027-01-01 on `work-model` with local changes above `038d028c8d03e7b3a4b41a91f56a008ed845ba69`.
[Parent](#24-vrx-source-layout-and-apis) · [Work ownership](vendor/vrx/WORK.md#input-and-ownership) ·
[Renderer migration](vendor/vrx/README.md#public-api-migration) ·
[Checks and controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-24/api/checks.txt)

`work_plan_fini` clears the caller's plan. `vrx_plan_frame_acquire` pairs
with frame release independently of revision release. The renderer begins
graphs and plan choices, submits and cancels. Workers record roots and draws.
One four-argument `vrx_frame_compile` accepts a borrowed executor or `NULL`.
Command lists start zeroed and reuse capacity until `vrx_t2cmd_list_fini`.
Updated all live callers, installed headers, probes, guides and diagrams.
Replaced ten public functions with five. No aliases. Rebuild all callers.

GCC and Clang isolation and the archive passed. [Controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/public-api.md#caller-audit)
matched 19,441 Work calls, 994 projections, six command reports and both
device audit paths. Checked executor rejection, rollback and byte-identical
retry. SDL GPU and Vulkan, both placement devices, examples, Flecs, lint
and standard smoke passed. Historical controls retain their pinned APIs.

## 24.2 Name functions for the work they perform

Verified 2027-01-01 on `work-model` against `6897fb1351f0e0e75cbf2badd0411f1499067bb0`.
[Parent](#24-vrx-source-layout-and-apis) · [Caller audit](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-closure.md#ownership-and-deletions) ·
[Driver hooks](docs/work-graph-compilation.md#implemented-private-interface) ·
[Checks and controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-24/names/checks.txt)

[Work](vendor/vrx/src/work/compiler/prepare.c) uses `work_prepare_schedule`
and `work_find_operation_rank`. Rendering separates
[`vrx_recording_join_inputs`](vendor/vrx/src/rendering/recording/declarations.c),
[`vrx_build_render_projections` and `vrx_build_compact_schedule`](vendor/vrx/src/rendering/constraints/projection.c)
from [`vrx_lower_graph_schedule`](vendor/vrx/src/rendering/compiler/lower.c).
Named callbacks by action and updated callers, tests, linker probes and
benchmark builders. Pinned controls retain their original hooks. No aliases
or public API changes.

Portable Work, inspection, fresh frames and all plan choices use one
`work_graph_compile`. [Reuse counters](vendor/vrx/tests/reuse.c) verified one
declaration pass per plan, one projection per choice and no graph rebuild
on reused frames. GCC and Clang C11 isolation, the single archive, non-device
suite and models passed. Matched 19,441 Work calls, 994 projections and all
six headless reports. No device or timing study. At this step
[24.3](#243-simplify-the-public-api) remained open.

## 24.1 Organize sources by responsibility

Verified 2027-01-01 on `work-model` against `7d3d8c255c6072f8ac1ff3dba352bd5cc7c5e308`.
[Parent](#24-vrx-source-layout-and-apis) · [Package layout](docs/architecture.md#package-layout) ·
[Work](vendor/vrx/WORK.md#build-and-test) · [Rendering](vendor/vrx/README.md) ·
[Checks and controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-24/layout/checks.txt)

Moved 78 files, including all four former `graph.c` units and their private
contracts. Rendering uses only Work's graph and scheduling headers. The
portable compiler has no rendering or core dependency. Migrated test
variants, build inputs, benchmark runners, source links and diagrams.
No forwarding headers, function renames or public API changes.

Clean GCC and Clang C11 builds, the single Bake archive and Work-only link,
the non-device renderer suite, models and both headless targets passed.
Matched the [Milestone 23 controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-closure.md#caller-verification)
for 19,441 calls, 994 projections and six command reports. No device or timing
study. At this step [private renaming](#242-name-functions-for-the-work-they-perform)
and the public API were still open.

## 23 Work graph compilation consolidation

Verified 2027-01-01 on `work-model`. Original control `ea437e334429be8ad7091dcfe276a11300f74ffb`.
Implementation through `fb37504313eadb4b9e0a217daab655cb114e6e00`.
[Authoritative design](docs/work-graph-compilation.md) ·
[State](#231-move-graph-state-into-work) ·
[Portable driver](#232-make-portable-work-use-the-complete-driver) ·
[Renderer adoption](#233-replace-the-renderer-graph-compiler) ·
[Closure](#234-close-the-migration)

Required sole Work ownership of graph state, projection, ordering,
rollback and retry. Both independent drivers were removed. The shared
[Milestone 22 scheduler](#move-production-batch-scheduling-into-work)
remains in production. Public plans and effects, exact renderer
diagnostics and command streams matched. The independent C11 compiler,
reference and GPU-free reasoning remain available. No public API change.

## 23.4 Close the migration

Verified 2027-01-01 above `fb37504`. Documentation and evidence only.
[Parent](#23-work-graph-compilation-consolidation) ·
[Exit criteria and stopping rule](docs/work-graph-compilation.md#4-close-the-migration) ·
[Caller audit and cumulative comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-closure.md) ·
[Checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-23/closure/checks.txt)

Traced portable compilation, inspection, frame compilation and every
plan choice to one [typed driver](vendor/vrx/src/work/graph/compile.h).
Checked deleted owners, specialized rules, tests, timers and build inputs.
Only historical controls retain old layouts and hook names. Preserved
the independent oracles, original cases and late-failure coverage.
Reconciled the architecture, diagrams and both contracts.

GCC and Clang isolation, archive, models, sanitizers, Bake, examples,
affected static checks, full GPU suite and both placement checks passed.
Matched 19,441 calls, 994 projections and six headless reports. Cumulative
renderer text grew 1,920 B. Work needed up to 320 B more temporary storage
on small inputs. Successful plans retained 8 B less. The sparse bridge
live stage rose 16.57%. [Paired frames](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-closure.md#paired-completed-frames)
cover two orders on RTX. No speed threshold. The
[per-frame study](TODO.md#per-frame-graph-compilation) remains separate.

## 23.3 Replace the renderer graph compiler

Verified 2027-01-01 on `work-model` at `fb37504`, based on `b586c30`.
Immediate control `6f877ae5f44adfc50000f4ff2bcf77b41ea602e8`. Original
Milestone 23 control `ea437e334429be8ad7091dcfe276a11300f74ffb`.
[Parent](#23-work-graph-compilation-consolidation) ·
[Step 3 criteria](docs/work-graph-compilation.md#3-replace-the-renderer-graph-compiler) ·
[Caller audit and costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/renderer-graph.md) ·
[Checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-23/renderer/checks.txt)

Required one Work driver for inspection, compact frames and plan setup.
Removed renderer control of sorting, culling, choice iteration and rollback.
Renderer facts, phase order, hazard proofs, copy cuts and region lifetimes
remain specialized. Verified A, B, empty, A against fresh builds, exact
cycle and ambiguity diagnostics, late rejection, failed compact staging
and earlier-plan reuse with no frame-time graph compilation.

Matched all 994 projections, 19,441 public Work calls and six headless
command reports. GCC and Clang C11, archive, Bake, non-device suite,
models and sanitizers passed. Renderer core text grew 512 B. Successful
plans saved one allocation and 8 B retained, with unchanged peak scratch.
Compact preparation for 64 separate writers rose 2.76%. No device or
frame performance comparison. Parent closure remained open at this step.

## 23.2 Make portable Work use the complete driver

Verified 2027-01-01 on `work-model` at `6f877ae`, against Step 1 at
`5c82eaf457b49b527e311de99a0d972edfd8fc6d`. Original Milestone 23
control `ea437e334429be8ad7091dcfe276a11300f74ffb`.
[Parent](#23-work-graph-compilation-consolidation) ·
[Step 2 criteria](docs/work-graph-compilation.md#2-make-portable-work-use-the-complete-driver) ·
[Ownership and costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-driver.md) ·
[Checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-23/driver/checks.txt)

Required one driver for portable validation, projection, ordering,
rollback and retry. Removed `work_project`, `work_store` and storage-owned
checkpoints. Cell rules supply bindings, overlap verdicts and reader
protections. The accepted graph survives through scheduling and lifetime
repair. Verified nested recovery and exhaustion, terminal collisions,
empty results, 57 allocation failures and the independent reference.

Direct and isolated GCC and Clang C11, archive, Bake, sanitizers and reuse
passed. Matched 19,441 public calls, 990 projections and all six headless
command reports. Consumer text grew 384 / 208 B. Late staging saved one
allocation on 1,645 unsafe calls. Largest scratch stayed 880,000 B.
Small timings varied by run order. No device or FPS measurement.
Renderer adoption and parent closure remained open at this step.

## 23.1 Move graph state into Work

Verified 2027-01-01 on `work-model` at `5c82eaf`, based on the unchanged
Milestone 23 control `ea437e334429be8ad7091dcfe276a11300f74ffb`.
[Parent](#23-work-graph-compilation-consolidation) ·
[Step 1 criteria](docs/work-graph-compilation.md#1-move-graph-state-into-work) ·
[Ownership and costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-state.md) ·
[Checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-23/state/checks.txt)

Required one graph state and common operations across both index widths,
including growth and failure, parallel edges, exact cycle witnesses,
rollback and safe queue reuse. Work now owns adjacency, checked insertion,
pending counts, live reachability and prefix restoration. Removed both
edge managers, the mixed portable step and node, renderer node and arc
types, `work_schedule`, renderer reachability and the manual rewind.
Portable classes and renderer lifetime positions use the queue after
the last sort of their phase.

Direct and isolated GCC and Clang C11, archive, Bake, allocation faults,
reuse and sanitizers passed. Matched 19,441 public calls, 990 projections
and all six headless command reports. Separating steps adds one request.
A 16-arc initial block costs up to 320 B more temporary storage on the
matched portable inputs. Renderer heap stayed fixed. Live sorting and
publication on the bridge case rose 3.7 µs. No device or FPS measurement.
At this step both drivers still chose when to sort and project.

## 22 Compiler architecture consolidation

Verified 2027-01-01 on `work-model` against [Milestone 21](#21-choose-algorithms-from-work-properties)
at `7f46578`. Implementation through `ae5a57d`, documentation based on `084c2ef`.

Required one Work implementation of each shared scheduling rule, a reason for each
specialization and matched plans, diagnostics, reads, lifetimes, outputs,
effects and command streams. Preserve the private selection results,
[one VRX archive and isolated C11 consumption](docs/architecture.md#work-within-vrx).
Compare production and test costs separately.

[Read-only trials](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/scheduling-state.md#state-ownership)
removed dependence on counters and order restoration. [One packet class](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/native-batches.md#decision-ownership)
and [one Work scan](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-batches.md#decision-ownership)
replaced duplicate comparisons, native cut loops and both scheduling patches.
Work checks semantic arcs and storage because moving a break owner can
change both joins and lifetimes. Renderer cuts separate fixed sets,
even when the marked packet moves. VRX proves movement, device limits and
binding equality, charges table bytes and emits commands. Copy joins
require directional adjacency. Exchange and class selection in rendering
remain private.

| Matched cost | Before → after |
|---|---|
| Production | [All sources](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/scheduling-state.md#source-and-linked-size) 13,382 → 13,574 lines, 511,329 → 516,767 B. GCC `.text` in the Work consumer 14,032 → 14,726 B and [renderer core](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/native-batches.md#source-and-linked-size) 132,537 → [133,446 B](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-batches.md#source-and-linked-size). |
| Tests | All test files 25,700 → 25,765 lines, 1,069,604 → 1,073,060 B. GCC `.text` in the [Work comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-comparisons.md#source-and-linked-size) 86,736 → 89,600 B. SDL and Vulkan selection links 195,902 → 198,206 B and 221,438 → 223,806 B. |
| [Production work and heap](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-batches.md#work-and-storage) | One scan linear in runs plus batches after input discovery, no added heap. At 10,000 unit events exchange still gives 9,999 batches, five positive requests and 880,000 B temporary. Trial rank writes fell from 39,998 to two. |
| [Private selection](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/scheduling-state.md#work-and-storage) and [test drivers](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-comparisons.md#work-and-storage) | Same 6,667 batches, 50,000 visits, 140,000 copies and one extra 160,000 B allocation. Computing ancestry once per input cut order visits by 74%. Each driver now allocates one workspace. Peak requested heap stayed 2,320,000 B for the comparison and rose from zero to 1,700,424 B for the standalone reference. |

The [matched CPU results](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-batches.md#batch-cpu-time)
include a 7% state-only slowdown. Keep the [bounded follow-up](TODO.md#work-scheduling-and-definition-lookup)
for a future scan change. No new public policy, device execution or
frame-time claim. Graph state, projection and rollback remain separate
until the [graph migration](docs/work-graph-compilation.md).

### Separate analysis, selection and execution

Verified 2027-01-01 on `work-model` starting at `e22910e` against
Milestone 21 at `7f46578`.
[Ownership and traces](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/scheduling-state.md) ·
[Checks and sizes](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-22/checks.txt)

Required free and constrained traces in both compilers, domain-owned
proofs and executor support, explicit scratch lifetimes, independent
candidate scores and sizes, winner-only publication and exact mixed
orders and cuts. Exchange returns a pair position without editing the
input. Work compares the grouped order in merge scratch with exchange
from the original ranks. Counters only report results. Finalization
restores winning source endpoints. VRX retains fixed cuts and local
trial counts even when the marked packet moves.

Both mixed winners passed with and without distinct read cells.
GCC and Clang direct and isolated C11, sanitizers, Bake, archive and
consumer isolation passed. All 19,441 public calls matched. SDL and
Vulkan headless reports retained 384 streams and 88 expected rejections
per main build. Heap scratch stayed fixed. Index tests and an extra
unchanged-order control scan remain. At this checkpoint the native
comparator still repeated fields and private builds patched the batcher.
No new policy, public API, GPU execution or frame timings.

### Share equivalent decisions

Verified 2027-01-01 on `work-model` starting at `eb611e2` against
`e7ac1bd`.
[Ownership, counterexamples and costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/native-batches.md) ·
[Matched controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-22/native/checks.txt)

Required one packet class definition for ordering, batching and private
selection, separate movement and capacity proofs, and one native traversal
for trial and emission without runtime dispatch. Require independent
field controls and matching orders, cuts, bindings, draws, faults and
retries per build on both headless targets.

The [comparison](vendor/vrx/src/rendering/compiler/class.h) reads packet fields.
Only proven units can substitute cached state. The [walk](vendor/vrx/src/rendering/compiler/batch.h)
uses local trial counts or cumulative phase output. Removed the exchange
patch and private emission pass. Fixed VRX cuts and movable Work break
owners remain distinct. All six reports matched, including 384 streams
and 88 expected rejections each. Selection retained 36 draw and 45 bind
savings. GCC and Clang C11, archive, consumer isolation, 19,441 public
calls, Bake, native phase sanitizers and affected renderer tests passed.

No extra heap. Renderer core text grew 77 B. The larger private links
retain the production emitter. Eight paired CPU runs found no sustained
batch slowdown above the review threshold. Exchange remains quadratic
on unit inputs. The prefix comparison still uses a patch. No new policy,
GPU execution or frame-time claim.

### Move production batch scheduling into Work

Verified 2027-01-01 on `work-model`, working tree based on `23d6143`
against `a862ca2`.
[Decisions, traces and costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-batches.md) ·
[Checks and matched reports](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-22/batching/checks.txt)

Required one [Work algorithm](vendor/vrx/src/work/scheduling/prefix.h) to decide
fixed-order joins, capacity, internal splits and mandatory cuts for
portable operations, state-only and general production draws and private
trials. Removed both native loops and the prefix patch. Rendering supplies
intervals, equality, isolation, legal gaps and device limits. It maps
ranges to packet offsets, charges table bytes and owns emission.

At capacity three, two inputs of four gave ends 3, 6, 8 or 3, 4, 7, 8
with a forced cut. Independent enumeration, replay, spans and decoded
controls preserved orders, cuts, shader IDs, bindings, failures and retries.
All six headless reports and 19,441 public calls matched. Private selection
retained 36 draw and 45 T2 bind savings. GCC and Clang direct and isolated
C11, Bake, archive, consumer isolation, affected renderer tests and
sanitizers passed.

Packing consecutive legal gaps cut prepared 17-record scoring by 61%.
State-only and split renderer costs rose 7% and 2% in eight CPU pairs.
Core text grew 832 B without new heap. A [bounded follow-up](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-batches.md#optimization-decisions)
covers remaining state cost. No new ordering policy, GPU execution or
frame-time claim.

### Simplify comparisons

Verified 2027-01-01 on `work-model`, working tree based on `34f0667`
against `2c50978`.
[Removed checks and costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-comparisons.md) ·
[Evidence](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-22/comparisons/checks.txt) ·
[Matched report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-22/batching/work.log)

Required each case to own declarations, one enumeration and policy
results, with separate totals and explicit plan release. Replaced 26
mutable globals, the implicit plan borrow and duplicate fixed and policy
paths with shared fixtures and common success and rejection checks.
Kept public compilation, policy witnesses, independent enumeration,
replay, decoding and corruption controls. Production Work is unchanged.

GCC and Clang direct and isolated C11, archive, consumer and sanitizer
checks passed. All 19,441 public calls matched. All four policies detected
16 faults each and recovered after faults and rejections. A separate
four-layout check matched 5,720 feasible and 3,496 rejected profiles.
Translations fell 61% and predecessor order visits fell 74%. Work tests
lost 79 lines and 255 B. Compiler test text shrank, but standalone
fixture setup and inlining grew combined text by 632 B with GCC and
6,470 B with Clang. Each driver now allocates one workspace.

### Separate contracts from research history

Verified 2027-01-01 on `work-model` based on `084c2ef`. Required current
guarantees and runnable checks in [Work](vendor/vrx/WORK.md#compiler-verification)
and [rendering](vendor/vrx/README.md#tests), with unique controls, results
and reproduction preserved. The [index](docs/benchmarks.md) now leads to
[scheduling and storage](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-scheduling.md),
[class policies](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-selection.md) and
[native comparisons](docs/work-equivalence.md#work-on-typed-packets).
Removed duplicate narratives and corrected the standalone fixture list.
Retained every test, probe and raw sample.

Direct, isolated and archive C11 runs matched the [saved report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-22/batching/work.log).
The [public probe](benchmarks/vrx/cpu/selection.sh) matched all 19,441 calls
against `7f46578` with GCC and Clang. All [990 projections](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-20/portable.log.gz)
and [six headless reports](docs/data/vrx-22/native/) matched byte for byte.
Each main build retained 384 streams and 88 expected rejections. Selection
still saved 36 draws and 45 T2 binds. Doxygen, local links, anchors and
pinned reproduction paths passed. Documentation only. Reused the verified
costs above.

## 21 Choose algorithms from work properties

Verified 2027-01-01 on `work-model` using the checklist at `38b6afb`,
Work results at `36389eb` and renderer transfer starting at `85b9b43`.
[Native comparison](docs/work-equivalence.md#selection-on-native-packets) ·
[Control results and costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-selection.md#selection-comparison) ·
[C11 checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-21/work.log) · [Matched links](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-21/links.txt)

**Identify the missing information.** The [input audit](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-selection.md#selection-without-hints)
records each proof's owner, preconditions, validity and cost. Work reuses
the scored safe order, live arcs, sorted bindings and validated classes.
Native permissions and costs still belong to rendering.

**Test selection without hints.** Run original order, exchange and
certified grouping separately. The test selector reached 6,667 batches
on 10,000 free unit events in O(n log n) work including selection after
the first safe order. It tied exchange on all 2,145 original feasible
inputs and improved 604 of 3,052 free cases with no losses. Independent
replay checked read sources, lifetimes, outputs, effects and cuts. All
4,866 original rejections and 16 faults per policy matched expectations.
Mixed work can pay both searches and still miss the global optimum.

GCC and Clang direct and isolated C11, Bake, archive and sanitizer checks
passed. All 19,439 public results and allocation reports matched. The
public API and production policy are unchanged.

**Decide whether to propose a public hint.** Skip the prototype when
existing facts suffice. The [input audit](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-selection.md#selection-without-hints)
and matched controls justify no new field for batch count at fixed binding
and executor. Even an exact class count cannot distinguish A A B from A B A.
Reopen only for a specific objective with missing caller information.
Test absent, accurate, stale and incorrect estimates privately. Require
unchanged legality and rejections and a gain after supplying and checking
the estimate.

**Assess renderer transfer.** Compare production, one exchange and
selection on the same native entries. Require movement permission
independently of batching, fixed intervals, effect isolation, exact
classes and device capacity. At capacity two, strict A B A and A B C A
kept three and four draws. Free A B A reached two with either search.
Only selection reached three on free A B C A. All three single swaps
needed four. Keep the shared decision, stable merge and exchange private.
VRX owns those proofs, the batch score, bindings and emission.

The [SDL](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-21/native-equivalence.log.gz) and
[Vulkan](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-21/native-vulkan.log.gz) headless tests each passed 384 streams and
88 expected rejections per build, including moving cuts, splits, effects,
shader IDs and binding checks. Exchange saved 27 draws and 36 T2 buffer
binds. Selection saved 36 and 45. The [costs](docs/work-equivalence.md#native-costs-and-limits)
include 32 B of scratch per merged packet and quadratic exchange on
some uncertified intervals. [C11, archive and phase checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-21/native.txt)
passed. No production adoption, GPU execution or frame timings.

## 20 Architectural consolidation

Verified 2027-01-01 on `work-model` starting at `0e14fe9` against `429fd35`.
[Ownership and costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/consolidation.md) ·
[Linked code](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-20/links.txt) ·
[Matched checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/consolidation.md#verification) ·
[Work contract](vendor/vrx/WORK.md#how-a-plan-is-chosen)

Required tracing production and test decisions, excluding research paths
including inlined counters from the standalone link, and removing shared
decisions and setup only where contracts agreed. Preserve the public API,
one archive, isolated C11 builds, the scheduling comparison, independent
oracle, command decoders, rejections and faults.

Work calls adjacent exchange directly. Test policies share the compiler
stages. Both graph layouts use one pair reduction at different points.
One enumeration now serves all three policies per input. Packet probes
share setup. Keep native batching, storage proofs and cycle diagnostics
local. Production C shrank 5,319 B and tests grew 6,810 B. Optimized
consumer text fell 2,367 B with GCC and 1,952 B with Clang.

Direct and isolated GCC and Clang, Bake, archive and sanitizer checks
passed. All 19,437 public results and allocation reports matched, with
unchanged scheduling bounds. Portable projections and both headless
command logs matched byte for byte including orders, cuts, draws and
binds. No new policy, renderer transfer, GPU execution or frame timings.

## 19 Scalable work scheduling

Verified 2027-01-01 on `work-model` starting at `7ab88cb`.
[Bounds and independence](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-selection.md#scalable-work-scheduling) ·
[Counts, memory and limitations](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-selection.md#scaling-comparison) ·
[Exhaustive comparisons](vendor/vrx/tests/work/compiler.c) ·
[Scaling controls](vendor/vrx/tests/work/large.c)

Required one deterministic C11 policy at fixed binding, original order
on ties and matching observations and rejections. Compare with the
original, one exchange and the independent reference. Recommend transfer
only on reaching the class bound in one unordered interval with
subquadratic total scheduling work and passing isolated Work checks.

Stable class grouping attained the minimum on all 3,052 free unit cases.
On A B A B at capacity two the two end swaps cost three batches each,
four together and two under grouping. Strict order, capacity one, forced
cuts, shared reads and overwrites passed. Across the original 2,145
feasible inputs grouping saved one batch versus 154 for one exchange.
Both preserved the 4,866 rejections. Keep the general policy unchanged.

At 3, 6, 30, 300 and 10,000 unit events, each A B A used fresh classes
without exposing triple boundaries. At 10,000, original / exchange /
grouping gave 10,000 / 9,999 / 6,667. Scheduling from the first safe
order took O(n log n) on this family and one extra allocation of
160,000 B at 10,000 on x86-64. Direct and isolated GCC and Clang C11
results agreed. Address, leak and undefined behavior checks passed.

Recommend a private renderer transfer test only for certified free unit
intervals with equivalent batching rules. No general optimum, renderer
integration, GPU execution or timing claim.

## 18 Test Work scheduling on unordered draws

Verified 2027-01-01 on `work-model` starting at `2ffa115`.
[Controls and search contract](vendor/vrx/WORK.md#choosing-one-exchange) ·
[Command comparison, costs and reproduction](docs/work-equivalence.md#work-scheduling-on-unordered-draws) ·
[Current private build](vendor/vrx/tests/exchange/trials.c) · [Paired checks](vendor/vrx/tests/exchange/compare.awk)

Required the same C11 decision on dense positions in Work and native
renderer entries, starting from production order. Stop if scheduling
needs packet conversion, instance expansion or a second search. Permit
one exchange per optimized unordered interval. Keep groups, reuse proofs,
bindings, device limits and batch formation fixed. Further study required
nine deterministic wins and no other draw or bind regressions.

Both capacity-two exchanges reached the exhaustive minimum. Work chose
B A A. Strict and capacity-one controls kept A B A at three calls.
Direct and isolated GCC and Clang checks agreed. Both headless targets
passed across three worker layouts, explicit frames, fresh graphs and
reused plans. Each build passed 312 streams and 88 expected rejections,
including read, lifetime, effect, export, selection and ID checks.
Separate command checks found one fewer draw, vertex bind and Vulkan
descriptor bind in each of the nine cases. The other 303 reports matched.

Share the [search](vendor/vrx/src/work/scheduling/exchange.h). VRX supplies legal
intervals and native costs. Constant scratch and zero trial allocations
still leave quadratic scans for single-instance packets. Further study
would need a bounded scoring cost. Production rendering is unchanged.
No new heuristics, GPU execution or timing tests.

## 14.3 Isolate code placement

Verified 2027-01-01 on `work-model` starting at `1b19876`.
[Active parent](TODO.md#compact-recording-adoption) ·
[Measurements and limits](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/frame-recording.md#isolate-code-placement) ·
[Reproduction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/benchmarks/external/README.md#isolate-code-placement) ·
[Builds, probes and repeats](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-14.3)

Required the fresh producer-binned Vulkan asteroid input alone. Match
ordinary compilation offsets across `cc82332` and private `9af4e82`
selecting packets, then vary placement at fixed choice. Verify symbols
and equivalent work before timing. Use the 14.2 release controls and
stop at four alternating pairs and four interleaved identical pairs per
layout. Only a loss following placement with recovery inside identical
variation in both layouts would permit the five unforced controls.

Both orders reproduced the rotated releases. The two forced layouts
matched 250 shared function entries, instruction bytes per arm outside
relocations, images, T2 digests, bindings, transfers and physical counts.
[Replay](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-14.3/checks/replay.log) verified all 32 processes.
Private/base compile ratios of 1.0379 and 0.9573 fell within identical
ranges, but moving to the private offsets gave 0.9917 at fixed base
and 0.9331 at fixed private build. Internal loops still differ and
some blocks moved by whole pages. Attribution remains inconclusive.
Keep ordinary packets and defer adoption until the causes can be
separated. [First-index addressing](TODO.md#first-index-addressing)
is next. Only the placement comparison closes.

## 16 Work compiler research

Verified 2027-01-01 on `work-model` with 16.4 based on `deb05ef`.
[Work contract](vendor/vrx/WORK.md#how-a-plan-is-chosen) ·
[Model](docs/work-model.md#three-separate-decisions) ·
[Rendering evidence](docs/work-equivalence.md#work-on-typed-packets)

Required decisions on scheduling, binding costs and grouping across
layouts while preserving read sources, outputs and ordered effects.
Separate legality, executor capabilities and policy. Keep the exhaustive
reference independent, check Work in isolation and verify transfer with
headless renderer fixtures.

- [16.1](#161-schedule-with-batch-classes-and-capacity) retained a single
  adjacent exchange at fixed binding. Three events with two breaks
  demonstrate its limit.
- [16.2](#162-compare-storage-choices) separated the savings from reordering
  and from extra storage. Policy can miss a binding's minimum.
- [16.3](#163-share-grouping-across-data-layouts) verified one count rule
  on explicit records and compact runs. Retain the existing order.
- [16.4](#164-verify-the-rendering-specialization) reproduced native cuts
  without transferring permission to reorder or choose storage. Both
  private objects grew. Keep production rendering unchanged.

Direct and isolated GCC and Clang C11 reruns agreed on the worked cases,
policy and binding comparisons, 9,216 grouping profiles and 54,253
partition cases. Both headless command targets passed. This closes
[research and test-only verification](TODO.md#verification-by-change).
Timing and renderer adoption remain separate.

## 16.4 Verify the rendering specialization

Verified 2027-01-01 on `work-model` starting at `deb05ef`.
[Parent](#16-work-compiler-research) ·
[Constraints, controls and sizes](docs/work-equivalence.md#work-on-typed-packets) ·
Test builds at `1b19876:vendor/vrx/tests/prefix/batch.patch` · [Native spans](vendor/vrx/tests/prefix/packets.c)

Required direct use of the shared source on typed packets, retaining
renderer order, effects, geometry, bindings, limits and storage proofs.
Check legality, command bounds and fixed-order cuts separately. Account
for repeated decisions, copies, allocations and code size before adoption.

Both packet mappings matched production on 312 streams, 88 rejections,
216 correctness faults and 99 count faults. Strict A B A required three
draws. Unordered kept three against a minimum of two. At capacity two,
inputs of one and three split into two draws of two with original owner,
selection and local IDs. The Vulkan doubles also checked 12 generated
runs and 12 unsupported requests. GCC address and undefined behavior
checks passed on the focused SDL comparison.

Work chose the fitting lengths. The renderer still checks compatibility,
sometimes after a full batch. No extra order, input copies or allocations.
One packet of 134,217,728 instances needed three slices. Batch text grew
685–2,246 B across GCC and Clang on x86-64. Retain both mappings as
tests only. No GPU execution, timing or production changes.

## 16.3 Share grouping across data layouts

Verified 2027-01-01 on `work-model` starting at `570700d`.
[Work compiler research](#16-work-compiler-research) ·
[Prefix contract](vendor/vrx/WORK.md#fixed-order-grouping) ·
[Traversal costs and controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-scheduling.md#grouping-comparison) ·
[C11 comparison](vendor/vrx/tests/work/grouping.c)

Required one cut rule at fixed legal order and storage, native explicit
records and compact runs, direct and indexed traversal, and independent
checks of expanded observations, exact cuts, minima and rejections.
Account for setup, visits, scratch and allocations. Check contiguity
and prototype compiler-owned links only if relinking saves an order
copy or rebuild.

Retained a [C11 function on counts](vendor/vrx/src/work/scheduling/prefix.h).
All four traversals agreed on 5,720 feasible and 3,496 unsupported
profiles across classes, breaks, gaps, snapshot support and capacity.
Three records suffice to require unequal widths. The A steps in a
required A → B → A chain cannot join. One near-`SIZE_MAX` run took
one visit and three slices without expansion.

Direct grouping uses constant scratch. Reuse an existing order.
Building indices for two four-record runs added one allocation and
16 B on x86-64. No splice justified links. Direct and isolated GCC
and Clang checks agreed. Address and undefined behavior checks passed.
Policy, binding, public API and exhaustive reference are unchanged.
The result covers equality classes and permitted cuts under a count
limit. Renderer transfer and speed remain open.

## 16.2 Compare storage choices

Verified 2027-01-01 on `work-model` starting at `125b8c6`.
[Work compiler research](#16-work-compiler-research) ·
[Budget and witnesses](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-scheduling.md#storage-comparison) ·
[C11 comparison](vendor/vrx/tests/work/compiler.c)

Required comparing the retained policy with the independent minimum
within each permitted binding of the two writers and partial replacement
at fixed capabilities. For each budget, exclude unsafe bindings, give
a minimum and witness where feasible and distinguish reordering from
a change of binding.

Giving the two writers a second location cut the minimum from four
batches to two. Shared partial replacement improved from four to three
by reordering alone. Two batches required four locations. With U named
last the policy still used three batches there, while `[P U] [R L]` took two. The
comparison excluded 12 unsafe assignments per partial input, including
every assignment below three locations.

Direct and isolated GCC and Clang C11 checks agreed. Address and
undefined behavior checks passed. The compiler, executor and independent
reference are unchanged. Counts apply to these cell bindings and profile.
No allocator or timing decision.

## 16.1 Schedule with batch classes and capacity

Verified 2027-01-01 on `work-model` starting at `dc12914`.
[Work compiler research](#16-work-compiler-research) ·
[Policy and bounds](vendor/vrx/WORK.md#how-a-plan-is-chosen) ·
[Matched results and smallest cases](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-scheduling.md#scheduling-comparison) ·
[C11 comparison](vendor/vrx/tests/work/compiler.c)

Required one deterministic policy at fixed inputs, binding, executor and
partition rule. Keep stable order if no case improves or any regresses.
Check the capacity example and both controls separately, protect the
old reader across replacement and verify both plans against exhaustive
orders and cuts, including lifetimes, permutations, faults and rejections.

Retained the best single adjacent exchange of the first safe order,
including the unchanged order on ties. Fresh storage checks exclude
unsafe exchanges. Each partition was minimal for its order. On the
original 2,145 feasible inputs, 154 improved and 1,991 tied. Batches
fell from 6,013 to 5,859, matching each input's minimum. Both policies matched 4,866
rejections and caught 16 plan faults each. The 85 new inputs gave
35 gains and 50 ties. Neither set regressed. Free capacity took two
batches, fixed order three and fixed order with snapshot splits two.

The search tries at most one exchange per adjacent pair with constant extra scratch.
Two independent events with a break before the second suffice for a
gain. Three events with two breaks need two batches after the exchange
and only one in reverse order. No general optimality or speed claim.
Isolated GCC and Clang C11 checks agreed. Address and undefined behavior
checks passed. The reference, public API and rendering are unchanged.

## 17 Include Work in VRX

Verified 2027-01-01 on `work-model` against `0d3da52`.
[Architecture](docs/architecture.md#work-within-vrx) ·
[Work contract](vendor/vrx/WORK.md) · [Renderer tests](vendor/vrx/README.md#tests) ·
[Checks and reproduction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-17/README.md)

The first integration left two Bake projects. Reopened and corrected
the library boundary. One [VRX project](vendor/vrx/project.json) builds
both modules into `libvrx.a`. The [clean archive check](vendor/vrx/tests/archive.sh)
requires the installed Work header, compiler symbols and a working
consumer linked against this archive alone. The 45 production objects
include all four Work sources. The exhaustive reference stays in
`tests/work/`. Only graph analysis shares Work's private traversal.
Public declarations, storage rules, typed packets and scheduling are unchanged.

Updated consumers, reproduction scripts, contracts and diagrams.
Isolated C11 tests under GCC and Clang and the archive tests reproduced
7,011 compiler comparisons and 54,253 partition cases. All seven Bake
consumers rebuilt. The full headless renderer suite passed. Portable,
model, equivalence and Vulkan command outputs matched byte for byte,
including 990 graph and plan projections. Verification covered command
recording without device execution or performance measurements.
[Work compiler research](#16-work-compiler-research) remains separate.

## 15.1 Isolate draw validation

Verified 2027-01-01 on `work-model` starting at `9af4e82`.
[Active parent](TODO.md#draw-validation-and-packet-traversal) ·
[Measurements and limits](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/draw-validation.md) ·
[Reproduction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/benchmarks/vrx/gpu/validation/README.md) ·
[Controls, repeats and checks](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-15.1)

Required 10k unique, populated two-view and 2,001-draw mixed controls,
full sealed and submitting walks on identical mappings at fixed commands
and placement, and separate owner, logical ID, record and draw costs.
Kept one extra worker at 50k, separating residency, competing simulation
and driver replay. Tested SDL and Vulkan with fixed affinity, both
counter settings, reversed builds and runs, identical executables and
multiple layouts.

Unique Vulkan validation rose 10.3% against pre-9.1 in the historical
rebuild and 9.6% at the starting revision. The two-view increase scaled
with records. Both increases survived replay-free walks. The exact
instruction cause remains open. A private range proof cut the two-view
walk by 70% but lost all 32 unique and all 32 singleton mixed pairs.
Grouped mixed results depended on layout. Keep the full production
validator. No candidate completed-frame gain is established.

Both deterministic command targets passed legality and separate bounds,
including live mutations, as did planning, lifetime and retry checks on
both validators. The package rebuilt and replay verified 704 host cases,
760 timing processes and 120,672 paired mappings. Only 15.1 closes.

## 14.2 Whole-frame recording choice

Verified 2026-12-31 on `work-model` starting at `cba5df1`.
[Active parent](TODO.md#compact-recording) ·
[Command checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/work-equivalence.md#whole-frame-recording-choice) ·
[Measurements and limits](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/frame-recording.md) ·
[Raw controls and repeats](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-14.2)

Required one format across workers, joins, reuse and retries with no
caller-selected decoder or optional member processing in ordinary loops.
Both command targets passed independent legality and efficiency checks
on 456 extended fixtures per execution. Concurrent misuse, cancellations,
failed recompilation and corrected retries passed, including ASan and
UBSan. The private compiler specializes plan permissions from one source.
The ordinary planner object matches `cc82332` in both build orders.

Timed the choice, selection, merge, splitting, scratch and latency at
fixed order and calls on SDL and Vulkan. Preparation through compile fell
in 72/72 material, asteroid and split pairs. Singleton headers, unique
geometry and strict UI lost. Generation cost more. Asteroid plan
validation rose 16–20% and one SDL split P99 worsened.

Compared stages and completed frames on all five disputed ordinary inputs
against `cc82332`, with fixed affinity, interleaved identical controls,
both build orders and two layouts. Rejected per-group dispatch after
23/24 partition increases. With per-plan dispatch ordinary plan compilation
rose in 12/24 release pairs versus 14/24 self. Fresh binned Vulkan
compilation rose in 8/8 rotated release pairs including a targeted repeat,
versus 3/8 in normal layout. The library rebuilt and sample replay matched.
Only the private comparison closes. Keep production packets and hold
wider adoption checks pending recovery on that input.

## 14.1 Isolated compact recording

Verified 2026-12-31 on `work-model` starting at `4a9059d`.
[Active parent](TODO.md#compact-recording) ·
[Command evidence](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/work-equivalence.md#isolated-compact-recording) ·
[Measurements and limits](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compact-recording.md) ·
[Raw controls and repeats](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-compact)

Required isolation from ordinary packets, known consecutive runs before
permitted scattered materials, fixed physical order and calls, every
selection, gap, logical ID and split, and unique geometry and strict UI
controls. Both headless targets passed with 456 legal extended streams
and separate legality and efficiency faults. Address and undefined
behavior checks matched. Real-device audits matched images, buffers
and command digests. Bake rebuilt VRX and the samples replayed exactly.

At fixed work, material and asteroid recording and compilation improved
in four alternating orders, including explicit four-worker comparisons.
Both negative controls regressed when forced through runs. Against
`cc82332`, ordinary plan compilation rose in 8/24 pairs across two link
layouts with interleaved identical controls. The historical 24/24 loss
did not repeat. Inline asteroid submission validation increased.
Only the private experiment closes. Production, wider comparisons
and renderer closure remain with the parent.

## 13 Deterministic command tests

Verified 2026-12-31 on `work-model` starting at `4ed00d0`.
[Compiler command counts](#131-compiler-command-counts) ·
[Vulkan command recording](#132-vulkan-command-recording) ·
[Test guide](vendor/vrx/README.md#tests)

Required reproducible compiler and native command checks on fixed inputs
and capabilities, independent of GPU, display and timing. Both checks
require legal observations before applying optimization bounds, accept
equivalent orders and partitions and detect injected faults.
Both headless targets matched byte for byte
on repeat and agreed on compiler results. The portable and equivalence
targets passed with Vulkan headers blocked. Real-device image, buffer
and retirement checks remain separate and unchanged. Test-only closure
under [verification by change](TODO.md#verification-by-change).
No renderer changes or performance measurements.

## 13.2 Vulkan command recording

Verified 2026-12-31 on `work-model` starting at `4ed00d0`.
[Results and limits](docs/work-equivalence.md#vulkan-command-recording) ·
[Validated fixtures](vendor/vrx/tests/vulkan_commands/fixtures.c) ·
[Vulkan calls](vendor/vrx/tests/vulkan_commands/calls.c) ·
[Fault controls](vendor/vrx/tests/vulkan_commands/checks.c)

Required native replay of validated 13.1 draws and copies. Compare
named resources, relative offsets, pass boundaries, effective bindings,
arguments, copy ranges and dependencies before reads and overwrites
against the original inputs and enabled features. Require a separate
three-slot indexed plan to emit one T2 run and three individual, one
fixed or one counted Vulkan call with the correct arguments, count
address, capacity and stride.

Two headless `bash vendor/vrx/tests/run.sh --vulkan-commands` runs and
the address and undefined behavior sanitizer builds matched. Production
replayed 312 compiler fixtures and private grouping replayed 402.
Each build accepted 12 indexed runs, rejected 12 unsupported requests
before replay and detected 18 redundant binds only on efficiency.
Incorrect offsets and missing dependencies failed correctness.
Recording stops before submission. Generated words and pixels remain
covered by the [execution tests](vendor/vrx/tests/support/visibility_images.h).

## 13.1 Compiler command counts

Verified 2026-12-31 on `work-model` starting at `1c7a9af`.
[Results and limits](docs/work-equivalence.md#compiler-command-counts) ·
[Command bounds and counters](vendor/vrx/tests/equivalence/counts.c) ·
[Fault controls](vendor/vrx/tests/equivalence/faults.c) ·
[Parent](#13-deterministic-command-tests)

Required independent legal orders, cuts and minima from the inputs and
device profile. Decode shuffled explicit frames, fresh graphs and reused
plans. Preserve sources, IDs, effects, splits, overwrites and moving cuts.
Check reference calls separately. Bound draws, bindings, passes, upload
regions and bytes for repeated materials, reconcile counters and report
the case, mode, bound and excess. Reject illegal merges and new optimized
excess while accepting equivalent partitions and legal improvements.

Two headless `bash vendor/vrx/tests/run.sh --equivalence` runs and both
sanitized builds matched byte for byte. Production passed 312 streams and
detected 216 correctness faults. Private grouping passed 402 and detected
252. Each had 88 expected rejections and 99 detected count faults, including
nine legal draw splits that failed only the bound. At capacity two strict
A B A required three draws. The only optimized excess occurred on nine
production unordered A B A streams with three draws against a minimum of
two. Private grouping reached two. No renderer changes, native replay,
GPU execution or timings. [13.2](#132-vulkan-command-recording) covers native recording.

## 10.4 Measure end-to-end costs

**Verified cases only, 2026-12-31.** On `work-model` starting at `4225f40`
with the unchanged `cc82332` renderer.
[Report](docs/benchmarks/generated-costs.md) ·
[Evidence](docs/data/vrx-10/costs/) ·
[Reproduction](benchmarks/vrx/gpu/generated/README.md#cost-capture-and-replay)

Required independent checks of both paths at identical ordered ranges,
counts, tails, flags and output before timing. Compare both views, fixed
and supported counted fetch and all supported state distributions.
Measure completed FPS, CPU and GPU stages, synchronization, storage and
tails. Require all four alternating pairs to clear the largest of four
interleaved identical-pair differences in the same direction.

The original controls reproduced byte for byte and 768 independent
images and producers matched. Explicit generated execution lost in 28
RTX and 16 RADV cases. No repeatable gain. The [four unresolved RTX
comparisons](docs/benchmarks/generated-costs.md#open-comparisons) keep
[10.4](TODO.md#measure-end-to-end-costs) and its parent open. RADV
graphics sets excluded. Collection stopped at the bound. Keep grouped
execution and defer adoption.

## 10.3 Verify execution

Verified 2026-12-31 on `work-model` starting at `269bb02` with the unchanged
`cc82332` renderer. [Report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated-execution.md) ·
[Evidence](docs/data/vrx-10/execution/) ·
[Reproduction](benchmarks/vrx/gpu/generated/README.md#execution-capture-and-replay)

Required independent GPU sequence and draw counts through empty, full,
overflow and full-to-empty updates, legal bounds and unused tails.
Check commands, pipelines, ranges, logical and shader IDs, ordered
effects and full images against the scene. Detect a whole-group reversal.
Verify preprocessing dependencies, product limits, 64-bit scratch sizing
and reuse through last use with multiple submissions in flight.

The [generated-only checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated-execution.md#preprocessing-and-retirement)
passed 84 images, 12 detected reversals and 72 fenced reuses across
implicit and explicit preprocessing. Both devices selected geometry.
Only RTX selected graphics pipelines. The maximum query exceeded 4 GiB
without allocating it. The [control replay](docs/data/vrx-10/execution/checks/verification.log)
reproduced 96 matching pairs and 64 swaps byte for byte. Bounded,
untimed, single queue. [GPU-generated commands](TODO.md#gpu-generated-commands)
remains open for costs. Both VRX paths are unchanged.

## 10.2 Isolate state changes

Verified 2026-12-31 on `work-model` starting at `7b8d2d6` with the unchanged
`cc82332` renderer. [Report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated-state.md) ·
[Evidence](docs/data/vrx-10/state/) · [Reproduction](benchmarks/vrx/gpu/generated/README.md#capture-and-replay)

Required fixed and independently varying pipeline and geometry bindings
within each view. Match maximal CPU-grouped and generated runs at identical
visibility, logical IDs, packed geometry, shaders, producer, scan, density,
fixed-offset uniform and dynamic stride. Include mixed and unique fixed
runs and supported GPU-counted sparse unique runs. Check actual selections
against the scene and detect valid swaps outside timing.

[Direct Vulkan execution](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated-state.md#observable-selections)
matched 64 RTX and 32 RADV pairs. The RTX executed compatible pipeline
changes alone and with geometry. Both executed fixed-pipeline geometry.
All 16 pipeline, 24 vertex and 24 index swaps affected precisely the
predicted pixels. [Verification](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated-state.md#verification-and-limits)
covers serial implicit preprocessing and disjoint pixels. No timing
or renderer adoption. [GPU-generated commands](TODO.md#gpu-generated-commands)
remains open for execution boundaries, order, retirement and costs.

## 10.1 Check device support

Verified 2026-12-31 on `work-model` starting at `a73a5cf` with the
unchanged `cc82332` renderer. [Report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated.md) ·
[Evidence](docs/data/vrx-10/support/) · [Reproduction](benchmarks/vrx/gpu/generated/README.md)

Required actual Vulkan feature enablement, execution set stages, index
input modes, token counts, strides, sequence and pipeline limits by device.
Distinguish graphics pipeline selection from fixed-pipeline geometry
generation and record unsupported combinations.

Validated six fixed-pipeline layouts on each physical GPU, including
Vulkan and DXGI index inputs. RTX 5080 also accepted six layouts with
pipeline selection and a 16,384-slot set with two entries. RADV restricted pipeline
and shader object binding to compute. Software llvmpipe accepted all
twelve. [Verification](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/generated.md#verification) covers
logical devices, object creation, updates and memory queries only.
[GPU-generated commands](TODO.md#gpu-generated-commands) remains open
for execution checks and matched comparisons.

## 9A.2 Fix the rendering strategy

Verified 2026-12-31 on `work-model` following `e0cf7b1` with the unchanged
`cc82332` renderer. [Report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md) ·
[Raw evidence](docs/data/vrx-9a/strategy/) · [Reproduction](benchmarks/vrx/gpu/strategy/README.md)

Required scheduling off, frustum-only selection and each shared producer
charged once including dependencies. Keep ordered outputs, version lifetimes
and 9A.1 controls. Compare table updates, CPU plans, GPU single commands,
fixed and supported counted runs in matched workloads on SDL GPU and native
Vulkan. Check both orders, unchanged variation, completion rates, tails
against fixed, CPU phases, device time and memory. Choose the producer,
scan, table and consumer per workload and recheck GPU and CPU sensitivity.

- [Six views](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md#dynamic-frames) passed all 32 GPU
  and four CPU checks on RTX 5080. Keep preceding sums and one generated
  command per frustum shared by its readers. Neither scan beat variation
  in 36 comparisons.
- [Separate controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md#selected-controls) retain
  stable tables, 64-record pages for 10% clustered edits and full repacking
  for 50%, dispersed or complete edits. Keep CPU plans for sparse repeated
  and known ranges, GPU single for populated, fixed for mixed. At 20k
  sparse unique slots, native counted gained 28.8% over fixed with unresolved
  P99. SDL uses fixed. The [extended table audit](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md#table-equivalence)
  exposed a byte rounding tie. Corrected the benchmark shader before timing.
- [Verification](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md#verification) reproduced 628
  windows and 107 decisions. Synthetic offscreen workloads on one adapter.
  Six-view slot reuse bounds latency. No policy or adoption decision.
  [GPU-bound frame scheduling](TODO.md#gpu-bound-frame-scheduling) remains open.

## 9A.1 Establish the bottleneck

Verified 2026-12-31 on `work-model` following `fa8a6ee` with the unchanged
`cc82332` renderer. [Report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/bottleneck.md) ·
[Raw evidence](docs/data/vrx-9a/bottleneck/) · [Reproduction](benchmarks/vrx/gpu/bottleneck/README.md)

Required dynamic 1440p and 4K frames with resident tables, shared visibility,
multiple shadow maps, reflections, secondary cameras and optional filtering.
Hold inputs, draws, transfers and output fixed within each shader comparison.
With scheduling off and three slots in flight, separate CPU preparation,
submission, waits, GPU duration and completion intervals. Require repeated
device and completion increases beyond unchanged variation in both orders
and retain a CPU-limited control.

All 64 high-resolution pairs across SDL GPU and native Vulkan passed on
RTX 5080 with two or six readers. Both CPU controls kept completion P50
near 2.05 ms despite higher GPU time. Checked 7,128 complete images and
defined buffers separately from 19,008 measured frames. Synthetic offscreen
shading on one adapter establishes no strategy or policy advantage.
[GPU-bound frame scheduling](TODO.md#gpu-bound-frame-scheduling) remains open.

## 9B Grouping and scheduling

Verified 2026-12-31 on `work-model` in the working tree following
`9a96a38` (original checklist). [Synthesis and independent evaluation](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping-review.md) ·
[Evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-9b) · [Reproduction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/benchmarks/external/README.md#grouping-review)

Required reproducible studies, applicable shared checks and a decision
for each transformation with assumptions, counterexamples, matched
costs, limitations and missing measurements. Preserve `cc82332`, separate
recording, ordering and draw reduction from untimed feasibility, and
investigate the disabled plan regression.

- [9B.1 Work equivalence](#9b1-work-equivalence) reproduced. Corrected
  the [interval mapping](docs/work-equivalence.md#moving-interval-boundaries)
  in VRX tests. The added cases exposed a false two-call minimum and
  checked a legal join. All historical streams matched.
- [9B.2 Early draw grouping](#9b2-early-draw-grouping) reproduced from
  frames. At 256 calls, compact recording gained 2,384 → 4,384 host FPS
  on explicit Vulkan. At fixed calls, unordered mesh sorting saved binds.
  Isolate the producer before adoption. [New pairs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping-review.md#disabled-regression)
  confirmed the unused path cost. Plan compile time rose in 24/24 ordinary
  pairs across both series. The asteroid validation spike remains unexplained.
- [9B.3 Graph contraction and incremental updates](#9b3-graph-contraction-and-incremental-updates)
  reproduced, including a separate count of 34,571 feasible partitions.
  Keep scheduling and ordered maintenance experimental pending separate
  [pass](TODO.md#pass-adjacency) and [Flecs](TODO.md#flecs-extraction-and-revision-costs) costs.
- [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping-review.md#verification) passed.
  Radeon placement used default SDL video after forced X11 failed.
  An extra strict wildcard check found untyped calls in two unchanged
  GPU benchmark scripts outside the historical targets. No production,
  public API, independent work package or historical sample changes.

## 9B.3 Graph contraction and incremental updates

Verified 2026-12-31 on `work-model` following `af5e7b0`, preserving the
`cc82332` renderer control. [Report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contraction.md) ·
[Evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-9b3) · [Parent](#9b-grouping-and-scheduling)

Required agreement with independent contiguous orders through five vertices
and full per-view rebuilding after every edit. Preserve explicit order through
culling, storage hazards, ordered multiplicity and original selections even
for equal-valued replacements. Separate legal orders from policy, merging,
synchronization and lifetimes. Identify which comparisons warrant timing.

- [Permutations, sparse edges and Boolean products](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contraction.md#three-independent-checks)
  agreed on all 54,253 graph and partition pairs. 34,571 were feasible.
  [Twelve plan cases](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contraction.md#renderer-counterexamples)
  included both Flecs roots and copy and dispatch overwrites. Generating
  arrows first can save one pass but extends their lifetime by one step.
- [Two views](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contraction.md#ordered-views-after-edits) matched 2,736
  rebuilds over 1,368 insertions, removals, material edits and replacements.
  All 30 mutations failed comparison. Two changes with no element writes
  each invalidated one view.
- [Checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contraction.md#reproduction-and-verification) passed,
  including isolated C11 and Bake, sanitizers, equivalence and offscreen
  images at production order. [Time adjacency separately](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contraction.md#which-comparisons-warrant-timing).
  Isolate Flecs extraction and publication before considering maintained
  ordering. No candidate execution on a GPU, timing or production adoption.

## 9B.2 Early draw grouping

Verified 2026-12-31 on `work-model` following `b905e21`, with unchanged
`cc82332` controls captured before implementation. [Report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping.md) ·
[Evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-9b2) · [Parent](#9b-grouping-and-scheduling)

Required agreement with the independent oracle on original selections,
IDs, worker merges, order, effects, cuts and rejection before timing.
Compare ordinary, consecutive, binned and compact recording across
material counts and orders, asteroids, unique meshes, strict UI and
capacity-two A B A. Hold the schedule fixed, separate representation,
ordering and draw reduction, and include preparation, retention, GPU,
completed frames and tails on both backends in both orders.

- [Bounded comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping.md#equivalence-before-measurement)
  passed 330 legal streams, 88 expected rejections and 216 detected
  faults. Unordered A A B achieved two calls. Painter order required three.
- [Matched frames](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping.md#same-order-same-draws)
  kept 10,000 selections and 256 draws in 143,144 B of T1, down from
  800,000 B. Explicit Vulkan on RTX rose from 2,384 to 4,384 host FPS.
  Unique geometry and strict UI favored ordinary packets.
  [Order alone](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping.md#separating-reordering-from-draw-reduction)
  saved bindings even with every header and call retained.
- [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping.md#verification) and
  [permanent comparisons](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping.md#permanent-controls)
  passed. The private prototype carries a [disabled plan regression](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/grouping.md#disabled-costs).
  Defer adoption. No change to production recording, public APIs or the
  work package. Active timings cover one worker and one RTX device.

## 12 Work compiler

Verified 2026-12-31 on `work-model` at `cc82332`. All five prerequisites passed.
[12.1](#121-work-model) specifies the model,
[12.2](#122-reference-execution) executes the independent reference,
[9B.1](#9b1-work-equivalence) defines renderer observations,
[12.3](#123-independent-work-compiler) implements the standalone compiler
and [12.4](#124-rendering-specialization) verifies production use.

Required isolation of the work package, use of verified algorithms in
VRX, equivalent rendering, measured costs and a decision on each
specialized path. The [clean builds and shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#verification)
passed. [Graph traversal](docs/architecture.md#work-compiler) is shared.
The [measured split](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#representation-costs)
retains ranges, proven reuse directions, packet grouping and physical
lifetimes in VRX. The model permits choices that VRX rejects. The
reference stays test-only. No claim of global cost optimality.

## 12.4 Rendering specialization

Verified 2026-12-31 on `work-model` at `cc82332` against unchanged `3584321`.
[Contract](vendor/vrx/README.md#dependencies-and-liveness) ·
[Comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md) ·
[Raw controls](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-12.4) · [Parent](#12-work-compiler)

Required equal graph projections and rejection diagnostics before
integration, a private VRX → work dependency, preservation of recording
and execution contracts, and both-order comparisons of explicit frames,
fresh graphs and plans in both modes and backends. Investigate repeatable
losses and keep measured specializations.

- [990 projections](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#graph-projections)
  matched live IDs, reasons, order, copy cuts and errors. The 7F.2
  combined dependency fixture preserves A/B in public, compact, plan and
  sealed frame retries. Data retains B for a live A. Explicit B → A → C
  survives removal of A. VRX continues to reject two possible reuse
  directions without a proof.
- [Bounded replay](docs/work-equivalence.md#reusable-plans) matched 240
  legal streams, 88 rejections and 180 faults. The [renderer checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#renderer-checks)
  matched native outputs, raw T2, IDs, effects, retries and retirement.
  No worker allocations or increase in tracked retention. Corrected
  the historical audit for the additional indirect cases and opcode
  numbering while retaining the frozen comparisons.
- [Paired renderer measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#paired-graph-runs)
  put median device FPS at 0.997–1.007× control. Individual drops reversed
  in repeats. [Public repeated reads](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#separating-public-inspection-from-scheduling)
  cost 1–1.5% more in the uninstrumented comparison. The stage study
  could not isolate a traversal penalty. External timing is RTX only.
  All [applicable checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#verification)
  passed. Early draw grouping remains separate.

## 12.3 Independent work compiler

Verified 2026-12-30 on `work-model` in the working tree following `a3e5500` ([9B.1](#9b1-work-equivalence)).
[Contract and isolated build](vendor/vrx/WORK.md#build-and-test) ·
[Algorithms](vendor/vrx/WORK.md#how-a-plan-is-chosen) ·
[Evidence](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-scheduling.md#stable-order-baseline) · [Work compiler](#12-work-compiler)

Required a standalone standard C package and Bake project with a test-only
reference. Preserve cycle diagnostics, deterministic ordering, producer liveness
and explicit paths through culled work. Check coverage, storage choices,
lifetimes, actual groups and cuts against all feasible answers under matched
constraints. Include invalid inputs, force both shared writer directions,
leave the choice open and report legal extra batches separately.

The [comparison](vendor/vrx/tests/work/compiler.c) and [plan replay](vendor/vrx/tests/work/replay.c)
matched 2,145 feasible plans and 4,866 rejections and caught 16 deliberate
faults. The 154 extra batches all came from ordering. With D reading P,
explicit P → D → Q forced P first. Removing only P → D restored both choices.
Declaring Q → P instead of choosing it after culling exposed a [full graph cycle](docs/work-model.md#two-writers-sharing-one-location).
The unchanged [reference](vendor/vrx/tests/work/reference.c) passed its ten groups.

Clean exports passed GCC, Clang and isolated Bake archive tests without
renderer or platform dependencies. Address, undefined behavior and leak
checks passed. The [transfer assessment](vendor/vrx/WORK.md#rendering-specialization)
covers fixed bindings and one-class batches. Storage search can be exponential.
VRX remains unchanged as the integration control. No speed or GPU claim.

## 9B.1 Work equivalence

Verified 2026-12-30 in the working tree following `f208eb2` ([12.2](#122-reference-execution)).
[Rules and limits](docs/work-equivalence.md#from-rendering-to-work) ·
[Separate target](vendor/vrx/tests/run.sh) · [Results](docs/work-equivalence.md#batch-counts) ·
[Work compiler](#12-work-compiler) · [Grouping and scheduling](#9b-grouping-and-scheduling)

Required a mapping for every phase, matched storage and capabilities, independent
decoding of both modes' commands, selections and cuts, deliberate faults and
separate reporting of infeasibility and missed batching. The [draw](vendor/vrx/tests/equivalence/compiler.c)
and [graph](vendor/vrx/tests/equivalence/graph.c) fixtures covered contiguous,
interleaved and shuffled workers, depth ties, strict UI, effects, splits,
overwrites, order through culled work and both proven writer directions.
All 150 streams belonged to the oracle's feasible set. Both modes rejected
the [60 expected cases](docs/work-equivalence.md#storage-and-rejected-inputs),
including ambiguous reuse with two generally safe orders.

All [120 pre-decode faults](docs/work-equivalence.md#fault-controls-and-verification)
were detected, including equal-valued wrong sources, reordered effects,
changed IDs and illegal cuts. Of 36 legal results above minimum, six optimized
results occurred on unordered A B A (three calls versus two). The other 30
were in VRX reference mode. The isolated C11 reference, standalone VRX
portable and compiler tests, warnings-as-errors target and sanitizers passed.
Bounded command replay only. No timing, GPU execution or production extraction.

## 12.2 Reference execution

Verified 2026-12-30 in the working tree following `3b8cf67` ([12.1](#121-work-model)).
[Command and bounds](vendor/vrx/WORK.md) · [Interpreter](vendor/vrx/tests/work/reference.c) ·
[Tests](vendor/vrx/tests/work/cases.c) · [Work compiler](#12-work-compiler)

Required an independent standard C oracle for traces, safe storage per order, supported
partitions and minimum batch counts, with reproducible failures. All [six examples and
eleven hand counts](docs/work-model.md#checks-for-an-independent-reference) matched.
The [ten test groups](vendor/vrx/WORK.md#verification) covered invalid programs,
unsafe bindings, unsupported splits, both reuse directions and nonminimal plans.
They passed 1,364 declaration and worker layouts and rejected 25 trace faults, including
an equal-valued wrong source, a lost record and reversed effects. Reversing disjoint writes
exposed a positional comparison. [Matching each declaration with its results](docs/work-model.md#observations-and-correctness)
fixed it without changing the counts.

GCC and Clang agreed on the isolated three-file build. Address and undefined behavior
sanitizers passed. Removing the local-index check in a temporary copy reproduced the
reported failure in `repeated` at cut mask 2. Limited to five operations, eight records,
the documented functions and a fixed binding per search. No renderer comparison or
production compiler is included.

## 12.1 Work model

Verified 2026-12-30 in the working tree following `ca71099`. [Specification](docs/work-model.md) ·
[Design references](docs/research.md#decisions-in-the-work-model) · [Work compiler](#12-work-compiler)

Required a domain-independent program with operations, versioned regions, possible writes and
guaranteed initialization, shared storage, read observations, required outputs, effects and explicit
order. The [model](docs/work-model.md#what-must-run) separates producer liveness from order and
defines [reordering, group expansion, splitting and reuse](docs/work-model.md#legal-transformations)
independently of execution capabilities and optimization policy.

Checked live steps, legal and illegal orders and cuts, observations, lifetimes and counterexamples
by hand across [six cases](docs/work-model.md#worked-cases), including the
[overwrite](docs/work-model.md#two-reads-across-a-replacement) and
[dead step between ordered effects](docs/work-model.md#a-dead-step-between-ordered-effects).
The [eleven sets of expected counts](docs/work-model.md#checks-for-an-independent-reference)
fix storage and capabilities for each comparison. Markdown, affected links and Mermaid renders
passed. The specification covers finite deterministic steps. Executable verification belongs to
[Reference execution](#122-reference-execution). Renderer behavior is unchanged.

## 9. Add GPU-driven rendering incrementally

Verified 2026-12-30 at `0a50051` through 9.6 with an [independent review](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9-review.md#acceptance-and-verdict) ([original objectives](https://github.com/KenthJohan/gxplan2/blob/537d503/TODO.md#9-add-gpu-driven-rendering-incrementally), [final acceptance criteria](https://github.com/KenthJohan/gxplan2/blob/678ff78/TODO.md#9-add-gpu-driven-rendering-incrementally)). Required 9.1–9.6, both backends, correct generated outputs, repeatable benefits by workload, explicit deferrals and the shared checks. The [integrated audit](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#acceptance-audit) and [permanent controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#permanent-external-comparisons) passed. Keep the application in control of visibility, grouping and generation. No automatic policy or temporal selection was introduced. SDL device counts remain unsupported. Validation and small-write investigations remain [independent](TODO.md#direct-costs-after-9).

## 9.1 Persistent GPU tables and resident instance addressing

Verified 2026-12-29 at `0991518` and `ff7a2b0` with a [binding proof correction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/driven.md#independent-review-and-correction) ([original checklist](https://github.com/KenthJohan/gxplan2/blob/537d503/TODO.md#91-persistent-gpu-tables-and-resident-instance-addressing)). [Contracts](vendor/vrx/README.md#resident-gpu-tables) · [Verification and measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/driven.md#resident-tables) · [Evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-9/tables)

Required versioned GPU tables and independently validated direct and instanced payload selection with the same IDs, ordering, effects, full images and records as frame repacking. Both modes and both RTX backends passed through three slots, cancellation, release during sealed retry, replacement, acquisition skips and failed waits. Stale occupants and binding swaps were rejected. Layouts are application-defined. Retaining three 100k-transform copies cost 20.4 MB and 4.2–5.8 ms of setup. After the correction static reuse exceeded 3,400 FPS versus about 1,680 repacked and below 1,580 for full uploads with one draw. Keep the direct path. The paired Vulkan validation loss remains under investigation at 9.6. Incremental uploads and indirect work remain separate.

## 9.2 Incremental GPU table updates

Verified 2026-12-29 at `23b318a` ([original criteria](https://github.com/KenthJohan/gxplan2/blob/537d503/TODO.md#92-incremental-gpu-table-updates)). [Contract](vendor/vrx/README.md#incremental-gpu-table-updates) · [Results and verification](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/driven.md#incremental-updates) · [Raw evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-9/updates)

Required per-destination changes, unchanged bytes and full images through skipped and failed updates and reuse on both backends. Checked all 8B rates at 100k transforms, including 1,274 edits from step 2 to 5. Rebuild on occupancy change or unknown contents. Sorted disjoint writers cut the 7,919-run compile from 327–339 ms to about 2.6 ms. Keep 64-record pages for the measured sparse clustered workloads. Scattered changes favored repacking on RTX even when scatter reduced device time. Retain both full controls and separate CPU extraction policy.

## 9.3 CPU-generated indirect draws

Verified 2026-12-29 at `76a9887` with an [independent review and measurement check](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/driven.md#independent-review-of-93) ([original checklist](https://github.com/KenthJohan/gxplan2/blob/56a0bcb/TODO.md#93-cpu-generated-indirect-draws)). [Contract](vendor/vrx/README.md#cpu-generated-indexed-indirect-draws) · [Verification and measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/driven.md#cpu-generated-indirect-draws) · [Raw evidence](docs/data/vrx-9/indirect/)

Required full uploads, independent validation before unmap and equivalent geometry, IDs, order, effects, images and buffer contents through retry and retirement. Frame-local graphs on SDL GPU and Vulkan fetch one indexed argument per call from an upload or a covering copy. Both compile modes passed including overwrites, invalid commands and sealed release. All 30 reference checks passed. At fixed visibility the 2,001 mixed and 10k unique draws lost 15–21% and 19–29% completed FPS against instancing with counters off. Keep direct instancing and the measured CPU indirect control. GPU generation, reusable indirect plans and multi-draw remain open. Track the [direct costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/driven.md#direct-costs-after-93) in 9.6.

## 9.4 Compute visibility and argument generation

Verified 2026-12-29 at `da63781` with [independent review and measurement correction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/visibility.md#independent-review-of-94) at `b687378` ([original checklist](https://github.com/KenthJohan/gxplan2/blob/a3c5b97/TODO.md#94-compute-visibility-and-argument-generation)). [Contract](vendor/vrx/README.md#compute-generated-indexed-draws) · [Verification and measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/visibility.md) · [Raw evidence](docs/data/vrx-9/visibility/)

Required two independently culled views on one reusable plan, fixed calls, bounded variable counts, observable overflow, stable IDs, order, effects, full images and defined buffer contents. SDL GPU and Vulkan matched CPU references across full, empty, partial and overflowing frames in every slot. Guarded reads prevented stale consumption through overwrites. Binding rejection, retry, failed waits and fence retirement passed. With full uploads and two populated batches, compute gained 26–44% completed FPS over CPU indirect without draw counters on RTX, at higher GPU time. Keep it optional. Sparse results varied and larger block counts need a different scaling test. The [direct validation costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/visibility.md#direct-rendering-with-compute-disabled) remain open for 9.6. Desktop minimization timed out. Isolated virtual window checks passed.

## 9.5 Multi-draw indirect, GPU counts and occlusion

Verified 2026-12-30 at `2996dda` with a [review and draw contract correction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/runs.md#independent-review-of-95) at `2ffd8f3` ([original checklist](https://github.com/KenthJohan/gxplan2/blob/d729bb7/TODO.md#95-multi-draw-indirect-gpu-counts-and-occlusion)). [Contract](vendor/vrx/README.md#compatible-indexed-runs) · [Results and verification](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/runs.md) · [Raw evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-9/runs)

Required matched individual, grouped and device-counted work, independent bounds, ordering, effects, overwrites and separate conservative occlusion. All RTX images and defined outputs matched, including the 65,535-slot boundary. Native Radeon images agreed. SDL Vulkan supports fixed runs. GPU counts require native support. The advertised native maximum exceeds the addressable argument range. On RTX, fixed grouping won all 84 light pairs. Device counts gained 25.3% median on sparse unique geometry but little across the mixed empty sweep. Keep repeated instancing and application-specific occlusion controls. No automatic selection. [Validation and upload costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/runs.md#disabled-costs) remain open.

## 9.6 Integrated verification and strategy selection

Verified 2026-12-30 at `0a50051` with an [independent review](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9-review.md) against [678ff78 and its checklist](https://github.com/KenthJohan/gxplan2/blob/678ff78/TODO.md#96-integrated-verification-and-strategy-selection). Required matched rendering and disabled costs, full-upload CPU plan, scalable scans, occupancy and coverage controls, isolated optional features, rejection and retirement, complete five-path comparisons and a decision by workload. [Report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md) · [Raw evidence](docs/data/vrx-9/integrated/) · [Reproduction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#reproducing-the-experiments).

Use one generated instanced draw per populated repeated view, fixed compatible mixed runs and device counts for large sparse unique runs on capable Vulkan. Keep sparse and sorted CPU controls. Hierarchical prefixes won at 1,025 blocks on native RADV, with no consistent RTX crossover. The direct arena stride proof won 27/32 completed 100k pairs. Defer automatic selection, general occlusion, descriptor and mesh policies. Tail variation, hardware limits and remaining direct costs are recorded separately.

## Proposed API for out-of-order recording across windows

Verified 2026-12-28 in the working tree following `1e695ee`. [Contract](vendor/vrx/README.md#recording-across-windows) · [Flecs example](examples/flecs_modules/src/Vrx.c) · [Image checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-windows/windows.log) · [Measurements and reproduction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/windows.md) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-windows/checks.log)

Explicit passes bind a renderer-owned target once. The existing draw pass ID preserves independent phase ordering, also covering clear-only passes without a second destination on draws. One renderer shares the device, geometry and compatible pipelines. Frame begin and release reject foreign and stale handles. Release drains outstanding work before slot reuse. The original slot and 15 additional windows share a format. Graphs retain one frame color.

SDL GPU and Vulkan in both compile modes matched every pixel of independent A10 → A20 and B10 → B20 → B30 references after recording B30, A20, B10, A10 and B20. A kept presenting through B minimization, resize, closure and recreation. B also continued after A closed. RTX and lavapipe passed the window tests. Radeon passed offscreen placement with the default SDL driver. Target release can stall other views. The [paired controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/windows.md#checking-slow-runs) found no sustained large slowdown on the five retested workloads.

## Incremental Flecs example

Verified 2026-12-27 in the working tree following `bbdac85`. [Build and controls](examples/flecs_incremental/) · [Public element API](vendor/vrx/include/vrx/vrx_elements.h) · [Window comparisons](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-flecs-incremental/views.csv) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-flecs-incremental/checks.log)

The [example](examples/flecs_incremental/) preserves the previous revision beside the current one through material replacement, a Flecs table move with a stable handle, deletion and reuse with a new generation. Cancelling a replacement preserves both tables and handle maps. The title separates published slot ranges from frame uploads. [Smoke runs](examples/smoke.sh) cover incremental extraction and full rebuilding on SDL GPU and native Vulkan. All 48 per-view image comparisons and 22 keyboard captures matched on RTX. Radeon coverage was offscreen placement only. No timing comparison was made.

### Flecs systems for the incremental example

Verified 2026-12-27 in the working tree following `bbdac85`. [Main](examples/flecs_incremental/src/main.c) owns the world, imports [Tiles](examples/flecs_incremental/src/Tiles.c) and [Vrx](examples/flecs_incremental/src/Vrx.c) and runs both draw systems through `ecs_progress`. Tiles runs with Flecs alone. Live entities carry their handles. Only the previous view needs a saved list of handles and poses. Removed `scene_init` and the entity array. Both RTX backends reproduced the original [70 windows and titles](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-flecs-incremental/checks.log) on two repeats after one delayed SDL capture.

## 8D. Consolidate internal data structures

Verified 2026-12-26 in the working tree following `b99f946`. [8C inventory](docs/vrx-storage.md) · [Combined comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/refcount.md#paired-recording) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/refcount.md#shared-checks) · [Conditional experiments](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/refcount.md#decision)

[8D.1](#8d1-share-checked-array-growth-and-reservation), [8D.2](#8d2-unify-graph-join-layout-calculations), [8D.3](#8d3-evaluate-one-payload-per-joined-operation) and [8D.4](#8d4-share-atomic-reference-counting) passed against their predecessors. Both backends preserved commands, generated tables, images, buffers, diagnostics and retirement against 8C (`24470ed`). The public API, allocation-free worker recording, independent validation and fence ownership are unchanged. The shared helpers added no allocations or repeatable regression beyond control variation. Keep the smaller joined payload and the [device-heavy and asteroid follow-up](TODO.md#follow-up-from-8d3). Timing covers one RTX system. Defer 8D.5 until allocation time warrants it and 8D.6 until another production heap is needed.

## 8D.4 Share atomic reference counting

Verified 2026-12-26 in the working tree following `b99f946`. [Contract](vendor/vrx/README.md#cpu-revision-ownership) · [Lifetime checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/refcount.md#lifetime-checks) · [Allocation and retention](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/refcount.md#allocation-and-retention) · [Decision](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/refcount.md#decision) · [Raw evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-8d/refcount)

[Element revisions, pages](vendor/vrx/src/rendering/recording/elements.c) and [plans](vendor/vrx/src/rendering/compiler/execution.c) now share [relaxed checked retain and acquire-release final decrement](vendor/vrx/src/core/refcount.h) under a live owner. Publication, page uniqueness and destruction stay local. Saturation preserved the count. Partial construction, cancellation, replacement with two earlier readers and concurrent release passed with one destruction per object. Two readers allocated nothing and held 28,104 extra bytes across a one-page replacement at 100k slots. The shared checks passed on both backends. Across 204 RTX pairs FPS rose 0.09% and process CPU fell 0.17%, within unchanged variation. The short windows measure overall frame costs.

## 8D.3 Evaluate one payload per joined operation

Verified 2026-12-26 in the working tree following `ed0a0e5`. [Contract](vendor/vrx/README.md#performance-boundaries) · [Layout and retry](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/payloads.md#layout-and-retry) · [Group sweep](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/payloads.md#group-count-and-traversal) · [Decision](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/payloads.md#decision) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/payloads.md#shared-checks) · [Raw evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-8d/payloads)

Required an equal-work comparison with 8D.2 of separate columns and a union selected by work kind. Fresh and reused plans covered shuffled recording, sealed retries, empty, device-only, mixed and culled work with group count independent of draws. Both backends passed the shared checks with equivalent commands, tables, outputs, diagnostics and retirement. Worker recording and plan binding remained allocation-free.

Keep the union. Occupied storage fell by 8 B per join plus 88 B per declaration on x86-64. After 256 copies the plan retained 41,432 B instead of 63,968 B. Warm traversal cost 0.036 ns more per group there. Across 204 RTX pairs median FPS fell 0.11% and CPU rose 0.15%, within unchanged variation. Short windows on one RTX showed larger costs on some [device-heavy and asteroid cases](TODO.md#follow-up-from-8d3). The 32-bit check required GCC `-malign-double` for the existing ABI.

## 8D.2 Unify graph join layout calculations

Verified 2026-12-26 in the working tree following `88127d0`. [Contract](vendor/vrx/README.md#performance-boundaries) · [Layout and retry](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/joins.md#layout-and-retry) · [Allocation and scratch](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/joins.md#allocation-and-scratch) · [Paired recording](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/joins.md#paired-recording) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/joins.md#shared-checks) · [Raw evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-8d/joins)

Required one checked calculation of aligned offsets and active bytes per graph path before a single reservation. Both paths use [core/layout.h](vendor/vrx/src/core/layout.h) and bind views after growth. Empty and maximum counts, overflow, transient inputs, forced relocation on sealed retry and active clearing after a peak passed. Column order, shared scratch, retained capacity and the public API are unchanged. The package now uses GNU C11 for alignment.

All 24 join, 42 array, 76 memory and 152 graph audit rows matched 8D.1. No extra allocations. Worker recording and plan binding remained allocation-free. Both backends passed the shared checks with equivalent commands, tables and outputs. Across 204 RTX pairs median FPS rose 0.33% and process CPU fell 0.31%. Repeats found no regression beyond control variation. Timing covers short windows on one RTX. The optional 32-bit portable check required GCC `-malign-double` for the existing ABI.

## 8D.1 Share checked array growth and reservation

Verified 2026-12-26 in the working tree following `8a4d526`. [Contract](vendor/vrx/README.md#performance-boundaries) · [Failure and retry](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/arrays.md#failure-and-retry) · [Allocation and reuse](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/arrays.md#allocation-and-reuse) · [Paired controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/arrays.md#final-comparison) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/arrays.md#shared-checks) · [Raw evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-8d/arrays)

Required checked addition, doubling, byte size and capacity conversion with unchanged ownership, diagnostics, initial sizes and reuse. Six growing and seven exact arrays use [private helpers](vendor/vrx/src/core/array.h) that return storage by value. Six specialized resizes remain local. Zero, exact fit, first and repeated growth, overflow, allocation failure and retry passed. Failed reservations preserve live data and counts. A later model allocation failure restored the sealed producer prefix and both compile modes passed independent validation on retry.

The unchanged control matched 8C. All 42 allocation observations, 152 graph audit rows and output hashes matched after migration. No worker allocations or public API changes. Both backends passed the shared checks. Across 204 RTX pairs median FPS and CPU changed by −0.16% and +0.18%. Focused repeats found no repeatable regression beyond control variation. Short timing windows on one RTX limit tail comparisons. Peak capacity stays retained.

## 8C. Evaluate temporal scheduling and frame budgets

Verified 2026-12-26 in the working tree following `8d86719`. [Experiment contract](vendor/vrx/README.md#temporal-selection-experiment) · [Required work and retirement](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/temporal.md#required-work-and-retirement) · [Request outcomes](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/temporal.md#request-outcomes) · [Decision](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/temporal.md#decision) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/temporal.md#shared-checks) · [Raw evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-8c)

Required stable pre-recording selection without dependency rebuilds, bounded backlog and freshness, mandatory work through overload, and safe retirement on SDL GPU and native Vulkan. Two compiled producer choices and two root sets preserved both views, the shared minimap and observable copy. Rebuilding both layers crossed skipped revisions. Shuffled requests, cuts, resize, replacement, cancellation, failure, late completion and slot reuse passed. A failed writer keeps the newest queued input and earliest unserved deadline.

Retain a renderer policy only for repeated gains in completed misses or tails at comparable rates and equal quality. Both corrected RTX runs covered 57,344 timed frames each. Queue depth stayed at one or less, age at two or less and no refresh missed its deadline. Priority halved age-two frames in bursts, but the SDL gain reversed on repeat. Sustained error exceeded both application controls. Measured CPU and GPU estimates selected the same work. Keep selection experimental. Timing serialized completion on small targets. All 600 supported [disabled windows](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/temporal.md#disabled-controls) passed, with three bgfx capacity exclusions and two changed placements. Production and public APIs remain unchanged.

### Retained view image checks

Verified 2026-12-26 with [8C](#8c-evaluate-temporal-scheduling-and-frame-budgets). The [three-slot reference](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/temporal.md#retained-views) matched full rebuilds on RTX and Radeon, both backends and modes. Persistent-only reversed depths and stale camera changed 40 and 176 pixels. A compatible pipeline reused its plan. A different instance layout failed while mapped, then rendered on a new plan while both older images kept matching their original references.

## 8B. Persistent render descriptions and incremental ECS updates

Verified 2026-12-26 in the working tree following `5a119db`. [Contracts](vendor/vrx/README.md#persistent-render-descriptions) · [Binding and paired controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#binding) · [Materials](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#sampled-materials) · [Flecs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#flecs-updates) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#shared-checks) · [Raw evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-8b)

Required stable renderer identities across ECS changes, safe replacement with two earlier readers, independent plan compatibility, exact changed ranges and equal-work comparisons with full rebuilds. Immutable CPU revisions passed handle reuse, cancellation, geometry, material, pipeline and layout changes, both views and three-slot image checks. All 268 material trials and 432 Flecs trials passed on SDL GPU and native Vulkan. Keep persistence optional. Resolving retained keys cost 5.4% FPS for binned materials. Exact extraction still saved work at 10% changes, but publication and per-view costs outweighed it. Carry exact ranges and a full rebuild control into 9. GPU updates remain unmeasured.

The 8.1.3 and 8.5 follow-ups isolated version sharing and read permissions, kept pre-unmap rejection, and verified zero binding allocations and no compatible-frame rebuilds. Retain the ordered alias scan and indexed permissions. Compared with fresh recording the combined plan saved 12.6% / 6.4% process CPU for 128 producers on SDL / Vulkan. The 10k resident loss narrowed to 3–4% FPS and the 96-body scene lost FPS despite lower CPU. The [100k order reversal](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#repeated-reads-and-allocation) did not recur under default or fixed allocator settings. Both devices caught every [deliberate draw omission](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#observable-draw). All 600 supported [external windows](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#external-comparisons) passed on RTX. Three bgfx scale points exceeded capacity. Keep the [remaining frame costs](TODO.md#follow-up-from-8b) open.

## 8. Optimize physical passes and transient memory

Verified 2026-12-25 in the working tree following `242a0e6`. [Execution plans and lifetime analysis](#81-execution-plans-and-lifetime-analysis) · [Physical render-pass optimization](#82-physical-render-pass-optimization) · [Transient resource ownership and pooling](#83-transient-resource-ownership-and-pooling) · [Upload placement and staging budgets](#84-upload-placement-and-staging-budgets) · [Integrated verification](#85-integrated-verification)

All five subsections passed. Compatible frames reuse one schedule per root choice. A read growing across an unordered overwrite requires a new revision. Storage sharing respects overlapping lifetimes, export boundaries and in-flight slots. Adjacent compatible passes merge while incompatible groups stay separate. Both policies preserved live order, effects, images and buffer contents on SDL GPU and native Vulkan. Standalone analysis and explicit frames remain available. Keep reuse opt-in and regular staging public. [Verification for 8B](#8b-persistent-render-descriptions-and-incremental-ecs-updates) covers binding costs, observable draw execution and the 7I comparison. [Repeated transforms](TODO.md#follow-up-from-821), [adjacency](TODO.md#follow-up-from-822), [mixed uploads](TODO.md#follow-up-from-83) and [small writes](TODO.md#follow-up-from-84) remain independent.

## 8.5 Integrated verification

Verified 2026-12-25 in the working tree following `242a0e6`. [Combined plan](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integration-8.md#combined-plan) · [Matched history](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integration-8.md#matched-history) · [Permanent comparisons](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integration-8.md#external-comparisons) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integration-8.md#shared-checks) · [Raw evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-85)

Required equal useful work in both orders and backends against 7F.2, 7H and 7I, individual controls for reuse, merging, pooling and upload policy, and verification of growth, invalidation, attachment chains, independent and shared views, culling, effects and retirement. All 60 debug cases and 472 timed windows passed. Use common scenes for the historical APIs and rebuild the identical current plan to retain transient declarations. Work, transfers, capacity, setup, CPU, GPU, completed FPS and drained tails are recorded separately.

On RTX the combined workload reduced four passes to two and retained 49,224 B instead of 98,448 B across three slots. Merging cut optimized GPU P50 by 24% / 28% on SDL / Vulkan. Adaptive quotas saved three copy regions only in optimized mode. Reuse helped repeated reads but cost CPU with 128 producers, 10k resident inputs and 256 sampled textures. All 344 supported five-path windows, 226 matched external graph windows and 30 binned repeats passed. Three bgfx scale points exceeded capacity. Timing covers one GPU and short tails. Both devices passed placement. Renderer behavior and defaults are unchanged.

## 8.4 Upload placement and staging budgets

Verified 2026-12-25 in the working tree following `1496235`. [Contract](vendor/vrx/README.md#frame-allocation) · [Publication and slot reuse](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/upload-budgets.md#demand-and-publication) · [Placement](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/upload-budgets.md#native-placement) · [Scheduled quotas](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/upload-budgets.md#scheduled-quotas) · [Small writes](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/upload-budgets.md#small-writes) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/upload-budgets.md#shared-checks)

Checked source partitions preserve GPU slot strides and the shared cursor for unknown demand. Joined producer reservations survive partial culling. Only live indexed batches add generated records. All eight native routes in both modes passed on RTX and Radeon, including memory and budget rejection, alignment, cancellation after partial writes, corruption, failed waits and readback. At equal capacity, adaptive quotas lowered median and P99 latency on both backends in both orders. Fixed thirds rejected 300 manifests and failed 50 suffix allocations per 500 frames. Adaptive required no retries.

With packing and validation timed, direct write-only matrices raised fixed-bin recorded throughput 19% on RTX and 16% on Radeon at unchanged peak Vulkan allocation. Live gains varied with preparation and RTX recorded completion P99 increased. Keep regular staging public, direct matrices and bounded adaptive quotas private, and extra local staging and fixed thirds as controls. For 8,192 ordinary five- and eight-byte writes, reversed builds with varied validation and entry positions favored blocks of 128. Keep validation. [Individual costs remain open](TODO.md#follow-up-from-84).

## 8.3 Transient resource ownership and pooling

Verified 2026-12-25 in the working tree following `062eee9`. [Contract](vendor/vrx/README.md#transient-ownership-and-pooling) · [Lifetime and output checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/transients.md#lifetime-and-output-checks) · [Capacity](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/transients.md#capacity) · [External controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/transients.md#external-controls) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/transients.md#shared-checks)

Plans compile whole-slot lifetimes per root choice through physical pass boundaries and exit for exports. Active sizes grow or shrink without rebuilding the plan. Each in-flight slot retains its own compatible allocations. SDL reuses whole objects. Vulkan also aliases matching color images with a memory dependency before the new layout transition. Borrowed views, registrations and frame uploads stay separate.

Two readers, inherited bytes, overlapping and incompatible uses, cancelled and failed submissions, delayed waits and exported results passed. A changed target and an unbacked vertex bind failed before unmap and allowed retry. Both modes and pass policies matched independent allocations on SDL GPU and native Vulkan on RTX and Radeon. Across nine frames, peak live demand was 34,072 B. Pooling reduced peak retained capacity from 157,128 to 107,400 B and total newly allocated capacity from 462,936 to 110,728 B with 60 hits and 39 misses against 0 and 99. These figures measure payload capacity. Vulkan aliases still require separate image objects and views. Textures are whole single-sample color attachments. External readers finish before slot reuse.

The [explicit mixed upload control](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/transients.md#mixed-upload-timing) was 8.4% slower at the median over 12 paired runs. Recording time varied with run order. [Attribution remains open](TODO.md#follow-up-from-83).

## 8.2 Physical render-pass optimization

Verified 2026-12-25 through [8.2.2](#822-merge-compatible-render-passes) in the working tree following `a65949f`. [Draw contract](vendor/vrx/README.md#draw-contract) · [Physical passes](vendor/vrx/README.md#physical-render-passes) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/passes.md#shared-checks)

[Effective matrix validation](#821-validate-array-transforms-before-pass-merging) and pass grouping passed together. Merged and separate execution check the same recorded geometry, state, array matrices and complete indexed selections before unmap. The schedule and lifetimes retain every live group.

## 8.2.2 Merge compatible render passes

Verified 2026-12-25 against 8.2.1 (`a65949f`). [Rejection and retry](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/passes.md#physical-boundaries-and-rejection) · [Four-view warm-ups](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/passes.md#four-view-warm-ups) · [Counts and traffic](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/passes.md#pass-counts-and-traffic) · [Frame cost](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/passes.md#frame-cost) · [External controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/passes.md#external-controls)

At fixed smallest-ready-ID order, both modes on SDL GPU and native Vulkan combined the clear and two compatible loads into one pass, with zero preserve loads and one store. Observable groups, independent clears and intervening copies or dispatches stayed separate. Fresh graphs and reused plans preserved empty groups, varying draw counts, roots, intermediate pixels, full images, buffer data, effects and slot retirement. Missing, duplicate or swapped groups, indexed/array exchanges with IDs and counts intact and stale inherited transforms failed while mapped. Restored commands succeeded.

Reversing the historical workloads moved a native submission spike between scenes. Two isolated pilots preceded the 101-frame comparison. In two RTX sweeps, the three-draw chain gained 23.2% / 25.3% median paired completed FPS on SDL / Vulkan. At 768 inputs the optimized gains were 2.9% / 4.3%. Reference gains were below 1% with variable tails. Attachment savings are estimates. [Alternative scheduling](TODO.md#follow-up-from-822) remains open.

## 8.2.1 Validate array transforms before pass merging

Verified 2026-12-25 in the working tree following `5c2454f`. [Draw contract](vendor/vrx/README.md#draw-contract) · [Rejection and retry](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/transforms.md#rejection-and-retry) · [Submission cost](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/transforms.md#submission-cost) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/transforms.md#shared-checks)

Fresh graphs and reused plans in both modes on SDL GPU and native Vulkan checked each effective array matrix against its independently recorded value. Matrix-only swaps across a copy or dispatch with identical geometry and a missing update within one pass failed before unmap with the same slot and no submission. Restoring the commands permitted retry and matched the full reference image and buffer. Valid inherited matrices passed.

Against 8.1.3, the check retained 64 B more per emitted array draw. With 100k repeats on RTX, paired median submission grew by 1.79–2.23 ns per draw. [Repeated-value storage](TODO.md#follow-up-from-821) remains open. Merging remained disabled until [8.2.2](#822-merge-compatible-render-passes).

## 8.1 Execution plans and lifetime analysis

Verified 2026-12-24 through [8.1.3](#813-verify-reuse-and-measure-frame-cost) on `3d1ddb0` with the verification probes in this change. [Contracts](vendor/vrx/README.md#reusable-execution-plans) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/reuse.md#shared-checks)

[Setup](#811-compile-a-reusable-plan) and [dynamic frames](#812-populate-dynamic-draw-lists) passed with merging and pooling disabled. The scheduling unit is a group. Compatible frames reuse the selected schedule and lifetimes without further graph compilation. Submission independently checks each frame's commands.

| Change | Required behavior |
|---|---|
| Add, remove or hide objects, change camera, transforms, draw or instance counts, depth or dispatch dimensions | Populate the current frame within declared groups, ordering rules and access bounds. Reuse the plan. |
| Switch declared outputs, including scene and overlay | Select the corresponding live work and lifetimes, preserving observable effects. Reuse the plan. |
| Replace compatible meshes, materials or pipelines, resize a compatible target or grow a buffer | Rebind or reallocate as needed. Recheck layout, coverage, sharing and synchronization assumptions. Reuse the plan when they hold. |
| Change graph operations, ordering rules, effects or dependencies, or require a different layout or sharing contract | Reject use of the old plan for that change. Compile a new definition explicitly. Invalid frame data and budget failures remain errors. |

## 8.1.3 Verify reuse and measure frame cost

Verified 2026-12-24 in the working tree following `3d1ddb0`. [Build counts and execution audit](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/reuse.md#counting-builds-and-checking-execution) · [Frame costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/reuse.md#paired-frame-cost) · [Memory checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/reuse.md#scratch-and-retained-capacity) · [Shared inputs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/reuse.md#shared-inputs-and-independent-validation)

In both modes, nine compatible frames through 10k draws, instance changes, shrinkage, replacement and buffer growth kept one definition, one dependency build and two schedules. A new read across an overwrite failed until explicit replacement added the dependency. The replacement supported a second frame. Both backends preserved execution, output and retirement for the 13-scene audit. With matching generations both paths reproduced 7H command and table bytes and 7F.2 unchanged bytes and decoded references.

On RTX, 100k repeated reads recovered setup in a frame and gained about 26% completed FPS. The 10k resident plan lost 14–15% and binding 128 producers roughly halved SDL throughput. Compact compilation improved with variable FPS. Shared-input checks beat binary search on permuted arrays but lost against 7H.1. Exact pre-unmap rejection remains required. [Binding](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/elements.md#binding) and [shared-input](TODO.md#shared-inputs-after-813) costs stay open. No production strategy changed.

## 8.1.2 Populate dynamic draw lists

Verified 2026-12-24 in the working tree following `c0d7f22`. [Contracts](vendor/vrx/README.md#reusable-execution-plans) · [Verification and controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/dynamic-lists.md)

Each frame retains a plan choice and a fresh slot generation. Exclusive workers append zero or more draws per group in their arenas. The join validates layouts, generations, active ranges, coverage, sharing and current selections before culling. A read growing across an overwrite failed unless setup already ordered the reader first. Empty lists preserved live clears and effects. Cancellation, skips, empty and failed frames, stale handles, compatible growth, replacement and delayed fences across all three slots preserved earlier bindings and later reuse.

Both paths share ordering, batching, table generation, emission and submission. Both backends and modes rejected swapped IDs, valid vertex offsets across copies and dispatches, and [indexed substitutions](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/dynamic-lists.md#selection-and-memory-cost) before unmap. Restored commands succeeded. Split, combined and parallel cases passed. The [Flecs example](examples/flecs_render_graph/) compiled once through population, projection, arrow range, dispatch and root changes. [Window and title checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/dynamic-lists.md#window-and-title-checks) matched fresh recording and verified the cancellation error.

The independent geometry check adds 56 B per emitted graph draw on x86-64. Sharing checks compare declared version pairs. [8.1.3](#813-verify-reuse-and-measure-frame-cost) measures reuse and cost. Merging and pooling remain open.

## 8.1.1 Compile a reusable plan

Verified 2026-12-24 in the working tree following `e4089be`. [Contracts](vendor/vrx/README.md#reusable-execution-plans) · [Plan tests](vendor/vrx/tests/plans.c) · [Verification and controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/plans.md)

One build owns the stable declarations, validates every branch and produces a schedule per declared root set. Fresh analysis matched live order, dependencies, copy cuts, diagnostics and single-queue lifetimes. Independent expectations covered 648 partial updates, interleaved views and texture subresources. Imported color loads fail before culling with work and version IDs. Order through dead work and observable effects survive selection. Empty draw lists conservatively retain declared inputs. Only guaranteed writes initialize values.

Each revision retains compact steps, synchronization scopes and one physical pass per live render group. Frames kept their selections through declaration release, further compilation, replacement and owner release. The [frame-local audit](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/plans.md#frame-local-regression-checks) preserved successful execution outputs. At this stage frames selected metadata only. [8.1.2](#812-populate-dynamic-draw-lists) adds dynamic recording and execution. Reuse cost, pooling and merging remain open.

## 7I. Readable render graph API and Flecs example

Verified 2026-12-24 in the working tree following `a5b6994` against unchanged `92c15e2`. [Contract](vendor/vrx/README.md#graph-compilation) · [Example](examples/flecs_render_graph/src/graph.c) · [Shared checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/recording.md#shared-checks)

All three subsections passed. A reader can follow extraction, both draws, the dispatch and presentation in one function. Named selections replace positional updates. The [8.1 control](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/recording.md#execution-control-for-81) preserves the 7H command and table bytes. The [Radeon color follow-up](TODO.md#follow-up-from-7h4) remains independent.

### 7I.1 Publish graph counts from compilation

Verified 2026-12-24 against `92c15e2`. [Count-only checks](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7i/counts) · [Window evidence](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/recording.md#window-and-title-checks)

The compiler reports declared and scheduled logical operations across all kinds. Explicit and failed compiles report zero. Skips retain counts and execute no work. **G** reads statistics after end, with three declared groups and one or three live. Both modes matched public inspection, including clear-only, target-free, culled and recompiled frames. All 84 title comparisons preserved commands and upload bytes without another application graph build.

### 7I.2 Record each graph operation once

Verified 2026-12-24 against `92c15e2`. [Public API](vendor/vrx/include/vrx/vrx_record.h) · [Recording and validation](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/recording.md#from-extraction-to-presentation) · [Tests](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7i/gpu.log)

Exclusive workers record named arrays, draws, color actions, copies and dispatches. Joining resolves forward references, subranges and exact versions before culling. Shuffled workers, stale bindings, dead invalid groups, retries, cancellation and fence reuse passed. Frozen selections rejected substitutions across copies and dispatches before unmap. The overlay records first, both producers precede it when live and **V** selects only the presentation root. Standalone analysis and the pinned matrix control remain available.

### 7I.3 Verify the example and graph workloads

Verified 2026-12-24 against `92c15e2`. [Audit](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7i/graph/audit.csv) · [Paired frames](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/recording.md#paired-frame-cost) · [Investigation](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/recording.md#regression-investigation)

Both modes on SDL and Vulkan matched seven paused cases, 1,344 window attempts and 52 graph rows, including live work, dependencies, exact outputs, native transfers and retirement. The first implementation lost about 21% resident throughput. Direct access expansion and shared name indices brought paired 10k resident FPS about 51% above control on both backends. Compact frames retain a small compile cost and additional arena storage. Their FPS varied across repeats. Timings and paused comparisons cover RTX only.

## 7H. Generic instance data and unified frame allocation

Verified 2026-12-22 at `33e85b4` against the checklist in `79c87b0`. [Frame allocation](vendor/vrx/README.md#frame-allocation) · [Draw contract](vendor/vrx/README.md#draw-contract) · [Controls for 8.1](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compact-asteroids.md#graph-control-for-81)

All four subsections and shared checks passed. [7H.1](#7h1-isolate-the-command-validation-regression) established validation controls. [7H.2](#7h2-unified-frame-allocation-and-layout-ownership) unified vertex, index, storage and instance allocation. [7H.3](#7h3-instance-addressing-and-independent-validation) verified application layouts, selected versions and independent rejection. [7H.4](#7h4-compact-asteroid-data-and-integrated-verification) matched outputs on both RTX backends and retained inline array matrices. [8.4](#84-upload-placement-and-staging-budgets) revisited small writes. [Selection cost](TODO.md#shared-inputs-after-813) remains open.

## 7H.4 Compact asteroid data and integrated verification

Verified 2026-12-22 at `33e85b4` against the checklist in `79c87b0`. [Example](examples/flecs_render_graph/) · [Results and reproduction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compact-asteroids.md) · [Samples](docs/data/vrx-7h4/asteroids/) · [Graph control](docs/data/vrx-7h4/graph/)

The 16 B and 64 B layouts reproduced both roots through resize and population changes on RTX. All 1,344 attempts passed, including arrows, skips and slot reuse. With inspection off, separating payload and addressing showed variable FPS at 96 bodies and gains at 512. Projection setup was outside timing. Caller, placement, Flecs and shared checks passed. Both runs preserved T2, tables and decoded references in both modes across 52 graph audits.

The paused image results above cover RTX 5080. An [independent comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compact-asteroids.md#cross-device-projection) found small color differences on Radeon Vulkan. The [shader follow-up](TODO.md#follow-up-from-7h4) leaves the 8.1 matrix control unchanged.

## 7H.3 Instance addressing and independent validation

Addressing and record checks verified 2026-12-22 at `4a01bee` against the checklist in `7652ee8`. [Contract](vendor/vrx/README.md#draw-contract) · [Results and reproduction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/instance-addressing.md) · [Paired steps and cumulative costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7h3/comparison.csv) · [Graph audit](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7h3/graph/audit.csv)

Both modes and backends passed the 10k-input comparison with a Flecs producer, matrix and byte addressing, three lookup designs and ordered and permuted reads across 1, 100 and 10k arrays. Checked owner IDs and frozen selections rejected same-array and cross-array substitutions before unmap, including splits, retries and reuse. Mixed strides, graph, placement, Flecs and shared checks passed. On Ryzen and RTX, permuted arrays improved over binary search. Ordered shared input [lost throughput against 7H.1](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/reuse.md#attribution-and-limits). The optional bgfx toolchain was unavailable.

Graph reads verified 2026-12-22 on `80247d1` plus this change. [Independent evaluation](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/instance-addressing.md#graph-selection-boundaries) exposed valid addresses selecting the wrong version. [Cumulative group boundaries](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/instance-addressing.md#group-verification) rejected draw exchanges across copies and dispatches before unmap while preserving retry and record checks. Empty groups, array draws, splits, combinations, restored bytes and images, graph audits and shared checks passed. Explicit timings cannot isolate graph submission cost.

## 7H.2 Unified frame allocation and layout ownership

Verified 2026-12-22 on `441c529` plus this change. [Contracts](vendor/vrx/README.md#frame-allocation) · [Results and reproduction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/frame-allocation.md) · [Paired validation](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7h2/gpu/pairs.csv) · [Graph audit](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7h2/graph/audit.csv) · [CPU controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7h2/cpu/summary.csv)

One allocator preserved atomic failure, independent bulk writes, typed reservations through merging and culling, selected copy and compute reads, matrix output and lifetime. Both backends rejected ordinary storage and incompatible layouts. Matched 7G, graph, placement, Flecs and shared checks passed. On Ryzen and RTX, compiler validation cost increased and submission deltas reversed with placement. [Small writes](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/upload-budgets.md#small-writes) still regressed. [7H.3](#7h3-instance-addressing-and-independent-validation) addressed absolute matrix indexing and same-layout substitution.

## 7H.1 Isolate the command validation regression

Verified 2026-12-22 on `25474ed` plus this change. [Investigation](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/command-validation.md) · [Pairs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7h1/history/pairs.csv) · [Code placement](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7h1/layout/offsets.csv) · [Matrix control](docs/data/vrx-7h1/graph/)

Matched 6L, 7C, 7D, 7E and unchanged 7G explicit work, isolated probes and paired validation costs, checked substitution and reproduced 7F.2 outputs in both modes. Graph audits and shared checks passed. Unique resident validation regressed in all 7G pairs on Ryzen and RTX. Draw checks and code placement contributed. Instruction costs remain unresolved. Both modes accepted a substituted owned index until [7H.3](#7h3-instance-addressing-and-independent-validation). No production changes.

## 7G. Flecs render graph example

Verified 2026-12-20 on `b0fd12c` plus this change. [Example](examples/flecs_render_graph/) · [Probe](benchmarks/vrx/gpu/asteroids/run.sh) · [Results and API observations](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/asteroids.md) · [Samples](docs/data/vrx-7g/)

Both RTX backends matched paused images, velocity arrows and fresh geometry across population changes. Root selection culled the overlay and dispatch while preserving recorded draws and entry transfers. Inspection toggles, skips, slot reuse and shared checks passed. Inspection adds a second schedule. Window coverage used one display.

## 7. Add dependency-driven scheduling and the render graph

Verified 2026-12-20 through [7F](#7f-integrated-verification) on `973d5b4` plus this change. [Contracts](vendor/vrx/README.md#logical-work-and-resources) · [Architecture](docs/architecture.md#current-logical-declarations) · [Evidence](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/execution.md)

A draw recorded before culling and its camera upload reads the generated vertices on SDL GPU and Vulkan. [7A](#7a-logical-work-and-resources) and [7B](#7b-dependencies-and-liveness) check independent branches, partial overlaps, explicit versions, side effects, cycles and dead outputs. [7C](#7c-compiler-integration), [7D](#7d-scheduled-copies) and [7E](#7e-compute-and-synchronization) lower live groups, transfers and compute in dependency order. Explicit frames preserve caller sequencing. Execution uses a single queue and one physical pass per live render group. Version age and priority remain in [8C](#8c-evaluate-temporal-scheduling-and-frame-budgets).

## 7F. Integrated verification

Verified 2026-12-20 on `973d5b4` plus this change. [7F.1](#7f1-graph-construction-and-storage) isolated construction and memory costs. [7F.2](#7f2-integrated-execution) compared those candidates to 7E at equal physical work on both backends. Shared checks and [permanent controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/execution.md#permanent-comparisons) passed. Keep the public schedule and sorted reasons, and use compact publication in the compiler. Performance results cover one RTX system and the measured workloads.

## 7F.2 Integrated execution

Verified 2026-12-20 on `973d5b4` plus this change. [Contract](vendor/vrx/README.md#graph-compilation) · [Report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/execution.md) · [Samples](docs/data/vrx-7f2/) · [Runner](benchmarks/vrx/gpu/graph/README.md)

Compare publication, pair lookup, split fields, access sizing and sequence reuse in both orders at equal work. Verify schedules, diagnostics, T2, tables, outputs, synchronization and retirement. Separate culling, sharing and entry transfers. Compare access, arc and live pair counts, concurrent peaks and retention on repeated and unique inputs, chains and small frames after peaks. Include explicit 6K and 6L and five-path controls.

All 364 audits and four timing rounds passed. Compact live publication improved repeated reads without lowering builder peak. Defer pair insertion and split fields given unique-grid costs, exact sizing given heap sensitivity and sequence reuse given mixed frame results. Entry uploads survived partial culling.

## 7F.1 Graph construction and storage

Verified 2026-12-20 on `f627b52` plus this change. [Contract](vendor/vrx/README.md#dependencies-and-liveness) · [Graph tests](vendor/vrx/tests/graph.c) · [Report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph.md#graph-construction-and-storage) · [Samples](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7f1) · [Runner](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/run.sh)

Compared unchanged 7B and 7E at 1–100k reads, concurrent peaks, pair construction, scratch ownership, adjacency and field layout across shuffled shapes in both orders. Live schedules, reasons, diagnostics, failure recovery, independent lifetimes and shared checks passed in two 101-sample sweeps. Combining repeated pairs helped but added lookup time and storage on unique grids.

No library change. [7F.2](#7f2-integrated-execution) tested the leading candidates in frames. These CPU results showed peak retention with reusable scratch, workload-dependent row and bitset costs and heap sensitivity with exact sizing.

## 7E. Compute and synchronization

Verified 2026-12-20 on `e1d8961` plus this change. [Contracts](vendor/vrx/README.md#compute-and-synchronization) · [Architecture](docs/architecture.md#scheduled-buffer-transfers) · [Checks and measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compute.md) · [Samples](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7e)

Freeze copies, dispatches and render groups in live order. Validate exact bindings, pipeline generations, queue and device limits, usage and ordered T2 independently. Both modes on SDL GPU and Vulkan read 20 and 3 between adjacent updates without a render pass and left 20 and 30 in place. Copies, successive writes and a draw consuming generated matrices matched the expected bytes and images with clean synchronization validation. Missing and reordered commands failed. Pins survived release, recompilation and failed waits through completion.

[Missing presentation images](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compute.md#submission-outcomes) skipped the entire graph, returned false and fenced an empty submission. Readbacks, successful acquisition, target-free compute and copy submissions and slot reuse passed. All 128 shuffled indirect cases preserved overlapping dependencies and disjoint reads. The 7D controls and shared checks passed, including both placement suites and the five-path comparison. Execution uses one queue. Asynchronous work needs cross-queue synchronization and measured overlap. Native indirect execution remains in [9](TODO-DONE.md#9-add-gpu-driven-rendering-incrementally) and integrated costs in [7F](#7f-integrated-verification).

## 7D. Scheduled copies

Verified 2026-12-20 on `350db6a` plus this change. [Contracts](vendor/vrx/README.md#scheduled-copies) · [Architecture](docs/architecture.md#scheduled-buffer-transfers) · [Checks and measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/scheduled-copies.md) · [Samples](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7d)

Plan, emit and validate transfers in live render order. On SDL GPU and Vulkan both modes matched every intermediate pixel and final byte, including untouched gaps. Two adjacent updates stayed separate across the reader and merged without it. Explicit writable ranges inherit only the uncovered portions from the selected predecessor. Independent allocation tests confirmed that only one contiguous reservation can certify the generated suffix. Explicit frames retain one upload interval.

Queue validation passed for reads after writes, writes after reads and successive writes. Scheduled transfers stay on the device even with direct entry publication. Copy-only submissions bypass target acquisition and retain both operands through the fence. Fully culled graphs skip submission. Shared checks passed including both eight-placement suites, 32 explicit CPU controls and the five-path comparison. Execution uses aligned buffer regions on one queue. [7E](#7e-compute-and-synchronization) extends synchronization to compute and [7F](#7f-integrated-verification) measures graph costs.

The [6K scaling follow-up](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/scheduled-copies.md#scaling-and-sdl-tracking) measured SDL buffer tracking on both SDL paths. The 1M unique probe counted 2.24 billion comparisons per frame. Coarse clock samples cannot attribute individual GPU tails. The 80 MB bgfx placement remains separate.

## 7C. Compiler integration

Verified 2026-12-20 on `7152ca3` plus this change. [Contracts](vendor/vrx/README.md#graph-compilation) · [Architecture](docs/architecture.md#current-recording-and-ordering) · [Checks and measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compiler-integration.md) · [Samples](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7c)

Acceptance required work identities independent of physical order, exact packet, binding, range and effect checks, joined producer versions before compilation, sealed retries in both modes, stale table rejection and physical phase assignment from the live schedule. [Two views](vendor/vrx/tests/integration.c) shared a publication through the last reader, selected different visibility and order and preserved strict cuts and batching permissions across an intervening pass. Five reference draws became three optimized draws with the same instance order. [Images](vendor/vrx/tests/support/graph_images.h) verified selected attachment loads, a live clear and a fully culled graph. Dead pins retired at submission and live references survived through fence completion.

Shared checks passed on both backends, including the explicit replay oracle and unchanged work and storage counts across all 32 controls. Keep one physical pass per live render group on a single color target. See [small-write controls](TODO.md#follow-up-from-84).

## 7B. Dependencies and liveness

Verified 2026-12-19 on `adb70f8` plus this change. [Contracts](vendor/vrx/README.md#dependencies-and-liveness) · [Architecture](docs/architecture.md#current-logical-declarations) · [Checks and measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph.md) · [Samples](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7b)

Acceptance required named failures for missing producers, ambiguous writes, undeclared reads and cycles, exact read and write hazards across reused storage, independent reads and disjoint ranges, observable roots, culling, deterministic topological order and unchanged explicit execution. [Portable tests](vendor/vrx/tests/graph.c) verified all four root types, partial buffer and image writes, multiple versions and identical live groups, dependencies and schedules across 128 permutations. Declaring the draw before culling and its camera upload produced the required order.

Shared checks passed on both backends. All 32 explicit rows preserved work and storage counts. Graph analysis uses declared backing assignments and consumes no frame state. [7C](#7c-compiler-integration) feeds the schedule into compilation.

## 7A. Logical work and resources

Verified 2026-12-19 on `a8756be` plus this change. [Contracts](vendor/vrx/README.md#logical-work-and-resources) · [Architecture](docs/architecture.md#current-logical-declarations) · [Checks and measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/logical.md) · [Samples](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-7a)

Acceptance required stable pass, phase, work and version IDs, forward references, edges, roots and explicit initialized imports. [Declaration tests](vendor/vrx/tests/logical.c) verified a load before its writer, two views sharing an input, copy and compute stages, derived geometry, material and attachment ranges, effect boundaries and subresource overlap. [Publication and extraction joins](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/flecs.md#inputs-to-the-graph-design) stay with the application. The [variable-output fixture](vendor/vrx/tests/support/variable_work.h) separates potential accesses, guaranteed count, bounded prefix, observable overflow, ordering, scratch and capabilities from physical commands. Execution remains in 9.

The [slot tests](vendor/vrx/tests/support/placement.h) verified versioned host and generated writes, readers, initialized tails, gaps and the record suffix across all eight Vulkan placements on both devices in both modes. Submission independently checked records and coverage. Shared checks passed with unchanged explicit work counts. [7B](#7b-dependencies-and-liveness) begins dependency and liveness analysis.

## 6L. GPU execution efficiency and upload placement

Verified 2026-12-19 on `edb9e76` plus this change. [Report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/placement.md) · [Raw evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-6l) · [Reproduction](benchmarks/external/README.md#gpu-intervals-and-upload-placement)

Acceptance required unchanged five-path matched and resident controls on discrete and integrated GPUs, fixed asteroid bins, whole and split timestamps, CPU stages, memory, throughput and tails, independent matrix and record placement, actual memory and copy audits, corruption, range, image, shader ID, cancellation and reuse tests in both modes, paired shader, binding and synchronization controls, two orders, per-workload decisions and [shared checks](TODO.md#implementation-and-verification-checklist). All passed on the RTX 5080 and integrated Radeon offscreen. Keep independent single-index validation and resolve producer mappings once per slot. Direct matrices with cached records helped fixed bins on both devices. Cached coherent staging remains the public preference. The Radeon matched asteroid timing anomaly and small-write overhead remain documented. [7A](#7a-logical-work-and-resources) and [8](#8-optimize-physical-passes-and-transient-memory) carry forward coverage and lifetime requirements.

## 6K. Add a permanent native Vulkan backend

Verified 2026-12-19 on `15d40fd` plus this change. Acceptance required [6K.1](#6k1-direct-vulkan-reference), [6K.2](#6k2-shared-renderer-and-backend-contracts), [6K.3](#6k3-native-vulkan-execution), [6K.4](#6k4-integrated-comparison-and-regression-coverage), the [shared checks](TODO.md#implementation-and-verification-checklist), two documented and maintained backends and a reproducible [five-path comparison](benchmarks/external/README.md#integrated-controls). Both [SDL GPU and Vulkan](vendor/vrx/README.md#backend-selection-and-capabilities) use the same graph-free T2, validation and retirement contracts. Backend support is unconditional. The [remaining hardware and performance questions](TODO.md#follow-ups-from-6k) do not block 7A.

## 6K.4 Integrated comparison and regression coverage

Verified 2026-12-19 on `15d40fd` plus this change. [Report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/backends.md) · [Raw evidence](docs/data/vrx-6k4/) · [Reproduction](benchmarks/external/README.md#integrated-controls)

Acceptance required rejection of the 6K.1 placement mutations, full per-frame upload accounting, 207 CPU/GPU pairs including multi-pass rendering, matched first-index and T2 experiments with independent address, binding, image and shader ID checks, five-path core, threading and scaling runs, reversed orders, counter controls, regression investigation and the shared checks. Both backends passed both compile modes and index formats. Cached native staging reduced CPU validation at a GPU cost. Retain the shared stream and slice control. First index helped unique geometry but asteroid wall results varied. Measurements cover one RTX 5080. Three bgfx cases exceeded capacity and the 80 MB repeated upload changed placement.

## 6K.3 Native Vulkan execution

Verified 2026-12-19 on `8df321c` plus this change. [API](vendor/vrx/README.md#native-vulkan) · [Execution and controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/native-execution.md) · [Evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-6k3) · [Parent](#6k-add-a-permanent-native-vulkan-backend)

Acceptance required one-queue Vulkan execution of the full graph-free T2 contract in both modes, equivalent output and lifetime checks on SDL GPU and Vulkan, both examples on both backends, clean validation and the shared checks. Native managed and explicit execution now support offscreen and swapchain targets, recreation, owned and borrowed resources, uploads, descriptors, attachment operations, array and indexed instancing and fenced retirement. All 12 image readbacks matched. Cancellation, stale identities, retries, skipped presentation, partial failures, reuse and teardown passed. Both examples ran on the RTX 5080 and validation reported no errors.

The additional forced RADV test passed offscreen but this desktop rejected presentation on both backends. See [6K.4](#6k4-integrated-comparison-and-regression-coverage) for comparative performance.

## 6K.2 Shared renderer and backend contracts

Verified 2026-12-19 on `c5954ef` plus this change. [Contracts](vendor/vrx/README.md#backend-selection-and-capabilities) · [API review and T2 audit](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contracts.md) · [Raw evidence](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-6k2) · [Parent](#6k-add-a-permanent-native-vulkan-backend)

Acceptance required portable compiler and resource interfaces, common managed and explicit lifetimes, independent decisions on each T2 alternative, preserved slice and shader semantics, the existing SDL suites and both public examples. Shared code now validates T2, owns frame slots and retires pins from native submission outcomes. The portable suite linked without SDL. Nine SDL suites, both examples, shader ID readbacks in both modes and the shared checks passed. All 53 native binding summaries matched after unifying nested clocks.

Retain the current encoding. First index and descriptor caching are possible with existing operands. Keep zero vertex and instance offsets to preserve shader-visible IDs. Native execution and comparative encoding measurements remain in 6K.3 and 6K.4.

## 6K.1 Direct Vulkan reference

Verified 2026-12-19 on `e2927f7` plus this change. [Results](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/vulkan.md) · [Raw samples](docs/data/vrx-6k1/) · [Reproduction](benchmarks/external/README.md#direct-vulkan-reference) · [Parent](#6k-add-a-permanent-native-vulkan-backend)

Acceptance required an independent one-queue, three-slot offscreen reference, full strict VRX images, native work and offset audits, separate validation and reproducible wall, GPU and completed FPS comparisons. Resident asteroids isolated material and frame caching, uniform vs push base, shader math, placement and synchronization. Resident 10k unique meshes varied first index and base vertex independently on SDL and Vulkan. Both 6I follow-ups passed with fixed-placement order comparisons and frames 49, 50, 99 and 100 across the original eight strategies, including the 1,000 → 1,001 → 1,000 draw transition.

The shared checks, 57,133 paired frames and 501 readbacks passed. On one RTX 5080, mapped device-local staging cut asteroid GPU time from 179 to 45 µs while increasing renderer wall from 284 to 346 µs. A 13 µs difference from bgfx remains confounded. Both offsets helped in every unique-mesh pair for this shader. VRX execution and example support remain SDL-only pending 6K.2–6K.3.

## 6. Measure CPU optimizations independently

Verified 2026-12-18 through 6J. Acceptance required verified 6A–6J, measured benefits and documented tradeoffs for retained optimizations and the shared checks. See the [benchmark history](docs/benchmarks.md), [integrated evaluation](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated.md) and [engineering decisions](docs/engineering-findings.md). The [two independent 6I follow-ups](#6k1-direct-vulkan-reference) were verified with 6K.1.

## 6J. Renderer ownership and public API ergonomics

Verified 2026-12-18 on `01241dd` plus this change. [Contracts](vendor/vrx/README.md#managed-renderer) · [Report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/ownership.md) · [Raw evidence](docs/data/vrx-6j/) · [Reproduction](benchmarks/external/README.md#renderer-ownership)

Acceptance required managed examples without backend tables, T2 storage or repeated mesh uploads, safe owned and borrowed lifetimes through failure and reuse, and matched images and native work without a steady-state regression beyond control variability. The opaque renderer shares compilation and submission with explicit execution, including reference mode, executors and counters. It owns pipeline registrations and copied bindings. Initial data waits for a setup fence per buffer. Applications retain shader, layout, material, window, ECS and schedule choices.

Nine suites, sanitizer checks on the renderer, Bake rebuilds, both examples, formatting, Python and documentation checks passed. Triangle and Flecs transferred 80 and 960 bytes per frame. Across 79,609 GPU frames and 951 readbacks, work matched and warmed renderer calls made no measured executable heap allocations. CPU median differences fit control variation. Rotations and paired calls did not reproduce a consistent tail penalty. Measurements cover one GPU and single-producer offscreen scenes.

## 6I. External renderer comparisons

Controls verified 2026-12-18 at `b2c1d33`. Original checklist at `fa3746b`. [Report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/external.md) · [Raw controls and repeats](docs/data/vrx-6i/) · [Reproduction](benchmarks/external/README.md#reproduction)

Acceptance covered equal physical work and equivalent images across VRX, independent direct SDL and bgfx on five scenes. Separate scene preparation, setup, warmed CPU stages, process CPU, device timestamps, serialized latency, tails, throughput, counts, transfer and memory measurements passed verification. All 15,318 frames and 222 readbacks passed in the final series, alongside the shared checks and original binding audit.

On one RTX 5080, direct SDL led matched renderer CPU. VRX batching helped repeated, material and asteroid workloads. Grouping by material before recording helped again. Keep consecutive asteroid runs as a control because the binning ranking varied. Strict UI and unique geometry retained all draws. Results cover specific single-threaded Vulkan paths with different resource policies and shader binaries.

The [independent evaluation](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/external.md#independent-evaluation) confirmed the controls for 6J and 9. Material ordering improved bgfx renderer time, leaving the best resident asteroid strategy open. Additional wraparound images matched. Both experiments are now part of [6K.1](#6k1-direct-vulkan-reference).

## 6H. Flecs and VRX integration experiments

Verified 2026-12-17 on `ed40035` plus this change. [Report and graph inputs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/flecs.md) · [Raw controls and repeats](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-6h) · [Application](benchmarks/flecs/README.md)

All eight target sizes through 1M particles fit. The public-API app matched direct scene images and expanded instances across layouts, allocation policies, 1/2/4/8 workers, migration, deletion, two cameras and update densities. Verified 75 cases in both orders and under oversubscription. Independent builds, recursive Bake, eight CPU suites, GPU smoke and timing, formatting and Python checks passed.

Grid generation and worker placement accounted for comparable historical gaps in isolation. Keep bulk reservations and joined worker counts. Group long compatible runs. A shared eight-worker pool beat the four/four split on frame rate with higher CPU and variable tick tails. Incremental CPU extraction helped through 10% changes. [Saved patterns](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-6h/ranges.csv) cover the crossover for 8B. Matrix uploads remain frame-local. Results cover synthetic scenes on one GPU with one tick per frame for overlap.

## 6G. Real GPU performance and integration

Verified 2026-12-17 through 6G.6. The [integrated report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated.md) compares retained CPU and GPU changes, submission, tails, memory and physical work. Preserve the controls for 6H and 6I.

### 6G.6. Integrated regression evaluation

Verified 2026-12-17 on `b0d384c` plus the test changes here. [Report and reproduction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated.md) · [Raw samples](https://github.com/KenthJohan/gxplan2/tree/6733fa97349c37768d80ded1063227f341c1ebc8/docs/data/vrx-6g6). Acceptance covered M1/M5 controls, repeated 6C probes and all 25 ordering cases, two runs per mode of scaling and upload matrices, alternating replay and contention runs, independent binding rotations, three proof policies and repeated idle peaks. Reference output and physical work checks passed, as did eight C suites with warnings as errors, recursive Bake rebuild, demo verification and timestamps, shell syntax, formatting and Python type checks.

Keep local proofs and sealed planning. Repacking still depends on device. Binding rank and pool leadership varied. RSS plateaued across repeated peaks. Historical comparisons include machine variation. See the [6H follow-up](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/flecs.md#isolating-the-6g6-regressions) on persistent unique recording and grid preparation. No shipping policy changed.

## 6G.5. Resource lifetime and memory stress

2026-12-16 · base `7ddeaa0` plus this change · [Measurements and verification](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/memory.md)

Compared occupied spans, partition gaps and retained staging per slot and in aggregate. Both draw orders matched images and native work over 1,536 frames. Three slots retained 45 MiB. Vulkan command counts and heap estimates stayed flat as process RSS rose by about 1 GB. Internal command bytes remain opaque. Keep explicit slot fencing after 192 checked cycling and fencing submissions. Across 60 generations with worker and executor accounting, inline and delayed T2 and staging bytes agreed, cancellations released pins and 48 submissions retired safely.

## 6G.4. Mixed scenes and rendering policies

2026-12-16 · `7a0d4c5` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/policies.md)

Across 9,696 policy frames and 4,848 depth frames, native binds and reference images agreed. Fixed bindings helped packed meshes. Keep zero draw offsets pending shader and slice equivalence. Mixed frames retained fast batching for 92k inputs. Recheck proof costs and policy order in 6G.6.

## 6G.3. Scheduling, backend replay and application contention

### 6G.3B. Parallel scheduling and Flecs simulation contention

2026-12-16 · `90840fa` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contention.md)

312,928 compilations and 4,848 GPU frames covered delayed dispatch, imbalance and competing simulation. Keep the four-worker emission floor and 16,384 planned draws. Independent processes leave shared pools open for 6H.

### 6G.3A. Backend replay and validation

2026-12-16 · `7e6aafd` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/replay.md)

12,726 frames and a native binding audit matched direct SDL and VRX work. Most replay scaling persisted in SDL. VRX added about 12 ns per unique draw at 100k. Per-command timers distorted validation and cache counters were unavailable.

## 6G.2. Upload strategies and staging budgets

2026-12-16 · `16d7ae7` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/staging.md)

42,420 frames per device plus the unchanged RTX control verified residency, sparse gaps and upload planning. Keep a single span for sealed tables. Repacking varied by device and adaptive budgets assumed known demand.

## 6G.1. GPU scaling and measurement boundaries

2026-12-16 · `90b54b3` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/scaling.md)

All 20 size and scene combinations ran twice per mode. Native work matched T2 across 8,080 measured frames with 240 readbacks. Replay took 14.80 ms of 23.11 ms CPU at 100k unique draws on the RTX 5080.

## 6F. Allocation planning and T2 emission

2026-12-16 · `344ea8c` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/emission.md)

Bulk reservation and parallel emission preserved all 32 standard streams. 58,176 emission trials supported large-list dispatch despite higher aggregate CPU.

**Done when** results include total compilation time, T2 bytes per draw and peak memory. Equivalent serial and parallel emitters must produce byte-identical T2 streams under shuffled completion. Verify exact capacity, overflow, worker failure, rollback, binding invalidation and reference replay.

## 6E. Parallel phase compilation

2026-12-15 · `ffc3bcf` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/parallelism.md)

Local proofs, arena validation and disjoint table writes preserved all 32 standard streams. Eight workers roughly halved four-phase compilation. Keep inline execution for high dispatch costs.

**Done when** the comparison identifies where parallel work pays off and shuffled completion produces the same T2 and staging bytes as serial planning, including deterministic instance offsets and bindings.

## 6D. Gathering, sorting and opaque binning

2026-12-15 · `08a0f20` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/ordering.md)

Dense placement, stable sparse radix and state runs preserved 32 standard streams. Depth bands increased cost in the original small scenes. See 6G.4 for larger workloads.

**Done when** comparisons cover sorted and shuffled inputs, single and multiple phases, and preserve duplicate detection, deterministic ties, depth and painter order, side effects and explicit boundaries.

## 6C. Validation and recording efficiency

2026-12-14 · `3985558` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/validation.md)

Pre-sort validation and typed recording preserved 32 T2 streams and counts across 15,352 matched observations. The extra compact range stream did not pay off.

**Done when** recording and validation costs per draw are measured separately and stale handles, invalid ranges, incompatible usage, missing matrix coverage and premature retirement remain covered at the relevant trust boundaries.

## 6B. Upload allocation and fragmentation

2026-12-14 · `8714fca` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/allocation.md)

Direct placement reduced 8,192 interleaved writes to two copies with sufficient staging. Gapped writes still required 8,192 copies. Readbacks confirmed untouched bytes.

**Done when** all three patterns and mixed workloads reproduce expected destination bytes, preserve untouched gaps and report physical copies, transferred bytes, CPU and GPU timings and peak memory. Verify that retained changes preserve contiguous upload performance within measured run variability. Carry promising strategies and their controls into 6G.

## 6A. Benchmark controls and hardware profiling

2026-12-13 · `01f6112` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/controls.md)

7,676 paired trials matched counts and footprints. GPU controls retained 2,424 samples with readbacks. Host cache and DRAM counters were unavailable.

**Done when** repeat runs reproduce logical results, quantify timing overhead and variability, and identify the dominant stages for each workload. Record unavailable hardware counters explicitly.

## 5. Separate batching, allocation planning and T2 emission

2026-12-13 · `ab511f0` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/baselines.md#milestone-5-comparison)

Eight CPU suites and GPU checks verified independent phase plans, ordered allocation and private T2 emission. Four-phase T2 fell from 110,700 to 29,100 bytes. Per-lookup clocks inflated measured costs.

**Done when** reference and optimized results agree for mixed indexed and array draws, repeated meshes, incompatible bindings, side effects, batch limits and order-sensitive draws.

## 4. Separate recording, scheduling and phase ordering

2026-12-13 · `ce4fd9a` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/baselines.md#milestone-4-comparison)

Explicit pass sequencing and phase policies replaced global sorting. Shuffled execution and GPU checks passed. Persistent worker trials exposed gathering and ordering costs.

**Done when** shuffled worker submissions produce the same required ordering, transparent draws sort across materials, UI painter order survives batching, and empty frames compile without a manual sort.

## 3. Replace replicated uploads with destination-aware copies

2026-12-13 · `bbac609` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/early.md#3-replace-replicated-uploads-with-destination-aware-copies)

Destination slices replaced replicated uploads. All 22 shared rows transferred one third of the original bytes when nonempty. The 16 MiB case emitted three copies. Small writes cost more CPU.

**Done when** empty frames upload nothing, storage-only frames touch only storage, and 8 MiB of vertices, 2 MiB of indices and 6 MiB of storage transfer 16 MiB before padding. Test gaps, overlap, multiple copies per destination and frame-slot reuse.

## 2. Establish resource identity, ownership and lifetimes

2026-12-13 · `d7ba7bb` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/early.md#2-establish-resource-identity-ownership-and-lifetimes)

Generation checks and pins protected a released buffer through two outstanding fences and slot reuse. All 22 rows preserved commands and traffic. Larger descriptors increased CPU and memory costs.

**Done when** tests reject stale and cross-frame references, overflowing ranges, invalid alignment and incompatible usage. Reusing a slot cannot change a recorded draw or free an in-flight allocation.

## 1. Establish correctness and performance baselines

2026-12-13 · `9aa885e` · [Measurements](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/early.md#1-establish-correctness-and-performance-baselines)

The independent oracle checked 22 CPU rows and the GPU comparison matched 480,000 pixels. Original state-first sorting failed transparent and painter ordering. Explicit ranks provided the initial reference.

**Done when** a repeatable run reports correctness, command counts, bytes and timings for the same workloads before and after each change.
