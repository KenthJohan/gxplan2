# Isolated compact recording

14.1 on `work-model`, verified 2026-12-31 from `4a9059d`.
[Command checks](../work-equivalence.md#isolated-compact-recording) ·
[Reproduction](../../benchmarks/external/README.md#isolated-compact-recording) ·
[Samples](../data/vrx-compact/) · [All paired ranges](../data/vrx-compact/checks/analysis.log.gz)

**Keep the private experiment and retain ordinary packets in production.**
Sharing consecutive state reduced preparation through compilation in every
material and asteroid pair at fixed order and physical calls. The earlier
[24/24 ordinary plan slowdown](grouping-review.md#disabled-regression)
did not repeat with separate code. Forcing a shared-header format on
unique geometry and strict UI still lost. The comparison covers a private
entry point, one machine and selected inputs. The integration gate is open.

The code and build links below describe revision `cba5df1`. The
[whole-frame comparison](frame-recording.md) replaces the private
compiler copy in subsequent builds.

## Representation

The previous implementation put an optional member list inside ordinary
packet processing. Even unused, it changed several hot loops. Here the
caller chooses one representation for a whole frame. The
[private compiler](../../vendor/vrx/tests/compact/build.sh) specializes
a temporary source tree and localizes the duplicate symbols. It exposes
only recording, optimized compilation and test inspection. The host
provides the encoder, graph join, batcher, T2 writer, validator and backend.
Production has no mode switch, new flag test or packet layout change.

The [run](../../vendor/vrx/tests/compact/runs.h) shares one direct indexed
payload over a typed frame slice. A header names the position in the
ordering interval. Each member names the original logical sequence and
its own first element and count. The slice bounds every read separately.
Members may repeat or skip elements. The [compiler](../../vendor/vrx/tests/compact/runs.c)
resolves the stride from the owner, checks each member before culling,
and checks sequence spans across headers and ordered groups. Fresh graph
reads and reusable plan permissions cover the individual selections.
One frozen selection per member lets the existing validator independently
check the dense output table, even when a split cuts through a member.
A single forward walk emits records in final phase order. Neither a
physical cut nor a new member resets the output position. Local IDs
restart only at member boundaries.

The [producer](../../benchmarks/external/compact.c) first takes consecutive
compatible draws. For hashed materials it counts and stably distributes by
material in one zero-depth opaque interval. The compiler checks a dense
permutation, sorted state and stable ties. No mesh sort, binning of
matrices or extra batching is allowed. Cuts, side effects, strict order
and nonzero depths exclude the distribution. A strict interval can still
share consecutive identical state without moving a draw.

## Controls and boundaries

Ryzen 7 7800X3D, Linux 7.3.0-27, GCC 15.3 `-O3 -DNDEBUG`, SDL 3.5.0
on X11, Vulkan 1.4.357, RTX 5080 driver 620.85.02. Affinity CPUs 0–7.
Offscreen, no clock or desktop load control. Before changing recording,
[verified the pinned build](../data/vrx-compact/checks/before.log.gz),
ran the [compiler](../data/vrx-compact/checks/before-equivalence.log.gz)
and [Vulkan](../data/vrx-compact/checks/before-vulkan-commands.log.gz)
targets, and saved [five ordinary and eight ID controls](../data/vrx-compact/controls/).
These single observations establish the baseline inputs. Use the subsequent
interleaved pairs to estimate changes.

Each process drops its first cold frame and four warm frames. The continuous
window contains 101 frames. Host rate includes final drain and process CPU
includes all threads. Device rate uses the completion intervals. GPU time
includes uploads and rendering. Another 101 frames run individually drained.
Active drained latency includes preparation. P95 and P99 are ordered samples
96 and 100. Setup, initial scratch allocation and plan creation are outside
the steady window. Tables use medians of four process statistics in µs.
Ratios use the median of four within-repeat ratios. Independent medians
need not add or divide exactly. No inference from small tail differences.

## Ordinary paths against cc82332

[Build and symbol evidence](../data/vrx-compact/checks/pair.log.gz) ·
[Normal](../data/vrx-compact/gate-normal/) · [Rotated](../data/vrx-compact/gate-rotated/) ·
[Normal stages](../data/vrx-compact/stages-normal/) · [Rotated stages](../data/vrx-compact/stages-rotated/)

The [build](../../benchmarks/external/compact.sh) compiles the ordinary
objects once and adds the run object after the renderer in the linked arm.
The normal base matches the retained [release manifest](../data/vrx-9b2/checks/old.sha256)
byte for byte. Rotating the first seven renderer objects to the end and
linking the candidate first changes layout between series. Within each
pair the measured ordinary symbols keep their addresses and sizes. The
extra text costs 37,888 B. The [object hashes](../data/vrx-compact/checks/objects.txt)
also match the [active build](../data/vrx-compact/checks/id2-build.log.gz). These runs test the cost of linking an
unused implementation. They cannot price a future entry point.

Run all [five disputed inputs](../data/vrx-9b2/pairs/stages.txt) before
collecting extra stage fields. For each input and layout, interleave
four linked/base pairs with four pairs of the identical base executable.
Reverse both trial and arm order on alternating repeats. Put the self
pair first on repeats two and three. Each series has 80 timed processes
with shared image, placement and command checks. Entries show normal
and rotated medians, respectively. Lower compilation time and higher
completion rate are better.

| Ordinary input | Compile ratio | Self compile | Host rate ratio | Self host rate |
|---|---:|---:|---:|---:|
| SDL automatic repeated, plan | 0.9917 / 0.9989 | 0.9984 / 1.0008 | 1.0066 / 0.9970 | 1.0141 / 0.9820 |
| SDL resident materials, plan | 0.9956 / 1.0011 | 1.0074 / 0.9993 | 0.9961 / 0.9950 | 0.9826 / 0.9967 |
| Vulkan resident materials, plan | 0.9906 / 0.9875 | 0.9949 / 1.0020 | 1.0082 / 1.0284 | 1.0032 / 0.9956 |
| Vulkan resident materials, fresh | 0.9971 / 0.9930 | 1.0044 / 0.9953 | 1.0053 / 1.0111 | 0.9924 / 0.9933 |
| Vulkan asteroid bins, fresh | 1.0060 / 0.9774 | 1.0015 / 1.0094 | 1.0004 / 0.9965 | 0.9992 / 1.0001 |

Plan compilation rose in 8/24 pairs and host rate fell in 9/24. Plan
device rate ratios ranged from 0.9948 to 1.0284 across the six medians.
SDL material host rate fell about 0.4–0.5% in both layouts, within the
observed self variation. With stage reporting the plan compilation ratios
were 0.9968–1.0067. Resolve ran at 0.9936–1.0036, partition at
0.9919–1.0080 and allocation at 0.9771–1.0099. The earlier consistent
allocation and compilation penalties disappeared.

Fresh binned asteroid validation ratios were 0.9997 and 0.9969 before
extra stage reporting. With it they were 1.0016 and **1.0628**. In the
latter series all four pairs rose, with a self median of 1.0373 and
self range 0.9999–1.0924. Keep that input in future controls. This
sensitivity and the limited repeats preclude a zero-overhead claim.

## Fixed physical work

[Audits and samples](../data/vrx-compact/active/ids.log.gz) ·
[96 process summaries](../data/vrx-compact/active/summary.csv) ·
[Replay checks](../data/vrx-compact/checks/replay.log.gz)

Use one ID-observing executable, resident geometry, native Vulkan, one
pass, one instance per input, one render group on plans and serial
compilation. Each process runs one method. Alternate the order of the
24 cases four times. Compare within the same scene, input order, path,
worker count and device limit. Each method first passes untimed
[storage and draw inspection](../../benchmarks/external/grouping.c).
The audit reconstructs the order from source items, checks each matrix,
owner, selection, address, sequence and local ID, rejects three corruptions,
and compares downloaded storage. Compare command digests and T2 sizes
within each path. Check color against strict SDL at frames 1 and 4 for
grids and 1, 49, 50, 99, 100, 106 and 207 for asteroids. The latter audit
checks all 207 frame shapes across wrap. Timings omit native draw counters.

Each entry gives **ordinary → compact**. Recording includes
selection construction, any count and scatter,
worker dispatch, join, merge and encoder calls. Front end adds preparation,
begin, packing and compilation. P99 includes submission and drain. No
worker suffix means one inline producer.

| Input and path | Physical draws | Record µs | Compile µs | Front end µs | Process CPU µs/frame | Drained P99 µs |
|---|---:|---:|---:|---:|---:|---:|
| Sorted materials, explicit | 256 | 141 → 19 | 101 → 36 | 336 → 148 | 410 → 210 | 706 → 413 |
| Sorted materials, plan | 256 | 232 → 21 | 668 → 126 | 1,005 → 243 | 1,087 → 312 | 1,441 → 507 |
| Sorted materials, explicit, four workers | 256 | 54 → 39 | 114 → 39 | 271 → 174 | 472 → 261 | 636 → 452 |
| Asteroids, explicit | 1,000–1,001 | 727 → 116 | 809 → 227 | 3,217 → 1,837 | 3,457 → 2,078 | 3,969 → 2,506 |
| Asteroids, plan | 1,000–1,001 | 1,132 → 135 | 3,676 → 685 | 6,538 → 2,419 | 6,786 → 2,668 | 7,982 → 3,173 |
| Asteroids, explicit, four workers | 1,000–1,001 | 229 → 171 | 947 → 218 | 2,772 → 1,886 | 3,663 → 2,146 | 3,522 → 2,720 |
| Unique geometry, explicit | 10,000 | 135 → 200 | 306 → 370 | 546 → 669 | 1,423 → 1,609 | 1,923 → 2,198 |
| Strict UI, explicit | 10,000 | 137 → 207 | 269 → 334 | 762 → 897 | 1,570 → 1,701 | 2,432 → 2,179 |
| Hashed materials, explicit | 256 | 138 → 35 | 116 → 45 | 352 → 172 | 424 → 239 | 793 → 540 |
| Hashed materials, plan | 256 | 245 → 37 | 689 → 141 | 1,031 → 276 | 1,107 → 351 | 1,503 → 610 |
| One material, limit 64, explicit | 157 | 140 → 14 | 95 → 30 | 330 → 140 | 378 → 182 | 613 → 357 |

**Sharing alone.** Hold the staged members, rank, slice bounds and
order fixed. Force one private header per member. For sorted explicit
materials this cost 198 µs producing and 163 µs compiling. Sharing brought
these to 19 and 36 µs. Hashed singletons took 248 and 184 µs versus 35
and 45 µs shared, including about 7.5 µs counting and 13.2 µs scattering
in both. Preparing members without sharing lost to ordinary packets.
The single-header split still required 157 tables and 157 calls. Its P99
rose in one pair (1.0614), despite the lower median.

**Workers and stages.** Four workers record interleaved ordinary packets
or write four member lists. The coordinator restores and verifies each
rank using the known lane assignment, then emits runs. Dispatch through
join and the subsequent merge took 11.8 + 12.2 µs on sorted materials
and 19.0 + 59.8 µs on asteroids. Even with this cost each worker pair
won against its matched ordinary control. Inline compact recording was
faster than four workers. Arbitrary lane ownership, active fresh-graph
timings and parallel compilation remain unmeasured.

Sorted material plan resolution fell from 262 to 9 µs and partition from
297 to 78 µs. Explicit packet checks fell from 44 to 1.3 µs. The member
range walk now sits in gather. Generating the dense records cost **more**
on explicit materials (10.4 → 12.6 µs) and asteroids (61.4 → 74.1 µs).
Active asteroid submission validation increased in all four inline pairs
on both explicit and plan paths (median ratios 1.1444 and 1.1877).
Four-worker explicit reversed this (0.8517). This is separate from the
ordinary binned control. The backend and commands are unchanged. The
samples do not establish the cause. GPU medians were 42.8–43.6 µs on
256-material inputs and 175.9–180.1 µs on asteroids. The gains were on
the CPU. Unique geometry and strict UI lost all four pairs on both
recording and compilation even where a tail improved.

## Memory and adoption

For **n** members in **g** runs, T1 uses 88g + 12n bytes plus four bytes
per odd-length run. Each original input still needs a frozen selection
and each instance a 16-byte generated record. Every timed frame checks
one matrix request plus one request per physical draw. T2 bytes, placement
and transfers match within each path. Medians below are bytes. Grids have
10,000 inputs and asteroids 50,000.

| Explicit input | Headers | T1 | T2 | Peak working | Retained including scratch | Producer scratch added |
|---|---:|---:|---:|---:|---:|---:|
| Sorted | 10,000 → 256 | 800,000 → 143,488 | 11,428 | 2,100,788 → 1,132,468 | 1,621,836 → 1,430,028 | 120,000 |
| Hashed | 10,000 → 256 | 800,000 → 143,144 | 11,428 | 2,100,788 → 1,132,124 | 1,621,836 → 1,432,076 | 122,048 |
| Asteroids | 50,000 → 2,000 | 4,000,000 → 780,000 | 68,356 | 10,504,500 → 5,748,500 | 8,151,884 → 7,215,884 | 600,000 |
| Unique | 10,000 → 10,000 | 800,000 → 1,040,000 | 680,140 | 3,120,284 → 3,360,284 | 2,976,588 → 3,096,588 | 120,000 |
| UI | 10,000 → 10,000 | 800,000 → 1,040,000 | 440,164 | 2,880,308 → 3,120,308 | 2,452,300 → 2,572,300 | 120,000 |

Peak is the renderer working estimate. Retained counts selected capacities
including worst-case worker arenas, graph and scheduling storage, T2,
frozen selections and producer scratch. These measures overlap. Neither
is process RSS. Four workers add a second member list, bringing scratch
to 240,000 and 1,200,000 B. The hashed permutation check also uses
1,250 transient bytes per walk, outside both counters but inside compile
time. Savings in T1 do not release preallocated arena capacity.

**Next decision.** Test an explicitly typed whole-frame entry point with
the same ordinary objects. The disposable compiler copy makes a separate
path measurable at the cost of duplicate code and a caller obligation
to pair the right recorder and compiler. A production candidate must
prevent mixed decoding and preserve independent validation. Repeat the
five interleaved controls on that candidate, then the [wider ordinary
matrices and shared checks](../../TODO.md#compact-recording). Recheck
the active validation and tail changes on both backends. Reject integration
if the unused path regresses beyond variation or if the cost of selecting
and merging runs consumes the gains. The private evidence alone cannot
close that gate.
