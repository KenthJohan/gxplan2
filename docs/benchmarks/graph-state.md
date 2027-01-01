# Graph state in Work

[Milestone 23, Step 1](../../TODO-DONE.md#231-move-graph-state-into-work) ·
[Design and exit conditions](../work-graph-compilation.md#1-move-graph-state-into-work) ·
[Verification record](../data/vrx-23/state/checks.txt)

Verified 2027-01-01 on `work-model`. The clean starting revision
`ea437e334429be8ad7091dcfe276a11300f74ffb` remains the control for all
of Milestone 23. Measurements used the Step 1 working tree before commit.

## Ownership and checks

Both callers instantiate [one graph state](../../vendor/vrx/src/work/graph/state.h)
and [one traversal](../../vendor/vrx/src/work/graph/traversal.h). This removes
`vrx_node_t`, `vrx_arc_t`, the combined portable step and node, the
two sets of topology fields, `work_link`, `vrx_graph_link`, the bridge
callback, `vrx_graph_reaches`, per-caller pending counts, the renderer
rewind loop and the adjacency reconstruction in `work_schedule`.

Portable Work sorts steps by name. Its combined pairs rebuild links
in ascending predecessor order before cycle diagnosis and after projection.
The renderer keeps declaration indices, compares group IDs and prepends
each parallel arc. It reduces only the publication copy. Otherwise the
[closing edge can change](specialization.md#graph-projections).
Both callers use one-based `size_t` links and undo only suffixes appended
since the last reduction. Storage trials retain bridges. A new root choice
also restores the saved order and clears liveness.

The [portable driver](../../vendor/vrx/src/work/compiler/prepare.c) and
[storage search](../../vendor/vrx/src/work/compiler/storage.c) still request sorts.
The [renderer](../../vendor/vrx/src/rendering/constraints/projection.c) still drives projection.
It translates range and phase facts, applies its stricter hazard proofs
and owns publication, physical passes and retirement. Portable classes
borrow the queue only after the last storage retry. Renderer lifetime
positions borrow it after each live sort. No public API or import changes.

| Matched checks | Result |
|---|---|
| [Public Work observations](../data/vrx-23/state/observations.log.gz) | GCC and Clang agreed on 19,441 calls, including operands, inclusive lifetimes, diagnostics, cuts, retained bytes and replay. No fixture or oracle change. Direct and isolated C11 and the installed archive passed. The separate partition test agreed on 54,253 pairs. |
| [Graph](../data/vrx-12.4/cpu/before-graph.txt) and [plan](../data/vrx-12.4/cpu/before-plans.txt) | 932 + 17 live projections and 23 + 18 rejections matched both the fresh control and these earlier traces, including exact cycle labels, declaration indices, copy cuts and reason bits. |
| [Faults](../../vendor/vrx/tests/arrays.c) and [reuse](../../vendor/vrx/tests/reuse.c) | Retained the 33-link growth and retry test. Added checked overflow and a 15-predecessor bridge that fails growth or grows, cycles, undoes the trial and restores the structural order. The test reloads observations changed by the linker replacement for inlined reallocations. Reuse kept one structural build, one projection per choice and no frame-time rebuild. |
| [Headless reports](../data/vrx-22/native/) | Each SDL and Vulkan production, exchange and selection report matched its own fresh and retained control. Each passed 384 legal streams, 88 expected rejections, 234 correctness faults and 99 count faults. Grouping and compact variants also matched. No case removed. |

The full non-device runner, AddressSanitizer, UndefinedBehaviorSanitizer
and leak checks passed. The [setup](../../benchmarks/vrx/gpu/graph/setup.h)
and [temporal replay](../../benchmarks/vrx/gpu/temporal/replay.c) probes
compiled and linked. Their wrapped boundaries stayed in place. No device,
image, completion or FPS claims. Renderer milestone closure remains separate.

## Source and linked size

All files under each VRX directory, including test scripts. Work and
renderer graph rows are subsets. The six CPU files are the batch fixture,
specialization fixture and runner, batch runner and both link scripts.

| Source | Control lines / bytes | Step 1 lines / bytes |
|---|---:|---:|
| Production | 13,574 / 516,767 | 13,609 / 517,749 |
| Work | 1,161 / 37,328 | 1,262 / 40,519 |
| Renderer graph | 1,246 / 45,927 | 1,180 / 43,718 |
| Tests | 25,765 / 1,073,060 | 25,821 / 1,075,492 |
| Work tests | 4,958 / 171,324 | 4,960 / 171,496 |
| CPU probes and scripts | 558 / 24,415 | 551 / 23,810 |

| Linked executable `.text` in bytes | Control | Step 1 |
|---|---:|---:|
| Production Work consumer, GCC / Clang | 14,726 / 14,730 | 17,446 / 17,018 |
| Production renderer core without device backends, GCC | 133,446 | 134,854 |
| Work comparison tests, GCC / Clang | 89,600 / 118,999 | 92,282 / 121,447 |
| SDL tests, production / exchange / selection | 194,526 / 196,158 / 198,206 | 195,934 / 197,566 / 199,614 |
| Vulkan tests, production / exchange / selection | 220,046 / 221,694 / 223,806 | 221,518 / 223,166 / 225,214 |

The typed header can generate code at multiple call sites. GCC stack
estimates for `work_compile` rose from 320 to 352 B and for
`vrx_graph_project` fell from 288 to 256 B. These are individual frames.
Heap measurements below exclude stack, allocator overhead and libc internals.

## Work and storage

For V nodes and E arcs, linking is amortized constant time and undo
visits only the discarded suffix. Restoring structure also copies V
indices and clears V flags. Portable pair reduction still sorts twice.
Each reduction rebuilds adjacency in O(V + E). Each sort now resets V
nodes, counts E arcs and seeds the heap before visiting active outgoing
arcs. Portable retries no longer relink the retained graph. Rendering
adds a node reset per sort. Ordering stays O(E + V log V), with O(V + E)
storage. Each reachability query visits at most V nodes and E arcs.
The cycle walk clears its marked path. No new runtime dispatch.

The [allocation probe](../../benchmarks/vrx/cpu/consolidation.c) counts
positive requests and retires the old block before resizing. Temporary
peak excludes returned blocks. Compare [before](../data/vrx-23/state/before-costs.log.gz)
and [after](../data/vrx-23/state/after-costs.log.gz) independently of outputs.

* Per portable declaration, a 72 B combined record became a 40 B step
  and a 32 B node. A nonempty step table costs one additional allocation.
  Both graphs now start at 16 arcs. The former portable block held eight.
  Larger graphs skip one doubling. Across the public calls, requests
  rose from 308,801 to 327,012. Temporary peak rose by 320 B on 13,230
  calls and 3 B on 16 calls where the larger initial block overlapped
  the three-byte version map. The remaining 6,195 peaks were unchanged.
  Every retained size matched.
* At 10,000 unit events, five requests became six. Peak scratch stayed
  880,000 B, total peak 1,519,976 B and returned storage 639,976 B.
  Private selection still added one 160,000 B buffer. The entire comparison
  executable made 809,943 → 855,127 positive requests. Its peak stayed
  2,320,000 B and the final balance was zero.
* All [955 renderer graph calls](../data/vrx-23/state/graph.log.gz) matched
  on every allocation field. The total stayed 14,085 requests and the
  largest temporary peak stayed 589,824 B. [Frame arrays](../data/vrx-23/state/arrays.csv)
  and [joined storage](../data/vrx-23/state/joins.csv) also matched.
  The [four-cell overwrite](../data/vrx-23/state/before-space.txt)
  went from 16 requests and 992 B temporary to [17 and 1,312 B](../data/vrx-23/state/after-space.txt).
  At 1,024 cells both used 32 requests and 164,192 B temporary.
  The equivalent range build stayed at 26 and 1,976 B.

## CPU cost

Ryzen 7 7800X3D, Linux 7.3.0-27 x86-64, CPU 4, performance governor,
GCC 15.3 `-O2` without LTO. One warm-up and 101 measured builds per
case and arm. Alternate which revision runs first. Report medians of
run medians and the median of paired percentage changes. Require exact
outputs throughout. No speed threshold or tuning trials.

The [public and compact builds](../data/vrx-23/state/projections.csv.gz)
include logical expansion through returned graph or execution steps,
excluding verification and result release. Four pairs, 20 shapes.
[Separate stage clocks](../data/vrx-23/state/profile.csv.gz) use four
additional pairs. The [link probes](../../benchmarks/vrx/cpu/projection-times.c)
measure from dependency return through full sort and root selection,
then live sort and pair publication up to lifetime construction.

| Case and boundary | Control µs | Step 1 µs | Paired change |
|---|---:|---:|---:|
| 8,192-writer bridge, full sort through selection | 240.04 | 243.75 | +1.66% |
| Same bridge, live sort and pairs | 26.65 | 30.36 | +13.99% |
| Same bridge, both stages together | 267.24 | 274.41 | +2.96% |
| Same bridge, complete inspection / compact | 2,723.08 / 2,670.07 | 2,714.46 / 2,664.69 | −0.41% / −0.15% |
| Fully live chain, complete inspection / compact | 3,686.94 / 2,695.95 | 3,675.75 / 2,696.59 | −0.17% / +0.02% |
| 100k repeated reads, complete inspection / compact | 13,457.37 / 5,148.25 | 13,440.39 / 5,136.09 | −0.14% / −0.14% |
| Four cells, public Work compile | 0.852 | 0.882 | +3.49% |
| 1,024 cells, public Work compile | 2,458.21 | 2,472.39 | +0.60% |

The bridge retains just two writers. Resetting all nodes is consistent
with the extra 3.7 µs in the live stage, up 13.68% / 13.99% by run
order. These timings cannot isolate the reset from generated code changes.
Small cases are noisy. The one-read inspection after 100k reads rose
321 → 341 ns. The initial one-read case changed sign between run orders.

The [planner samples](../data/vrx-23/state/planners.csv.gz) cover 12
pairs each of interleaved cells and ranges, fixed-order batches and a
separate range-only pass. The interleaved run also alternates path order
every two pairs. All graph and planner clocks use monotonic wall time.
The repaired probe prepares events outside the clock and times fixed-order
classification, output allocation and emission, checking every split
against native packets. The [batch runner](../data/vrx-23/state/batches.csv)
separately preserved 64 and 576 batches for widths one and 17 across
eight thread-time pairs. Its historical control is `a862ca2`. Use only
the matched `ea437e3` runs above to assess the graph change.

## Reproduction

Run from the root with full history, GNU binutils, GCC 15.3, Clang
19.1.7 and SDL 3.5.0 and Vulkan 1.4.357 headers. Use the same
[core link](native-batches.md#reproduction) and
[whole-process allocation count](work-comparisons.md#reproduction)
in each tree. The consolidation runner invokes the Work selection probe.
The original [12.4 tools](../../benchmarks/README.md#rendering-specialization)
remain available at their historical revisions.

```bash
set -euo pipefail
out=$(mktemp -d)
mkdir "$out/base"
git archive ea437e3 vendor/vrx | tar -xf - -C "$out/base"
for cc in gcc clang-19; do
    CC=$cc sh vendor/vrx/tests/work/run.sh
    CC=$cc sh vendor/vrx/tests/work/isolate.sh
done
bake rebuild vendor/vrx
sh vendor/vrx/tests/archive.sh
bash vendor/vrx/tests/run.sh
for side in base current; do
    (
        if [[ $side == base ]]; then cd "$out/base"; fi
        VRX_TRACE_PROJECTIONS=1 bash vendor/vrx/tests/run.sh --portable > "$out/$side.log"
        for target in equivalence vulkan-commands; do
            VRX_TEST_REPORTS="$out/$side-$target" bash vendor/vrx/tests/run.sh "--$target" > "$out/$side-$target.log"
        done
    )
done
cmp "$out/base.log" "$out/current.log"
for target in equivalence vulkan-commands; do
    for policy in production exchange select; do
        cmp "$out/base-$target/$policy.log" "$out/current-$target/$policy.log"
    done
done
bash benchmarks/vrx/cpu/consolidation.sh "$out/links" ea437e3
bash benchmarks/vrx/cpu/specialization.sh "$out/matched"
bash benchmarks/vrx/cpu/specialization.sh "$out/profile" --profile
bash benchmarks/vrx/cpu/batches.sh "$out/batches"
```

The three combined timing tables prefix each original row with suite,
pair and side. Removing those columns and restoring the header reproduced
every file byte for byte after deterministic gzip compression.
