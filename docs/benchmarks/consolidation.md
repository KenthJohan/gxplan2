# Architectural consolidation

Verified 2027-01-01 on `work-model`. The control is `429fd35`. Only
the roadmap changed between that revision and the starting tree
`0e14fe9`. This is a deterministic comparison of code, plans, commands
and storage. It includes no device execution or timing.

## Assessment and ownership

The public entry always chose one adjacent exchange. The linked object
still accepted a policy argument and implemented all three choices.
That made the class merge, its scratch allocation and its counters part
of a Work application. Moving the selector and the other choices to
[tests](../../vendor/vrx/tests/work/policies.c) removes the only reason
to pass research state through the compiler.

| Decision | Owner and callers | Boundary |
|---|---|---|
| Resolve reads, prepare live work and publish the plan | [Work](../../vendor/vrx/src/work/compiler/compile.c) serves the public entry and the original-order and class controls. | Same validation order, binding, diagnostic, ownership transfer and cleanup. The compiler never executes a domain function. |
| Ready heap, cycle witness, backwards producer closure and explicit bridges | [Graph traversal](../../vendor/vrx/src/work/graph/traversal.h) on [Work ranks](../../vendor/vrx/src/work/compiler/prepare.c) and [renderer declaration indices](../../vendor/vrx/src/rendering/constraints/projection.c). | Owners supply keys, adjacency, active counts, roots and rollback. Rendering also needs live reachability to prove reuse. |
| Sort pairs and combine equal endpoints | The same header now reduces both native arrays in place. | Work reduces arcs before linking. Rendering reduces its public ID pairs after traversal. Combining parallel arcs earlier can [change a cycle witness](specialization.md#graph-projections). |
| Binding feasibility and lifetime checks | [Work](../../vendor/vrx/src/work/compiler/storage.c) searches both reuse directions and rechecks concrete trials. [Rendering](../../vendor/vrx/src/rendering/constraints/dependencies.c) requires a proven direction. | Possible cell clobbers, byte and image ranges, pass rounding and retirement have different contracts. Expanding one 1,024-word patch to cells previously [retained 123,320 B versus 1,204 B](specialization.md#coverage-storage-and-lifetime). |
| Original score, exchange trials and ties | [Exchange](../../vendor/vrx/src/work/scheduling/exchange.h) on live ranks in [Work](../../vendor/vrx/src/work/compiler/batch.c) and native entries in the [private renderer comparison](../../vendor/vrx/tests/exchange/trials.c). | Work checks edges and lifetimes. Rendering supplies one already permitted unordered interval and its native cost. Production [phase sorting](../../vendor/vrx/src/rendering/compiler/sort.c) stays unchanged. |
| Longest legal prefix | [Count rule](../../vendor/vrx/src/work/scheduling/prefix.h) for Work scoring and emission, [compact and indexed tests](../../vendor/vrx/tests/work/grouping.c), class scores and [two historical packet builds](../work-equivalence.md#work-on-typed-packets). | Each layout supplies legal gaps, classes and widths. The [native batcher](../../vendor/vrx/src/rendering/compiler/batch.c) keeps state runs, mesh and binding checks, generated draws, instance offsets and device budgets. Both [packet mappings](../work-equivalence.md#work-on-typed-packets) previously grew text by 685–2,246 B at unchanged allocation counts. Copy adjacency is directional. |
| Class admission, merge and instrumentation | Only [policy tests](../../vendor/vrx/tests/work/policies.c) access graph state for admission. The [merge](../../vendor/vrx/tests/work/classes.h) operates on ranks and class keys. | No class policy, dispatcher, counters, compiler copy or test callback in the library. The adjacent control uses the public entry. |

The old [compiler test](../../vendor/vrx/tests/work/compiler.c) ran whole
families three times and matched answers by position in a table sized to
the largest family. Now one input owns one enumeration. Each policy gets
fresh mutable declarations for fault injection. The tests compare the
complete rejection diagnostic between policies. Only the selected orders,
cuts and counts are needed across policies. This removes the 4,096-entry
limit and reduces 30,621 family enumerations to 10,207. The 9,221
fixed-order inputs still run once each.

The [packet probes](../../vendor/vrx/tests/support/packet_phase.h) share
one packet layout, indexed constructor and allocation counter. Their
expected spans, boundary cases and retries stay local. The [exhaustive
reference](../../vendor/vrx/tests/work/reference.c), [replay](../../vendor/vrx/tests/work/replay.c),
[contiguity checks](../../vendor/vrx/tests/work/blocks.c), [T2 decoder](../../vendor/vrx/tests/equivalence/decode.c)
and [Vulkan observer](../../vendor/vrx/tests/vulkan_commands/observe.c)
remain unchanged. The sparse quotient uses FIFO order on a resolved DAG
and is checked by permutations and Boolean multiplication. Imposing the
production ready heap would change its work and reduce independence.

## Source and linked size

[Measurements and symbols](../data/vrx-20/links.txt) on Ryzen 7 7800X3D,
x86-64 Linux 7.3.0-27, GCC 15.3, Clang 19.1.7 and GNU binutils 2.47.
Count all physical lines and bytes of C sources and headers under each
directory, including comments and blanks. Subsets overlap the totals.
The 24 public headers are unchanged and excluded.

| VRX source | Control lines / B | Consolidated lines / B |
|---|---:|---:|
| Production `src/` | 13,540 / 516,538 | 13,378 / 511,219 |
| Of which `src/work/` | 1,212 / 39,366 | 1,063 / 34,292 |
| Tests `tests/` | 23,683 / 986,284 | 23,880 / 993,094 |
| Of which `tests/work/` | 4,482 / 151,043 | 4,694 / 158,095 |
| Both native packet probes including shared setup | 225 / 9,669 | 210 / 9,427 |

Production lost 162 lines. Test code grew by 197, including relocation
of the comparison and explicit per-input checks. Combined C source grew
by 35 lines and 1,491 B. Outside these counts the three Work and archive
shell scripts stayed at 73 lines (2,691 → 2,807 B). The separate
[measurement script](../../benchmarks/vrx/cpu/consolidation.sh) and
[probe](../../benchmarks/vrx/cpu/consolidation.c) add 142 lines and
5,775 B under benchmarks.

| Executable section in bytes | Control | Consolidated | Change |
|---|---:|---:|---:|
| GCC consumer `.text` | 16,480 | 14,113 | −2,367 |
| Clang consumer `.text` | 16,507 | 14,555 | −1,952 |
| Clean Bake debug archive, GCC consumer `.text` | 24,689 | 21,880 | −2,809 |
| GCC compiler comparison `.text` | 79,776 | 83,344 | +3,568 |
| Clang compiler comparison `.text` | 111,195 | 116,503 | +5,308 |
| GCC compiler comparison `.bss` | 904,176 | 855,088 | −49,088 |
| Clang compiler comparison `.bss` | 904,048 | 855,000 | −49,048 |

The uninstrumented [consumer](../../vendor/vrx/tests/work/consumer.c)
and Work objects used identical C11 `-O2 -g` flags on both sides, no LTO
or section garbage collection. Use `size -A` for executable code.
The clean Bake row uses the installed headers and full 45-object
`libvrx.a` in a fresh home on each side. Both links require only the
C runtime. The other consumer rows use temporary archives of the four
C11 objects to isolate compiler differences. VRX ships one library.

GCC retained a local class scorer. Clang showed no class function in
`nm`, yet `objdump -dl` attributed instructions inside `work_group` to
the merge passes and counter updates in `classes.h`. Both control
consumers called `malloc` for rank scratch. After consolidation neither
has the policy entry, admission, merge, counter updates, test source
lines or that allocation call. The test binary still exercises all three
policies. Its 49,152 B control table became 72 B of per-input choices.

## Work and storage

All [19,437 public calls](../data/vrx-20/plans.log.gz) and
[955 renderer graph builds](../data/vrx-20/graph.log.gz) matched every
allocation report. The linker [probe](../../benchmarks/vrx/gpu/graph/space.h)
counts positive requested allocations and reallocations during a call.
Peak scratch counts simultaneous blocks released before return. Peak
total also includes returned storage. These peaks can occur at different
times. Exclude inputs, allocator metadata, zero-byte calls, internal libc
allocations and stack. Reallocation replaces the old request.

| Matched workload, both revisions | Positive requests | Peak total B | Peak scratch B | Returned B |
|---|---:|---:|---:|---:|
| First separate replacement | 15 | 1,280 | 906 | 376 |
| 10,000 unit events, public exchange | 5 | 1,519,976 | 880,000 | 639,976 |
| 257-step reverse chain, two survivors | 17 | 44,008 | 43,416 | 592 |
| Renderer graph with largest scratch | 16 | 589,900 | 589,824 | 76 |

A separate count at the `calloc` wrapper, before the space probe drops
empty requests, found **20,004 zero-size calls** alongside five positive
requests in the 10,000-event case with both compilers on both revisions.
There are two empty operand lists per step plus empty version, output,
dependency and source arrays. The [counts](../data/vrx-20/links.txt)
expose allocator traffic that requested bytes miss. Exchange itself
allocates no trial scratch.

Compiler stack reports for the scheduling function went from 256 to
128 B on GCC and 184 to 152 B on Clang. The reports cover individual
frames. The full call chain depends on inlining and the supplied callbacks.

The production bounds are unchanged. Each pair reduction costs one
library sort plus a linear pass with constant explicit scratch. A ready
sort costs O(E + V log(V+1)) for V nodes and E arcs. Explicit bridges
can walk predecessors per survivor. Storage may branch exponentially.
After the first safe order there are at most n−1 exchanges for n live
steps. One trial can scan all records, operands, exits, sources and
co-located source pairs. The last term can be quadratic in sources.
On unit events the public search is quadratic in n and still emits
9,999 batches at 10,000. The [test-only class merge](work-selection.md#scaling-comparison)
retains O(n log n) work on that family, one extra 160,000 B block
and 6,667 batches. The original order gives 10,000. No new permission
to reorder follows from class equality.

## Verification

- The matched driver routes the same inputs to each revision's public
  entry in separate links. It records declaration indices, operand
  indices, dependencies and reason bits, locations, inclusive lifetimes,
  exits, batch slices, and diagnostic status, text, endpoints and reasons.
  The four GCC and Clang logs matched byte for byte. They cover 11,048
  successes, 996 invalid inputs, 1,798 cycles, 1,686 unsafe bindings and
  3,909 unsupported inputs. Bounded replay checks actual reads, payloads,
  outputs, effects and cuts against the independent answers. The nine
  larger calls use explicit assertions outside enumeration.
- [Before](../data/vrx-20/before-work.log) and [after](../data/vrx-20/work.log)
  Work reports match as multisets of lines. Policy rows now print by
  input. Both compilers, isolated copies and the installed archive agree.
  All 16 plan faults per policy, 25 reference trace faults, 54,253
  partition cases, 9,216 grouping profiles and 3,052 free class cases
  passed. Clang address, undefined behavior and leak checks passed.
  Leak inspection required running the same binary outside process tracing.
- [Portable](../data/vrx-20/portable.log.gz), [SDL command](../data/vrx-20/equivalence.log.gz)
  and [Vulkan command](../data/vrx-20/vulkan-commands.log.gz) logs match
  byte for byte against the control, including 990 graph and plan
  projections, exact orders, cuts, draws and binds. Each target retained
  312 production streams, 88 expected rejections, 216 correctness faults
  and 99 count faults. Vulkan also detected 661 argument or binding
  faults, 456 dependency faults and 18 redundant binds in production.
  Existing prefix, exchange, early grouping and recording variants
  passed. No renderer class grouping or frame measurements were added.

## Reproduction

Use `3e33b8b` for these results with its own fixtures and runners.
Run at the repository root with Git history, GCC, Clang 19, GNU binutils,
Bake and SDL3 and Vulkan headers (tested with 3.5.0 and 1.4.357).
The [standalone C11 checks](../../vendor/vrx/WORK.md#build-and-test)
remain SDK-free. The measurement harness uses the existing allocation
probe with SDL headers. Its private object link localizes each revision's
internal symbols so the current test driver can replay the public plan
without copying the compiler. This instrumentation stays out of size
measurements.

```bash
set -euo pipefail
out=$(mktemp -d)
bash benchmarks/vrx/cpu/consolidation.sh "$out/cost"
gzip -dc docs/data/vrx-20/plans.log.gz | cmp - "$out/cost/after-gcc/plans.log"
gzip -dc docs/data/vrx-20/graph.log.gz | cmp - "$out/cost/after-graph.log"
bake rebuild vendor/vrx
sh vendor/vrx/tests/archive.sh | cmp - docs/data/vrx-20/work.log
for cc in gcc clang-19; do
    for suite in run isolate; do
        CC="$cc" sh "vendor/vrx/tests/work/$suite.sh" | cmp - docs/data/vrx-20/work.log
    done
done
for root in "$out/cost" "$PWD"; do
    for suite in portable equivalence vulkan-commands; do
        (cd "$root" && VRX_TRACE_PROJECTIONS=1 bash vendor/vrx/tests/run.sh "--$suite") |
            cmp - <(gzip -dc "docs/data/vrx-20/$suite.log.gz")
    done
done
```

For the Bake row, build each side in a fresh home as in the
[archive check](../../vendor/vrx/tests/archive.sh). Add `-O2 -g` to the
consumer compile. Run `size -A`, `nm -S` and `objdump -dl` before cleanup.
For sanitizers compile the compiler test sources from
[run.sh](../../vendor/vrx/tests/work/run.sh) and `src/work/*.c` with
Clang 19, `-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer`.
Set `ASAN_OPTIONS=detect_leaks=1`.
