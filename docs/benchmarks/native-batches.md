# Native packet classes and batch traversal

**Milestone 22, Share equivalent decisions.** Verified 2027-01-01 on
`work-model` against [the previous subsection](scheduling-state.md) at
`e7ac1bd`. Only the roadmap changed before the starting tree at `eb611e2`.
[Checks and sizes](../data/vrx-22/native/checks.txt) ·
[Decoded controls](../data/vrx-22/native/) · [CPU pairs](../data/vrx-22/native/times.csv)

## Decision ownership

The selector could disagree with batching because it reconstructed a class
from packed sort bits and a second list of geometry fields. It now compares
the same immutable packets as the general batcher. A zero result is class
equality. Only a separate interval proof permits substituting cached state.

| Before | Current owner | Dependency removed |
|---|---|---|
| `state_run`, `compatible` and the selector each described compatible layouts. | [Packet classes](../../vendor/vrx/src/rendering/compiler/class.h) order state, then flags, physical payload and geometry. [Ordering](../../vendor/vrx/src/rendering/compiler/sort.c) proves the latter three constant on batchable units with zero depth. [Gather](../../vendor/vrx/src/rendering/compiler/schedule.c) caches the same state. | Deleted `compatible` and the selector's packed-key and field logic. The [typed class accessor](../../vendor/vrx/tests/exchange/select.h) only follows packet references. |
| Equality compared two slices and three scalars. Selection listed the nine fields again. | [Geometry](../../vendor/vrx/src/rendering/resources/geometry.h) orders each full slice, stride, index format and count once. [Payload identity](../../vendor/vrx/src/rendering/resources/upload.h) maps frame reservations to zero and preserves resident IDs. | Validation, binding reuse and batching share value comparisons. Padding, instance addresses and input counts play no part in class order. |
| The patch rewrote the production loop and a nullable phase selected counting or emission. | [One traversal](../../vendor/vrx/src/rendering/compiler/batch.h) consumes a fixed interval, typed entry access and output. It handles isolated arrays and generated draws, state runs, joins, partial packets, capacity and byte charges. | Deleted the exchange source patch, patched scan and private emission pass. The [test link](../../vendor/vrx/tests/run.sh) selects a trial object at link time. It uses the exact production batch object for emission. |
| A job passed the entire device snapshot through ordering, batching and private scoring. | [Compilation](../../vendor/vrx/src/rendering/compiler/compile.c) keeps the snapshot for validation and gathering. [Ordering inputs and batch limits](../../vendor/vrx/src/rendering/compiler/plan.h) separate proof facts from instance capacity, storage bytes and permission to combine. | No device callback or upload plan in either scheduling input. Phase tests no longer construct those objects. |

[Trials](../../vendor/vrx/tests/exchange/trials.c) use dense local positions
and a read-only permutation. Each trial starts at zero draws and bytes.
[Emission](../../vendor/vrx/src/rendering/compiler/batch.c) uses phase positions,
carries the byte count across intervals and owns retained storage and
counters. The two typed instantiations cost private text but have one
source loop and no runtime callback or policy switch. The linker redirects
only the private phase entry. Production imports no research code.

The [exchange search](../../vendor/vrx/src/work/scheduling/exchange.h) still sees
positions and costs. The [unit merge](../../vendor/vrx/tests/work/classes.h)
still sees typed entries and comparisons. Its unit prefix score applies
only after certification. Every such unit uses one host record, so a
permutation preserves the local byte charge. The original score and
all adjacent reversals use the native walk. No packet expands into a Work program.

## Boundaries and counterexamples

