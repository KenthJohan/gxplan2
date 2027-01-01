# Portable graph driver

[Milestone 23.2](../../TODO-DONE.md#232-make-portable-work-use-the-complete-driver) ·
[Design and exit conditions](../work-graph-compilation.md#2-make-portable-work-use-the-complete-driver) ·
[Verification record](../data/vrx-23/driver/checks.txt)

Verified 2027-01-01 on `work-model`. Compare the Step 2 working tree to
[Step 1](graph-state.md) at `5c82eaf457b49b527e311de99a0d972edfd8fc6d`.
Keep `ea437e334429be8ad7091dcfe276a11300f74ffb` as the original control
through Milestone 23 closure.

## Ownership and checks

[Portable preparation](../../vendor/vrx/src/work/compiler/prepare.c) supplies one
root set and a constant table of typed rules. The [driver](../../vendor/vrx/src/work/graph/compile.h)
allocates graph state, requests declarations, combines semantic reasons,
validates once and iterates root sets. It computes liveness and bridges,
requests storage constraints, orders live work and saves remaining
alternatives with their prefixes. Only a blocked trial consumes an
alternative. Failed growth, a terminal verdict or failed staging aborts
the build. An earlier choice owns its staged output until the entire
build succeeds or the driver discards it.

Removed `work_project`, `work_store`, the local reduction helper and the
storage-owned direction stack, sorts and undo. Step 1 already removed
`work_schedule`. [Cell rules](../../vendor/vrx/src/work/compiler/storage.c) bind
definitions, check inclusive overlap and propose directions. They supply
writer and reader protections and label rejections. Those facts depend on
entry, read-before-write and exit semantics. Portable ranks allow in-place
reduction for one projection. Only the semantic prefix becomes public
dependencies. [Batching](../../vendor/vrx/src/work/compiler/batch.c) borrows the
queue for classes after acceptance. [Finalization](../../vendor/vrx/src/work/compiler/compile.c)
retains graph and operands through exchange, lifetime repair and emission.

| Check | Evidence |
|---|---|
| Public plans | GCC and Clang reproduced [all 19,441 calls](../data/vrx-23/state/observations.log.gz) byte for byte after separating allocation costs. The original Step 1 test driver also matched. No public header, input, reference, replay, decoding or fault control changed. All four policies agreed with the independent feasibility and observation checks. |
| Nested search | In the existing [three-writer sweep](../../vendor/vrx/tests/work/compiler.c), variant 14 keeps 1 before 2, reverses 2 before 3 and returns stable order 13542. Variant 142 also exhausts the outer alternative, ending with the cyclic storage witness 3/1. Rejections publish zero counts and no arrays. |
| Faults | The new [allocation sweep](../../vendor/vrx/tests/work/allocations.c) fails each of 57 positive requests in turn on both revisions. Ten independent conflicts force both edge and alternative growth. Every failure reports exhaustion. Requesting both final writers at exit rejects with incompatible claims 19/20. The saved schedule matches a fresh build. Address, undefined behavior and leak checks passed. |
| Choice lifetime | A new [standalone C11 test](../../vendor/vrx/tests/work/driver.c) uses 32-bit ranks, distinct keys and parallel arcs. It checks full validation, a bridge, data closure, an empty choice, a repeated choice and discard after a late cycle or failed stage. The standalone and archive reports match. |
| Renderer controls | 932 graph and 17 plan successes, 23 graph and 18 plan rejections matched, including diagnostics and copy cuts. Reuse counts passed. Each SDL and Vulkan production, exchange and selection report and each entire headless runner log matched its own control. The [955 graph allocation reports](../data/vrx-23/state/graph.log.gz) also matched. |

No previous case was removed. The two added executables cover the
shared driver's multi-choice path and failures beyond the bounded
reference. [Renderer production](../../vendor/vrx/src/rendering/constraints/projection.c)
still drives projection and requires proven hazards. Its inspection,
compact and plan callers, timing probes and reuse wrappers remain intact
for Step 3. No device, image or frame performance measurement.

## Source and linked size

All files under each VRX directory including scripts. Work rows are
subsets. No source changes to renderer production or CPU probes.

| Source | Step 1 lines / bytes | Step 2 lines / bytes |
|---|---:|---:|
| Production | 13,609 / 517,749 | 13,763 / 523,376 |
| Work | 1,262 / 40,519 | 1,416 / 46,146 |
| Tests | 25,821 / 1,075,492 | 26,058 / 1,083,350 |
| Work tests | 4,960 / 171,496 | 5,194 / 179,150 |

| Optimized executable `.text` in bytes | Step 1 | Step 2 |
|---|---:|---:|
| Production Work consumer, GCC / Clang | 17,446 / 17,018 | 17,830 / 17,226 |
| Production renderer core, GCC | 134,854 | 134,854 |
| Work comparison tests, GCC / Clang | 92,282 / 121,447 | 92,888 / 121,886 |
| Allocation test with each compiler revision, GCC / Clang | 19,066 / 18,679 | 19,416 / 18,894 |
| Independent 32-bit driver test, GCC / Clang | No driver | 7,408 / 7,376 |
| SDL tests, production / exchange / selection | 195,934 / 197,566 / 199,614 | Same |
| Vulkan tests, production / exchange / selection | 221,518 / 223,166 / 225,214 | Same |

Both optimized consumers resolved the private rule calls directly.
The indirect calls in Work still implement validation, location and
classification. GCC reports 352 B for the `work_compile` frame in both
builds. Preparation changed from 240 to 192 B and now calls a 224 B
declaration function. These individual frames do not measure peak stack.

## Traversals and heap

One additional root pass visits each operation and each resolved exit
cell after full validation. For V nodes and E edges the two semantic
reductions, one full sort and one live sort per attempt remain. Each
sort costs O(E + V log V). The stack stores one prefix and two source
indices per untried direction, 24 B here. Undo visits only the discarded
suffix. Search remains exponential in the number of conflicting pairs.
A single choice needs no full-order copy.

The [probe](../../benchmarks/vrx/cpu/consolidation.c) counts positive
requests and retires the old block before resizing. Temporary peak
excludes returned blocks. Heap counts exclude stack, allocator overhead
and libc internals. Compare [Step 1](../data/vrx-23/state/after-costs.log.gz)
and [Step 2](../data/vrx-23/driver/after-costs.log.gz) in call order.

* Public requests fell from 327,012 to 325,367. Staging dependencies only
  after acceptance saved one allocation and 24–216 B of peak temporary
  storage on 1,645 unsafe calls. The other 17,796 calls matched on every
  field. All retained sizes matched. The maximum remained 880,000 B
  temporary and 1,519,976 B total at 10,000 events, with six requests.
* The four-policy test process made 855,127 → 848,547 positive requests
  and 239,090 → 238,926 zero-size calls. Peak live bytes stayed 2,320,000.
  The new fault test made 1,771 → 1,770 positive requests with a 15,360 B
  peak including the saved plan. The 32-bit test made 20 requests and
  peaked at 644 B. All balances returned to zero.
* [Planner storage](../data/vrx-23/state/after-space.txt) matched in full.
  The four-cell overwrite used 17 requests and 1,312 B temporary.
  At 1,024 cells it used 32 and 164,192 B. Range analysis used 26 and
  1,976 B at both widths. The prepared batch probe preserved 64 and
  576 batches for widths one and 17.

## CPU cost

Ryzen 7 7800X3D, Linux 7.3.0-27 x86-64, CPU 4, performance governor,
GCC 15.3 `-O2` without LTO. The [existing probe](../../benchmarks/vrx/cpu/specialization.c)
times public compilation including binding and batches, excluding checks
and release. It verifies source selection, last uses and order against
the in-place partial overwrite. Range and prepared batch cases are
controls. One warm-up, 101 wall-clock samples per case and arm, 12
alternating pairs. Reverse path order every two pairs. We retained
[all 33,936 samples](../data/vrx-23/driver/planners.csv.gz). No speed threshold applied.

| Cells | Step 1 median ns | Step 2 median ns | Median paired change | Step 1 first / Step 2 first |
|---|---:|---:|---:|---:|
| 4 | 882 | 962 | −1.66% | +9.84% / −1.66% |
| 16 | 2,439.5 | 2,755 | +2.69% | +11.09% / +2.69% |
| 64 | 14,026 | 13,921.5 | +0.66% | −0.71% / +1.26% |
| 256 | 155,623 | 155,422.5 | +0.17% | +1.25% / −0.08% |
| 1,024 | 2,474,445.5 | 2,465,108 | −0.24% | −0.54% / −0.02% |

Time columns are medians of run medians. Compute each percentage within
a pair before taking its median. Several small runs varied together on
both paths. For example, the unchanged four-cell range control moved
from 1,042 to 1,167.5 ns with a paired change of +0.96%. The small cases
cannot isolate the root scan. The larger cases include substantial cell
lookup work. The sample limit was fixed in advance.

## Reproduction

Run from the root with GCC 15.3, Clang 19.1.7, GNU binutils, SDL 3.5.0
and Vulkan 1.4.357 headers. Use the [Step 1 verification commands](graph-state.md#reproduction)
through the consolidation runner with `5c82eaf` in place of `ea437e3`.
Use the reuse link in [the runner](../../vendor/vrx/tests/run.sh).
Build the [original comparison driver](work-comparisons.md#reproduction)
against the Step 1 export. Compare its entire log with
`before-gcc/plans.log`. Compare `observations.log` across revisions and
analyze `costs.log` separately. Repeat the
[heap and core measurements](graph-state.md#source-and-linked-size).
For the fault executable count successful allocations after the failure
selector. Use the new test on both sets of sources.

For the clocks, run only the `stages` and `space` paths from the
[specialization runner](../../benchmarks/vrx/cpu/specialization.sh) with
the immediate control. This uses the same planner sources and flags.

```bash
set -euo pipefail
out=$(mktemp -d)
mkdir "$out/base"
git archive 5c82eaf vendor/vrx | tar -xf - -C "$out/base"
bench=$PWD/benchmarks/vrx/cpu
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
for side in before after; do
    (
        if [[ $side == before ]]; then cd "$out/base"; fi
        lib=vendor/vrx
        flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -I"$lib/include" -I"$lib/src" -I"$lib/tests/support")
        cc "${flags[@]}" -r "$lib"/src/{*.c,recording/*.c,graph/*.c,resources/*.c,compiler/*.c,backend/*.c} -o "$out/$side.o"
        flags+=(-I"$lib/src/work")
        cc "${flags[@]}" -r "$lib"/src/work/*.c -o "$out/$side-work.o"
        src=("$bench/specialization.c" "$out/$side.o" "$out/$side-work.o")
        cc "${flags[@]}" "${src[@]}" -o "$out/$side-stages"
        cc "${flags[@]}" -DVRX_SPACE "${src[@]}" -Wl,--wrap={malloc,calloc,realloc,free} "${sdl[@]}" -o "$out/$side-space"
        "$out/$side-space" > "$out/$side-space.txt"
    )
done
cmp "$out/"{before,after}-space.txt
for run in {1..12}; do
    arms=(before after)
    order=()
    if ((run % 2 == 0)); then arms=(after before); fi
    if (((run-1) % 4 >= 2)); then order=(reverse); fi
    for side in "${arms[@]}"; do
        file=$out/$side-$run.csv
        taskset -c 4 "$out/$side-stages" "${order[@]}" > "$file"
        cmp <(cut -d, -f1-3 "$out/before-1.csv" | sort) <(cut -d, -f1-3 "$file" | sort)
    done
done
```

Prefix the rows of each CSV with pair and side. Removing those columns
and restoring the original header recovered all 24 files byte for byte.
