# Work comparison tests

Milestone 22, **Simplify comparisons**, verified 2027-01-01 on
`work-model` starting at `34f0667`. The control is
[production batching in Work](work-batches.md) at `2c50978`.
The two revisions have identical Work sources and tests.
[Checks and counts](../data/vrx-22/comparisons/checks.txt) ·
[Matched report](../data/vrx-22/batching/work.log) ·
[Work contract](../../vendor/vrx/WORK.md#build-and-test)

## Ownership and checks

A plan borrows its declarations. The old driver kept both in globals,
so compiling another input implicitly freed the previous plan and
overwrote the data behind the last comparison. Some hand checks after
a permutation loop therefore inspected only the final permutation.
The [driver](../../vendor/vrx/tests/work/compiler.c) now checks each
plan while its declarations are alive, then calls `work_plan_fini` before
reusing them. A [comparison](../../vendor/vrx/tests/work/check.h)
owns the translated input, exhaustive answers and policy observations.
Its order pointers stay within its own answer table. Each suite counts
completed cases separately. No current case, policy, plan or counters
remain global in either driver (13 mutable objects each before).

| Removed path | Where its evidence comes from now |
|---|---|
| Two sets of constructors, permutation loops and order lookups | [Fixture declarations](../../vendor/vrx/tests/work/fixtures.h) cover seven common families and stable names. The [hand checks](../../vendor/vrx/tests/work/cases.c) still vary worker assignment and version rotation. Compiler rows compare names and cuts directly on every permutation, replacing a packed integer signature. |
| `Fixed` borrow, `compile_fixed`, `compile_case`, `next_plan` and mutable policy cursor | One `check_policy` invokes the unchanged [policy driver](../../vendor/vrx/tests/work/policies.c). Adjacent always calls public `work_compile`. Success requires exact live classifications, record classes, storage, ancestry, replay, minimum batches for that order and the latest feasible minimum cuts. Replay distinguishes a global minimum from a legal miss. |
| Separate rejection paths | Require a diagnostic, empty arrays and zero counts for invalid input or cycles, unsafe storage and unsupported execution. Compare status, witnesses, reasons and rejection text across policies. Keep specific cycle, reason and unsupported span witnesses. |
| Per-policy reconstruction of mandatory predecessors and repeated edge searches | Intersect earlier steps over **all** logical orders once, including unsafe ones. Check each plan's sorted edges and reason flags, propagate ancestry and compare the edge matrix and source count across policies. |
| `check_choice` during iteration and subtraction of earlier group totals | Compare finished results. Test the first best strict adjacent improvement against exhaustive neighbours. Check class savings and commits, the selector's exact order and cuts including class ties, and search counts. Accumulate each group once. |
| Separate public replay in [grouping](../../vendor/vrx/tests/work/grouping.c) and a parallel gap array | The common check covers the public traversal. Each operation carries its gaps. Require one logical, safe order. For rejection require no feasible mask, minimum −1 and no partitions. Indexed records still check the offending ID and width. Replay their batches and decode both compact streams separately on success. |
| Second executions of two corrupted plans | Inspect the actual failed replay for stale provenance and equal outputs. All four policies still detect 12 replay faults and four graph, class or storage faults each. A legal alternate order with repaired lifetimes still passes. |

The [interpreter](../../vendor/vrx/tests/work/reference.c) and
[executor](../../vendor/vrx/tests/work/replay.c) are unchanged.
Neither the mask search nor the compact decoder uses the production
scheduler to predict the result. Faults operate on a private plan and
a fresh translation for each policy. After dropping the middle record
while preserving output 8, the next case requires three records and
mask 2 again. After rejection without snapshot support at capacity two,
raising only capacity to three must give one batch, no cut and no
diagnostic message. Both sequences use the same workspace.

## Matched outcomes

GCC and Clang direct and isolated C11 and the Bake archive reproduced
the recorded report byte for byte. All ten reference groups also matched
when run individually. They retain 1,364 layouts and 25 trace faults.
In the standalone driver, 1,441 enumeration summaries and 9,492
trace checks matched in order, including cut masks and verdicts.
The 7,011 original scheduling inputs had 2,145 successes, 2,792 invalid
or cyclic inputs, 1,662 unsafe bindings and 412 unsupported profiles.
Stable, adjacent, class and select used 6,013 / 5,859 / 6,012 / 5,859
batches. On 3,052 free cases select beat exchange 604 times and tied
2,448 times. All 16 faults per policy and 341 original declaration
permutations passed.

A separate run of just `check_grouping` agreed on 5,720 feasible and
3,496 rejected profiles across public records, indexed records, direct
runs and reverse-indexed runs. It retained masks 36 and 76, the alternative
minimum, duplicate ordinal fault, irregular gaps, ordered A B A, empty
input and the three slices of the huge run.

The [link check](../../benchmarks/vrx/cpu/selection.sh) uses **current**
fixtures against both compiler revisions. All 19,441 public calls matched
including diagnostics, operands, source locations and lifetimes, outputs,
edges, batches and allocation reports. A second comparison used the
**original driver** too. Twenty stable rows now print after all policies
finish. Separating the public records from the test report preserves both
streams byte for byte in their original order. No sorting was needed.

## Work and storage

One untimed GCC coverage run per driver revision, including grouping.
The 19,428 bounded inputs comprise 10,207 scheduling cases and 9,221
fixed cases. Eleven mutation controls require three extra translations
each. The additional 36 large policy calls have no exhaustive reference.

| Work in the compiler test | 2c50978 | After |
|---|---:|---:|
| Enumerations / bounded policy calls | 19,428 / 50,049 | 19,428 / 50,049 |
| Declaration translations | 50,049 | 19,461 |
| Logical orders visited to derive predecessors | 1,379,872 | 359,856 |
| Steps visited in those orders | 6,807,209 | 1,748,350 |
| Dependency entries checked / reread by linear search | 24,830 / 453,229 | 24,830 / 0 |
| Replay executions / compact decodes | 32,776 / 11,449 | 32,768 / 11,449 |
| Latest minimum mask searches | 30,489 | 30,489 |

For P successful policies, L logical orders and n live steps, deriving
mandatory predecessors went from O(P L n) to O(L n) per input. The new
pass also covers rejected inputs. With B bounded IDs and e dependencies,
each plan takes O(B² + e + n B) for graph checks, replacing up to
O(n B e) edge search work. Two 144 B matrices hold the baseline and
current edge reasons. The reference still enumerates permutations and
masks exhaustively. Its worst case and production scheduling are unchanged.

Each executable allocates one reusable test workspace. The compiler's
855,696 B include 849,152 B of answers. It frees that workspace before
the large tests. Its peak requested heap stays 2,320,000 B and positive
requests rise from 809,942 to 809,943. The standalone reference uses
two answer tables for permutation checks. Its requested heap goes from
zero to 1,700,424 B in one request. The reduction in static storage
mainly relocates these bytes. These counts exclude stack, allocator
overhead and library internals.

The public 10,000-event compile still makes five positive requests,
peaking at 1,519,976 B with 880,000 B temporary and 639,976 B retained
by the plan. Private selection still uses one extra 160,000 B buffer,
50,000 visits and 140,000 copies for 6,667 batches against 9,999 for
exchange. There were no timings or GPU workloads.

## Source and linked size

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3 and Clang 19.1.7.
Source counts include scripts as in the [baseline](work-batches.md#source-and-linked-size).

| Source | Lines / bytes at 2c50978 | Lines / bytes after |
|---|---:|---:|
| Production Work | 1,161 / 37,328 | 1,161 / 37,328 |
| All Work tests | 5,037 / 171,579 | 4,958 / 171,324 |
| compiler.c | 1,577 / 56,058 | 1,397 / 51,100 |
| cases.c | 1,035 / 34,607 | 849 / 31,190 |
| check.h and fixtures.h | 73 / 1,891 | 350 / 9,924 |
| grouping.c | 475 / 17,372 | 485 / 17,459 |

The drivers lost 366 lines. Counting shared fixtures, the owner types,
explicit context arguments and layout checks leaves a net reduction of
79 lines and 255 bytes. The main reduction is in repeated work.

| Linked bytes, C11 at -O2 -g | GCC .text | Clang .text | GCC .bss | Clang .bss |
|---|---:|---:|---:|---:|
| Work consumer | 14,726 → 14,726 | 14,730 → 14,730 | 8 → 8 | 8 → 8 |
| Compiler test | 89,792 → 89,600 | 121,447 → 118,999 | 855,536 → 48 | 855,376 → 8 |
| Standalone reference | 32,595 → 33,419 | 47,429 → 56,347 | 1,700,504 → 16 | 1,700,440 → 8 |

Summed across the two changed executables, text grew 632 B with GCC
and 6,470 B with Clang. GCC emitted separate `possible_case` and
`writers_case` constructors (430 and 481 B) as their callers shrank.
Clang inlined checks and setup into the groups. Static call sites to
`ref_enumerate` rose from 2 to 35 and to `ref_check` from 27 to 51.
The invalid group grew from 2,133 to 4,391 B. The order, lifetime,
event, cell and rejection helpers lost their standalone symbols.
The compiled sizes of both interpreter entry points stayed fixed with
each compiler. These changes are confined to tests. Consumer disassembly
and archive checks found no private scheduler or reference code.

## Reproduction

Use `ae5a57d` for these results with its own fixtures and runners.
Run in Bash from the repository root. Direct and isolated tests require
only C11. The separate archive and allocation checks use SDK headers.

```bash
set -eu
repo=$PWD
out=$(mktemp -d)
expected=$repo/docs/data/vrx-22/batching/work.log
for cc in gcc clang-19; do
    for run in run isolate; do
        CC=$cc sh vendor/vrx/tests/work/$run.sh > "$out/$cc-$run.log"
        cmp "$expected" "$out/$cc-$run.log"
    done
done
sh vendor/vrx/tests/archive.sh > "$out/archive.log"
cmp "$expected" "$out/archive.log"
bash benchmarks/vrx/cpu/selection.sh "$out/links" 2c50978
```

Use the export from that check to reproduce the original driver and
the two streams. Compare each stream without filtering any rows out
of the pair.

```bash
flags=(-std=c11 -pedantic-errors -Wall -Wextra -Werror -Iinclude)
suite=(tests/work/{compiler,reference,replay,large,grouping,blocks,policies}.c)
(
    cd "$out/links/vendor/vrx"
    gcc "${flags[@]}" -O2 -g $(pkg-config --cflags sdl3) "${suite[@]}" src/work/*.c \
        "$repo/benchmarks/vrx/cpu/consolidation.c" "$out/links/before-gcc/module.o" \
        -Wl,--wrap={malloc,calloc,realloc,free,work_compile} -o "$out/old"
    "$out/old" > "$out/old.log"
)
records='^(work |result |step |source |output |batch |edge )'
for log in "$out/old.log" "$out/links/after-gcc/plans.log"; do
    grep -E "$records" "$log" > "$log.public"
    grep -vE "$records" "$log" > "$log.report"
done
for part in public report; do
    cmp "$out/old.log.$part" "$out/links/after-gcc/plans.log.$part"
done
```

For layout isolation, link the same checks with a temporary entry point.

```bash
(
    cd vendor/vrx
    gcc "${flags[@]}" -Dmain=all_schedules -c tests/work/compiler.c -o "$out/driver.o"
    gcc "${flags[@]}" -Itests/work "$out/driver.o" "${suite[@]:1}" src/work/*.c \
        -x c - -o "$out/layout" <<'C'
#include "check.h"
#include <stdlib.h>
int main(void) {
    Comparison *c = malloc(sizeof(*c));
    CHECK(c);
    check_grouping(c);
    free(c);
}
C
    "$out/layout" > "$out/layout.log"
    sed -n '/^fixed steps=21 break=0/,/^large run:/p' "$expected" | cmp - "$out/layout.log"
)
```

For standalone sizes and execution counts, run each driver on its own
revision. Inspect the executed loop **bodies** in `compiler.c.gcov`
for predecessor and dependency visits. Use `nm -S --size-sort --radix=d`
and `objdump -d` on each reference executable for symbol sizes and call sites.

```bash
for root in "$out/links/vendor/vrx" "$repo/vendor/vrx"; do
    dir=$(mktemp -d "$out/counts.XXXXXXXX")
    (
        cd "$root"
        cat tests/work/* | wc -lc
        for cc in gcc clang-19; do
            "$cc" "${flags[@]}" -O2 -g tests/work/{reference,cases}.c -o "$dir/$cc-ref"
            size -A "$dir/$cc-ref"
        done
        cd "$dir"
        gcc "${flags[@]}" -I"$root/include" -O0 --coverage "${suite[@]/#/$root/}" \
            "$root"/src/work/*.c -o check
        ./check > check.log
        gcov -b check-{compiler,reference,replay,grouping,policies}.gcno
    )
done
```

For the separate whole-process heap count, use the same optimized
links with GNU ld wrappers on `malloc`, `calloc`, `realloc` and `free`.
Count positive requested sizes, retiring the former block before each
resize. Track the maximum live sum through the final free. Count zero
requests separately. The [public probe](../../benchmarks/vrx/cpu/consolidation.c)
instead measures just the interval inside each `work_compile`.