| Tempting shortcut | Counterexample and required result |
|---|---|
| Treat the interval proof as a single class | A pipeline or material change passes local reproof with the same layout but still emits two draws. Conversely equal state with a different mesh needs two draws. Clearing the high sort words after ordering A B A P and A B A M still gives selection order 1324 and ends 234. |
| Group by owner number or by layout alone | Distinct frame reservations join. A frame and a resident table, two distinct resident slots or a single shader ID mode change require separate draws. Two identical resident owners can join. |
| Infer permission from equality | Two equal unbatchable draws remain separate. Strict A B A forbids movement. In unordered A X A an unbatchable X can move, exposing the A pair. Capacity one keeps even equal permitted units separate. |
| Share cut ownership | In A \\| B A B the marked B moves, but the cut after position one prevents joining the two As. In [mixed Work](scheduling-state.md#order-and-cut-traces) the break moves with event 5, saving two batches. |
| Score every native packet as one unit | At capacity two a three-instance B in A B A needs two fragments. Exchange emits three draws after moving B. An array or generated draw needs one call and no host table. |
| Reuse phase accounting in trials | For two A B A intervals, six records minus one byte admit each local score but fail the last emitted span. A failed first merge or single-interval exchange score must preserve prior output totals. Retry reuses storage and reproduces every key and span. |

The [field controls](../../vendor/vrx/tests/exchange/packets.c) set the
expected sign, interval proof and draw count independently. They vary one
field at a time, including the high bit of both 64-bit handles, and exercise
the general and locally proven paths. The [span checks](../../vendor/vrx/tests/prefix/packets.c)
cover capacity splits, ownership, arrays and generated draws separately.

## Matched outcomes

All six raw reports matched their own control byte for byte. The independent
[decoder](../../vendor/vrx/tests/equivalence/decode.c), [Vulkan observer](../../vendor/vrx/tests/vulkan_commands/observe.c),
[enumeration](../../vendor/vrx/tests/work/reference.c) and [replay](../../vendor/vrx/tests/work/replay.c)
were unchanged. Exact order, cuts, draw and binding counts, bytes and fault
results agree. These checks stop at decoded commands and observations.

| Per headless target | Production | Exchange | Selection |
|---|---:|---:|---:|
| Unordered excess draws | 36 | 9 | 0 |
| Draws saved relative to production | 0 | 27 | 36 |
| T2 buffer binds saved | 0 | 36 | 45 |
| Free A B C A order / draws | 1234 / 4 | 1234 / 4 | 1423 / 3 |

Each build checked 384 streams, 88 expected rejections, 234 correctness
faults and 99 count faults. Vulkan also detected 805 argument or binding
faults, 528 dependency faults and 18 redundant binds. The rest of the
runner output matched after excluding only size and stack lines. Both
prefix builds, early grouping and compact recording passed.

GCC and Clang direct and isolated C11 and the fresh Bake archive matched
the [Work control](../data/vrx-21/work.log). The public comparison matched
19,441 calls including plans, diagnostics, reads, lifetimes and allocations.
Independent replay checked outputs and ordered effects. The Work-only
consumer excluded test policies, counters and renderer dependencies.

## Work and storage

Both revisions retain 16-byte entries and two spans totaling 32 B per
packet. The walk costs O(n + d) for n packets and d draws. The general
path now carries the accepted payload into the next slice instead of
looking up that entry again. The local proof skips comparing the first
packet with itself. No additional pass or heap allocation is required.

| Matched inputs after sorting | Work on both sides | Allocations and peak requested scratch on both sides |
|---|---|---|
| 4,096 units in 32 state runs, capacity 127 | 4,096 slices, 64 draws | Four output growth calls retain 1,280 B. No scheduling heap. |
| Same runs with 17 instances per packet | 4,608 slices, 576 draws | Eight growth calls retain 20,480 B. No scheduling heap. |
| A B A / A B C A, capacity two | Production visits 3 / 4 slices. Exchange visits 12 / 20 with emission. Selection takes 12 / 16 linear visits and 6 / 8 merge copies. | One 160 B output allocation per phase. Exchange adds no heap. Selection adds one 96 / 128 B request. Two separate triples peak at 96 B over two requests. |
| Work, 10,000 free unit events | Public exchange gives 9,999 batches. Private selection gives 6,667. | Public compile makes five requests, 880,000 B temporary and 639,976 B returned. Selection adds one 160,000 B request. |

Positive requested bytes exclude allocator metadata and stack. Exchange
still costs O(n(n + d)) per eligible interval with d bounding draws per
trial. Certified grouping costs O(n log n) and 32 B of temporary heap per
packet in the largest active merge per worker. No new policy or production
adoption follows from these bounded tests.

## Source and linked size

All files under each VRX directory, including scripts and patches.
Subsets overlap. The new timing probe outside VRX adds 126 lines / 4,838 B.

| Source | Lines / bytes at e7ac1bd | Lines / bytes after |
|---|---:|---:|
| Production src | 13,386 / 511,679 | 13,479 / 514,104 |
| Compiler | 2,610 / 101,754 | 2,684 / 103,731 |
| Work production | 1,071 / 34,752 | unchanged |
| Tests | 25,837 / 1,074,875 | 25,803 / 1,072,091 |
| Work tests | 4,942 / 168,494 | unchanged |
| Exchange and selection implementation including old patch, excluding fixtures | 213 / 7,690 | 151 / 4,578 |
| Exchange directory including independent controls | 518 / 18,903 | 535 / 18,839 |

| GCC 15.3 linked executable .text bytes | Production | Exchange | Selection |
|---|---:|---:|---:|
| Renderer core, no fixtures or device backends | 132,537 → 132,614 | | |
| SDL headless | 193,582 → 193,678 | 194,462 → 195,038 | 195,822 → 197,118 |
| Vulkan headless | 219,118 → 219,198 | 219,998 → 220,574 | 221,358 → 222,654 |

The production batch symbol grew 1,332 → 1,347 B. The larger private
links pay for separately specialized counting and unchanged production
emission. GCC's per-function stack estimates leave production at 208 B.
Exchange / selection previously reported 272 / 352 B plus a 128 B scan.
The private entry now reports 192 / 272 B bounded dynamic frames with a
56 B walk. These estimates do not measure peak stack. Standalone Work
consumer / test text stayed 14,022 / 87,808 B with GCC and 14,122 /
119,191 B with Clang 19.1.7.

## Batch CPU time

[Eight alternating pairs](../data/vrx-22/native/times.csv) on Ryzen 7
7800X3D, CPU 4, performance governor, Linux 7.3.0-27 x86-64. GCC 15.3
GNU C11 `-O2`, no LTO. [The probe](../../benchmarks/vrx/cpu/batches.c)
times only `vrx_batch_phase` with the thread CPU clock. Reset the order
and check every entry, span and table total outside the clock. Reuse
output after 16 warmups. Each sample averages 1,024 phases for the two
layouts with 32 runs of 128 packets or 128 phases for 1,024 independent A B C A
intervals. Each phase has 4,096 inputs. The private calls include search,
merge allocation and emission. The review trigger was a production
slowdown over 5% in both order medians.

| Case | Median ns before → after | Median paired change | Control first / candidate first |
|---|---:|---:|---:|
| State | 2,504 → 2,386 | −4.34% | −7.47% / −2.48% |
| Split | 14,119 → 13,316 | −6.23% | −6.75% / −3.80% |
| A B C A production | 20,518 → 19,090 | −4.20% | −1.05% / −9.57% |
| A B C A exchange | 100,454 → 85,515 | −14.68% | −14.76% / −13.76% |
| A B C A selection | 77,507 → 68,826 | −11.22% | −12.72% / −10.60% |

No case triggered review. Production A B C A ranged from −23.46% to
+3.74% across pairs. Order sensitivity and code placement limit small
differences. This measures a warm CPU stage, excluding sorting, uploads,
GPU work and frame latency. Even the faster private selection here costs
more than three times production for the same input.

## Reproduction

Use the tree at `a862ca2` for this comparison. The
[next subsection](work-batches.md) replaced the native loop and updated
the timing runner to use this result as its baseline.

Run from the root with Bash, GNU binutils, SDL 3.5.0 and Vulkan 1.4.357
headers for integration. The [retained reports](../data/vrx-22/native/)
are the individual `e7ac1bd` controls. To recapture them, export
`git archive e7ac1bd vendor/vrx` to a fresh directory, replace the
runner's temporary build path with a fresh absolute directory per flag
and omit its cleanup trap. Keep `production.log`, `exchange.log` and
`select.log` before cleanup. These reports precede the paired summary.

```bash
set -eo pipefail
out=$(mktemp -d)
for name in equivalence vulkan-commands; do
    VRX_TEST_REPORTS="$out/$name" bash vendor/vrx/tests/run.sh "--$name" > "$out/$name.log"
    for kind in production exchange select; do
        gzip -dc "docs/data/vrx-22/native/$name-$kind.log.gz" | cmp - "$out/$name/$kind.log"
    done
done
bash benchmarks/vrx/cpu/batches.sh "$out/cpu"
for cc in gcc clang-19; do
    for target in run isolate; do
        CC="$cc" sh "vendor/vrx/tests/work/$target.sh" > "$out/$cc-$target.log"
        cmp docs/data/vrx-21/work.log "$out/$cc-$target.log"
    done
done
bake rebuild vendor/vrx
sh vendor/vrx/tests/archive.sh > "$out/archive.log"
cmp docs/data/vrx-21/work.log "$out/archive.log"
bash benchmarks/vrx/cpu/selection.sh "$out/links" e7ac1bd
```

The archived control alone needs the old exchange patch and input type.
The [timing runner](../../benchmarks/vrx/cpu/batches.sh) reads those from
Git. The [historical specialization probe](../../benchmarks/README.md#rendering-specialization)
still uses its original Work and VRX revisions.

For source counts and renderer-only links run in each VRX tree with a
fresh output directory. The core link includes
the common backend and no SDL or Vulkan implementation.

```bash
for dir in src src/work src/compiler tests tests/work tests/exchange tests/prefix; do
    find "$dir" -type f -print0 | xargs -0 cat | wc -lc
done
echo 'int main(void) {return 0;}' > "$out/main.c"
gcc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Iinclude "$out/main.c" \
    src/*.c src/{recording,resources,graph,compiler,backend}/*.c -o "$out/core"
size -A "$out/core"
nm -S --radix=d "$out/core"
```
