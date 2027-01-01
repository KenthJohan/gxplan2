# Renderer graph compilation in Work

[Milestone 23.3](../../TODO-DONE.md#233-replace-the-renderer-graph-compiler) ·
[Step 3 criteria](../work-graph-compilation.md#3-replace-the-renderer-graph-compiler) ·
[Verification record](../data/vrx-23/renderer/checks.txt)

Verified 2027-01-01 on `work-model`. Compare the working tree with
[Step 2](graph-driver.md) at `6f877ae5f44adfc50000f4ff2bcf77b41ea602e8`.
Keep `ea437e334429be8ad7091dcfe276a11300f74ffb` as the original Milestone
23 control through closure. The intervening `b586c30` changed roadmap text only.

## Ownership and caller audit

Using the [current names](graph-closure.md#ownership-and-deletions), all three
paths enter [`vrx_build_render_projections`](../../vendor/vrx/src/rendering/constraints/projection.c).
It instantiates [work_graph_compile](../../vendor/vrx/src/work/graph/compile.h)
with 32-bit declaration indices and a constant rule table. Work validates
the whole structure once. For each choice it restores the structure as
needed, requests roots, closes over producers, bridges explicit paths,
requests hazards, orders survivors and stages the result. A failed
choice discards all earlier results. The renderer releases its range
index and Work scratch on both exits.

| Entry | Input and ownership |
|---|---|
| Inspection | `vrx_graph_build` passes the logical roots through `build_single_projection`. It returns an owned schedule, sorted ID pairs and source lifetimes. The logical groups stay borrowed. |
| Frame | [`vrx_lower_graph_schedule`](../../vendor/vrx/src/rendering/compiler/lower.c) calls `vrx_build_compact_schedule` after [`vrx_recording_join_inputs`](../../vendor/vrx/src/rendering/recording/declarations.c). The same `build_single_projection` call asks only for group indices and outgoing copy cuts. Lowering frees them. |
| Plan | [Setup](../../vendor/vrx/src/rendering/compiler/execution.c) passes every captured choice in one call. Each accepted order yields both views before the next projection. The plan takes the complete array, then derives physical passes, transient bounds and synchronization. Reuse borrows the selected steps directly. |

Removed the renderer's `order`, `vrx_graph_cull`, `vrx_graph_select`,
local adjacency walks for copy cuts and pair publication, explicit
checkpoint, choice and rollback loops, two parallel result arrays and
their publication counter. [Step 1](graph-state.md) already removed the
renderer reachability algorithm. [Work](../../vendor/vrx/src/work/graph/traversal.h)
now also supplies active pairs, the outgoing reason query and the
inverse order in the idle queue.

[Renderer rules](../../vendor/vrx/src/rendering/constraints/dependencies.c) insert explicit
and phase edges before producer arcs. Parallel arcs keep their original
predecessor order until inspection reduces a copy. Range inheritance,
prefix guarantees, effects and terminal writers determine the facts.
Only ancestry, terminal ownership and proven paths establish a storage
direction. The pending conflict scan propagates new reader protections.
A pass with no progress rejects ambiguity. No sort or retry occurs in
that scan. [Region lifetimes](../../vendor/vrx/src/rendering/constraints/lifetimes.c)
still depend on bytes, mip bands, layers and aspects.

| Check | Result |
|---|---|
| [Graph](../data/vrx-12.4/cpu/before-graph.txt) and [plan projections](../data/vrx-23/renderer/plans.txt) | Matched 932 graph and 19 plan successes, 23 graph and 20 plan rejections. All 990 original lines survived, including the A/B parallel-edge witness. Each of two revisions adds the fourth A after A, B, empty and the fourth-choice ambiguity rejection. Fresh inspection, compact steps, lifetimes and diagnostics agree. |
| [Array faults](../../vendor/vrx/tests/arrays.c) and [plan reuse](../../vendor/vrx/tests/reuse.c) | Failed bridge growth through the driver, then rebuilt successfully. Preserved the independent parallel-link rewind test. Failed the second compact allocation after its public graph was ready. The original plan still served frames through 10,000 draws in both modes. One declaration pass, two root, hazard and lifetime calls per two-choice setup, none per frame. Address, undefined behavior and leak checks passed. |
| [Headless commands](../data/vrx-22/native/) | Each SDL and Vulkan production, exchange and selection report matched its own fresh and archived control. Each passed 384 legal streams, 88 expected rejections, 234 correctness faults and 99 count faults. Full runner logs differed only in linked sizes. The non-device suite and plan and view models passed. |
| [Standalone Work](../../vendor/vrx/WORK.md#build-and-test) | Direct and isolated GCC and Clang C11, Bake and installed archive passed. All [19,441 calls](../data/vrx-23/state/observations.log.gz) and [allocation reports](../data/vrx-23/driver/after-costs.log.gz) matched separately. No changes to public headers, private Work policies or regions, cell fixtures, reference, decoding or replay. |

[Projection clocks](../../benchmarks/vrx/cpu/projection-times.c) now
bracket declaration return, hazard return and lifetime entry and exit.
The [setup probe](../../benchmarks/vrx/gpu/graph/setup.h) had timed
`vrx_logical_build` while setup called `vrx_expand_plan`. It now measures
the actual expansion. A CPU check of the paired build observed one
expansion and two published schedules with nested lifetime timing.
[Temporal replay](../../benchmarks/vrx/gpu/temporal/replay.c) counts
the new declaration hook. Verified the call in the linked executable
and built the nested index, coverage and hazard timers. These checks
cover instrumentation only. No device, image, FPS or plan setup speed
comparison. Historical workloads keep their own clocks.

## Source and linked size

All files under each VRX directory including scripts. Work and graph
are subsets. Probes count the changed CPU, setup and replay files and
their runners. The plan test link uses the expanded fixture on both sides.

| Source | Step 2 lines / bytes | Step 3 lines / bytes |
|---|---:|---:|
| Production | 13,763 / 523,376 | 13,804 / 524,805 |
| Work | 1,416 / 46,146 | 1,465 / 47,649 |
| Renderer graph | 1,180 / 43,718 | 1,167 / 43,432 |
| Tests | 26,058 / 1,083,350 | 26,138 / 1,086,698 |
| Work tests | 5,194 / 179,150 | Same |
| Six probe files | 492 / 22,698 | 504 / 23,342 |

| Optimized executable `.text` in bytes | Step 2 | Step 3 |
|---|---:|---:|
| Production Work consumer, GCC / Clang | 17,830 / 17,226 | Same |
| Production renderer core, GCC | 134,854 | 135,366 |
| Work comparison tests, GCC / Clang | 92,888 / 121,886 | Same |
| Graph / plan tests, GCC | 164,486 / 154,118 | 164,998 / 154,630 |
| SDL tests, production / exchange / selection | 195,934 / 197,566 / 199,614 | 196,446 / 198,078 / 200,126 |
| Vulkan tests, production / exchange / selection | 221,518 / 223,166 / 225,214 | 221,966 / 223,614 / 225,726 |

GCC resolved the typed renderer rules directly. The graph object had
no indirect calls. Its `vrx_graph_project` stack frame grew from 256 to
320 B. The old 800 B selection function split into 256 B for roots and
752 B for hazards. These are individual compiler estimates. Peak stack
depends on the call path.

## Traversals and storage

No new graph traversal. For V nodes and E arcs, one full sort and one
live sort per choice each take O(E + V log V). A choice still scans
effects and root writers, walks the order backwards and searches explicit
predecessors through dead groups. Each reachability query can visit O(V + E).
Multiple choices retain one full order. Restore visits every node and
only the appended suffix of arcs. Inspection still scans the accepted
prefix twice, reduces P live pairs in O(P log P) and inverts the live
order once. Compact output checks outgoing edges only for copies. Plan
reuse does none of these traversals.

The [allocation probe](../../benchmarks/vrx/gpu/graph/space.h) counts
positive requests. Resizing retires the old block first. Temporary
peak excludes the surviving result. These are requested heap bytes,
excluding allocator overhead, libc internals and stack.

| Production boundary | Requests, Step 2 → Step 3 | Maximum temporary B | Maximum retained B |
|---|---:|---:|---:|
| [Inspection, 955 calls](../data/vrx-23/state/graph.log.gz) | 14,085 → 14,085 | 589,824 | 1,084 |
| [Compact, same cases](../data/vrx-23/renderer/compact.log.gz) | 10,149 → 10,149 | 589,824 | 60 |
| [Plan setup before](../data/vrx-23/renderer/before-plans-space.txt) and [after](../data/vrx-23/renderer/after-plans-space.txt), 43 calls | 1,546 → 1,520 | 7,272 → 7,264 | 7,144 → 7,136 |
| Public Work, 19,441 calls | 325,367 → 325,367 | 880,000 | 639,976 |

A single paired array saved one request on all 26 calls reaching result
allocation. The plan owner shrank by 8 B. All eight successes retained
8 B less at unchanged temporary peak. On the 35 rejections the entire
allocation was temporary. The four-choice scene used 69 → 68 requests,
1,900 B temporary and 4,828 → 4,820 B retained. [Joined frame storage](../data/vrx-23/state/joins.csv),
[frame arrays](../data/vrx-23/state/arrays.csv) and [planner space](../data/vrx-23/state/after-space.txt)
matched. The prepared batch probe still emitted 64 and 576 batches.

| Test process, matched fixtures | Positive requests | Zero-size calls | Peak live B including results |
|---|---:|---:|---:|
| Graph | 33,015 | 782 | 1,900,672 |
| Plans | 2,487 → 2,461 | 101 | 15,364 → 15,340 |
| Work comparisons | 848,547 | 238,926 | 2,320,000 |

All three processes returned to zero live bytes. Single values in both
tables matched across revisions.

## CPU cost

Ryzen 7 7800X3D, Linux 7.3.0-27 x86-64, logical CPU 4, performance
governor, GCC 15.3 `-O2` without LTO. Each arm ran one warm-up and 101
monotonic wall-time samples on each of 20 shapes. Four pairs alternating
the first revision, fixed before running. Require identical work,
orders and published pairs. No speed threshold. [Inspection and compact](../data/vrx-23/renderer/projections.csv.gz)
include logical expansion through returned results, excluding checks
and release. [Separate stage runs](../data/vrx-23/renderer/profile.csv.gz)
measure inspection with linker clocks. Report medians of run medians
and median within-pair percentage changes. Combined stages sum the two
intervals per sample before taking medians.

| Case and boundary | Step 2 µs | Step 3 µs | Paired change |
|---|---:|---:|---:|
| 8,192-writer bridge, full sort through hazards | 246.52 | 240.60 | −1.56% |
| Same bridge, live sort and pair publication | 30.03 | 30.79 | +2.84% |
| Same bridge, stages combined | 276.78 | 271.56 | −1.23% |
| Same bridge, inspection / compact | 2,711.79 / 2,656.55 | 2,700.18 / 2,644.33 | −0.50% / −0.51% |
| Fully live chain, inspection / compact | 3,663.89 / 2,678.70 | 3,662.45 / 2,687.79 | −0.16% / +0.20% |
| 100k repeated reads, inspection / compact | 13,496.98 / 5,139.30 | 13,404.32 / 5,130.45 | −0.73% / −0.13% |
| 64 separate writers, compact | 24.04 | 24.48 | +2.76% |

The bridge live stage varied by run order (+4.20% / −0.27%). The
separate-writer compact cost rose in both orders (+2.85% / +1.74%).
One compact read after a dense case rose from 245 to 260 ns. The
instrumented 100k-read stages moved +0.56% together (+1.67% / −0.34%).
These measurements include generated code layout and clock overhead.
They cannot isolate an individual hook or predict frame performance.

## Reproduction

Run at `fb37504` in Bash from the root with full history, GNU binutils, GCC 15.3,
Clang 19.1.7, SDL 3.5.0 and Vulkan 1.4.357 headers. Follow the
[Step 1 package and headless commands](graph-state.md#reproduction)
through the consolidation runner with `6f877ae` as control. Keep the
original portable traces. Removing the four new `plan 3` lines from
the current log recovers the original. The [specialization runner](../../benchmarks/vrx/cpu/specialization.sh)
then executes the expanded fixture unchanged apart from private field
spelling on the historical side. The two expanded traces must match
without filtering. Select only the affected clocks.

```bash
set -euo pipefail
out=$(mktemp -d)
bash vendor/vrx/tests/run.sh --models
sed 's/suites=(public compact stages isolated)/suites=(public compact)/' \
    benchmarks/vrx/cpu/specialization.sh > "$out/graphs.sh"
bash "$out/graphs.sh" "$out/matched"
bash benchmarks/vrx/cpu/specialization.sh "$out/profile" --profile
```

Prefix original CSV rows with suite, pair and side. Removing those
columns after deterministic gzip compression recovered all 24 files
byte for byte. Keep planner space, arrays and joins separate from
timings. Use [the same renderer link](native-batches.md#reproduction)
and [process allocation counting](work-comparisons.md#reproduction)
on each side. Count all files under each source directory with
`find "$area" -type f -print0 | xargs -0 cat | wc -lc`. Inspect
`src/graph/graph.c` with `-fstack-usage` and `objdump -dr`.

For compact and plan costs, change only the entry signature of the
[inspection probe](../../benchmarks/vrx/cpu/consolidation.c) in the
temporary build. The current plan assertions use the same historical
field substitution as the runner.

```bash
mkdir "$out/base"
git archive 6f877ae vendor/vrx | tar -xf - -C "$out/base"
root=$PWD
for side in before after; do
    tree=$root
    if [[ $side == before ]]; then tree=$out/base; fi
    plan=$out/$side-plans.c
    cp vendor/vrx/tests/plans.c "$plan"
    if [[ $side == before ]]; then
        sed -Ei 's/->projections\[([[:alnum:]]+)\]\.execution/->executions[\1]/g' "$plan"
    fi
    (
        cd "$tree/vendor/vrx"
        flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Iinclude -Isrc -Itests -Itests/support)
        gcc "${flags[@]}" -r src/*.c src/{recording,resources,graph,compiler,backend}/*.c -o "$out/$side.o"
        for test in graph plans; do
            source=tests/graph.c
            hook=vrx_execution_build
            input=vrx_logical_t
            result=vrx_execution_t
            if [[ $test == plans ]]; then
                source=$plan
                hook=vrx_plan_compile
                input=vrx_graph_definition_t
                result=vrx_execution_plan_t
            fi
            sed -e 's@#include "../gpu/graph/space.h"@#include "space.h"@' \
                -e '/^#include <vrx.h>/a#include "graph/execution.h"' \
                -e "s/vrx_graph_build/$hook/g;s/vrx_logical_t/$input/g;s/vrx_graph_t/$result/g" \
                "$root/benchmarks/vrx/cpu/consolidation.c" > "$out/$test-space.c"
            gcc "${flags[@]}" "$source" "$out/$side.o" -DVRX_GRAPH_SPACE \
                -I"$root/benchmarks/vrx/gpu/graph" $(pkg-config --cflags sdl3) "$out/$test-space.c" \
                -Wl,--wrap={malloc,calloc,realloc,free,"$hook"} -o "$out/$side-$test-space"
            "$out/$side-$test-space" > "$out/$side-$test-space.txt"
        done
    )
done
cmp "$out/"{before,after}-graph-space.txt
```
