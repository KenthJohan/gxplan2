# Production batch scheduling in Work

Milestone 22, **Move production batch scheduling into Work**, verified
2027-01-01. The implementation control is [the native traversal](native-batches.md)
at `a862ca2`. The starting tree at `23d6143` changed the roadmap, findings
and an unrelated Asteroids control. VRX and the batch probes were identical.
[Checks and sizes](../data/vrx-22/batching/checks.txt) ·
[Work report](../data/vrx-22/batching/work.log) ·
[Final pairs](../data/vrx-22/batching/times.csv) ·
[Trial pairs](../data/vrx-22/batching/trials.csv) ·
[Medians](../data/vrx-22/batching/medians.csv)

## Decision ownership

The two compilers could disagree because the renderer repeated the
portable cut rule in separate loops for cached state and general indexed
draws. Both production callers now instantiate
[one Work scan](../../vendor/vrx/src/work/scheduling/prefix.h). Its inputs contain
no proposed cut positions. It owns the cursor, compares the next unit
with remaining space, asks for class equality only when a join is possible,
splits at the latest legal gap and passes a complete range to the sink.

| Removed from the control | Current owner and reason |
|---|---|
| State loop stopped at the first key change, limit or interval end. | [Ordering](../../vendor/vrx/src/rendering/compiler/sort.c) proves unit width and common layout. [Packet facts](../../vendor/vrx/src/rendering/compiler/batch.h) then use the cached state. Work schedules those units. Even a proven interval can change pipeline. |
| General indexed loop calculated remaining instances, free space, packet splits and advances. Arrays and generated draws bypassed scheduling. | A divisible packet supplies N records of width one. A fixed draw supplies N records of width N and both breaks. Width alone would join two fixed singletons. All use the same Work scan. Reference mode adds breaks between packets while retaining permitted splits. |
| The portable prefix took one slice per call. Callers tracked partial batches and the prefix patch maintained a second packet implementation. | [Work operations](../../vendor/vrx/src/work/compiler/batch.c) supply gaps and executor support. The scan retains a partially consumed run and reads each run once. Deleted `vrx_walk_batches`, the patch, its two replacement objects and their runner branches. [Historical reproduction](../work-equivalence.md#work-on-typed-packets) remains pinned. |
| The private unit score manufactured numeric keys for successive classes. | [Certified merges](../../vendor/vrx/tests/work/classes.h) compare typed keys directly. [Original and exchange scores](../../vendor/vrx/tests/exchange/score.c) use the production packet facts and a local byte budget. The score object separates this input type from the certified unit specialization. |

**Remaining specialization.** The compiler generates separate code for
different readers and sinks. Only one source chooses ends. Work retains
breaks on operations. Rendering retains [fixed cuts](scheduling-state.md#order-and-cut-traces)
in interval scratch even if the marked packet moves. [Packet classes](../../vendor/vrx/src/rendering/compiler/class.h)
distinguish resident identity, mesh and logical ID mode. Equal bindings
cannot establish movement permission or eliminate a side effect.
The [packet sink](../../vendor/vrx/src/rendering/compiler/batch.h) maps ranges to
packet offsets. [Emission](../../vendor/vrx/src/rendering/compiler/batch.c) owns phase storage. Only host tables consume bytes. The cap
on total bytes can reject a sequence of individually legal batches.
Copy adjacency is directional. Stable grouping and renderer exchange
remain private. The independent enumeration and decoders retain their
own legality checks.

## Decision traces

Two four-record inputs in one class, all internal gaps permitted,
capacity three. The [public Work fixture](../../vendor/vrx/tests/work/grouping.c)
requires operation 2 before 1. Both read the same import, write distinct
outputs and emit one event each. The [renderer fixture](../../vendor/vrx/tests/prefix/packets.c)
records packets 2 then 1, orders them by sequence and passes intervals
to production. Positions below are zero-based in the resulting order.
Each reader supplies runs of four width-one units.

| Work decision in `work_scan` | Portable flat range | Native `[first,end), skip, instances` |
|---|---|---|
| Four records exceed three free slots. Consume three and carry one. | [0,3) | [0,1), 0, 3 |
| Take that one. No break, the next width fits and keys compare equal. Join two records of the next input and carry two. | [3,6) | [0,2), 3, 3 |
| Consume the suffix. End of input closes the batch. | [6,8) | [1,2), 2, 2 |
| Repeat with a required cut. Work sees `before` on operation 1. VRX supplies separate intervals ending at positions 1 and 2. In both, close after the first suffix even with two slots free. | [0,3), [3,4), [4,7), [7,8) | [0,1), 0, 3 · [0,1), 3, 1 · [1,2), 0, 3 · [1,2), 3, 1 |

Independent enumeration and replay give masks **36** and **76**.
Mask 18 also minimizes the unbroken count, so checking cost alone
would miss a different cut. Reference rendering gives the second set of
ranges without a phase boundary. A 127-byte budget fails the last draw
in all three cases. A 128-byte retry reuses the allocation and matches
every span. The same fixture passed against the archived production code.
On 4,096 certified units, each 128-entry state run gives 127 then 1
at capacity 127. No packet expansion is needed.

## Matched outcomes

* Direct and isolated GCC and Clang C11, Bake and fresh archive passed.
  The [public probe](../../benchmarks/vrx/cpu/selection.sh) matched all
  19,441 calls per build including diagnostics, sources, lifetimes,
  dependencies, orders, batches and allocation reports. Consumer links
  excluded research policies, counters, oracle and renderer dependencies.
  The independent [reference](../../vendor/vrx/tests/work/reference.c)
  and [replay](../../vendor/vrx/tests/work/replay.c) checked reads, outputs
  and effects. All four layouts agreed on 5,720 feasible and 3,496
  rejected profiles. Private selection retained 6,667 batches on 10,000
  units and 604 wins versus exchange on the free cases.
* Each of production, exchange and selection matched its **own** SDL
  and Vulkan headless report from `a862ca2` byte for byte. All six also
  matched the [retained controls](../data/vrx-22/native/). Each checked
  384 streams, 88 expected rejections, 234 correctness faults and 99
  count faults. The [decoder](../../vendor/vrx/tests/equivalence/decode.c)
  and [Vulkan observer](../../vendor/vrx/tests/vulkan_commands/observe.c)
  checked selections, local shader IDs across splits, effective bindings
  and order independently. Vulkan also detected 805 argument or binding
  faults, 528 dependency faults and 18 redundant binds per build.
* Unordered excess stayed 36 / 9 / 0. Exchange saved 27 draws and 36
  T2 buffer binds. Selection saved 36 and 45. Free A B C A stayed
  1234 / 1234 / 1423. Strict order kept four draws. Early grouping,
  compact recording, phase budgets, allocation failures and retries
  matched. Portable and array tests, compiler, planning, stream,
  integration and replay passed with warnings as errors. Clang address,
  undefined behavior and leak checks passed on Work and the phase probes.

## Work and storage

One scan takes O(r + b) work for r runs and b emitted batches plus
input discovery and class comparisons. Operation gap discovery is linear
in inspected records. Lookahead, run and output range use constant
space. No extra scan, materialized order, runtime policy dispatch or
heap request was introduced. A run and a range occupy 24 and 32 B on
this host. Production entry storage stays 32 B per packet across the
two spans. Requested bytes exclude stack and allocator metadata.

| Matched input | Work per pass | Heap in both builds |
|---|---|---|
| 4,096 state units, 32 classes | 4,096 slices, 64 draws | Four growth calls retain 1,280 B of output, zero scheduler scratch |
| Same with 17 instances | 4,608 slices, 576 draws. A single 134,217,728-instance probe still takes three slices. | Eight growth calls retain 20,480 B, zero scheduler scratch |
| Portable 4,096 operations, 17 records, every gap legal | 65,536 internal gaps. Previously 69,632 single-record spans. Now 4,096 runs and 4,608 slices. | Preallocated order, classes and output, zero partition requests |
| Native A B A / A B C A | 3 / 4 production slices. With emission, exchange visits 12 / 20. Selection visits 12 / 16 units plus 6 / 8 merge copies. | One 160 B output request. Exchange adds none. Selection adds one 96 / 128 B request, released before the next interval. |
| 10,000 free portable units | Public exchange gives 9,999 batches. Private selection uses 50,000 visits and 140,000 copies. | Five positive public requests, 880,000 B temporary and 639,976 B returned. Selection adds one 160,000 B request. |

Exchange still rescans each trial and can be quadratic on units.
Certified merging takes O(n log n) work. Its largest simultaneous
temporary request is 32 B per packet or 16 B per rank on this machine.

## Source and linked size

All files in each VRX directory, including scripts. Subsets overlap.
Source growth includes the typed input contracts and independent traces.

| Source | Lines / bytes at a862ca2 | Lines / bytes after |
|---|---:|---:|
| Production src | 13,479 / 514,104 | 13,574 / 516,767 |
| Work | 1,071 / 34,752 | 1,161 / 37,328 |
| Rendering compiler | 2,684 / 103,731 | 2,689 / 103,818 |
| Tests | 25,803 / 1,072,091 | 25,844 / 1,073,315 |
| Work tests | 4,942 / 168,494 | 5,037 / 171,579 |
| Exchange tests | 535 / 18,839 | 545 / 19,155 |
| Prefix tests | 192 / 7,925 | 150 / 6,992 |
| External CPU probes and runner | 126 / 4,838 | 187 / 6,955 |

| Linked executable .text bytes, GCC 15.3 unless specified | Production | Exchange | Selection |
|---|---:|---:|---:|
| Renderer core without device backends | 132,614 → 133,446 | | |
| SDL headless | 193,678 → 194,526 | 195,038 → 196,158 | 197,118 → 198,206 |
| Vulkan headless | 219,198 → 220,046 | 220,574 → 221,694 | 222,654 → 223,806 |
| Work consumer / tests | 14,022 → 14,726 / 87,808 → 89,792 | | |
| Work consumer / tests, Clang 19.1.7 | 14,122 → 14,730 / 119,191 → 121,447 | | |

Inlining the reader and output trades code size for fewer calls.
GCC's `vrx_batch_phase` symbol grew from 1,347 to 2,204 B. Static
stack estimates grew 208 → 256 B for that function and 128 → 224 B
for `work_partition` plus an 8 B run reader. Private exchange and
selection entry estimates changed from 192 / 272 to 176 / 288 B.
The trial scorer uses 56 B and the class scorer 64 B. These are
per-function estimates. Peak stack was not measured.

## Batch CPU time

AMD Ryzen 7 7800X3D, CPU 4, performance governor, Linux 7.3.0-27
x86-64, GCC 15.3 `-O2` without LTO. Eight alternating pairs per
implementation, thread CPU clock, 16 warmups. Every order and range
check runs outside the clock. Medians use nanoseconds per pass.
Percentage changes are medians of paired ratios, with four pairs per
order. A slowdown above 5% in both orders triggered investigation.

[Renderer](../../benchmarks/vrx/cpu/batches.c) times only
`vrx_batch_phase` on 4,096 ordered entries with warm output. State
and split use 32 runs of 128 at capacity 127, 1,024 passes per sample.
A B C A uses 1,024 four-packet intervals at capacity two and 128 passes,
including private search and merge allocation where enabled.
[Portable](../../benchmarks/vrx/cpu/work-batches.c) times only
`work_partition` on prepared classes and ranks. Trial uses unchanged
positions. Emission writes a cleared output. Each of 4,096 operations
borrows the same hot array of 1 or 17 records, every gap legal. Samples
average 512 or 64 passes respectively. This excludes validation, sorting,
storage search, GPU work and frame latency.

| Case | Median ns before → after | Paired change | Control first / candidate first |
|---|---:|---:|---:|
| State | 2,398 → 2,573 | +6.99% | +6.99% / +7.53% |
| Split | 13,588 → 13,763 | +2.16% | +3.03% / +0.66% |
| A B C A production | 19,127 → 18,418 | −5.13% | −3.61% / −6.57% |
| A B C A exchange | 84,932 → 69,857 | −17.77% | −18.20% / −17.55% |
| A B C A selection | 68,381 → 64,664 | −5.42% | −5.28% / −5.75% |
| Portable score, one record | 14,734 → 13,205 | −10.85% | −9.48% / −11.15% |
| Portable emission, one record | 16,169 → 13,255 | −18.34% | −18.16% / −18.86% |
| Portable score, 17 records | 109,488 → 43,497 | −60.82% | −60.59% / −61.89% |
| Portable emission, 17 records | 150,938 → 43,365 | −71.05% | −70.75% / −71.67% |

State pairs ranged from −32% to +74% and split from +0.36% to +60%.
Keep all samples. The state median exceeded the investigation threshold
in both orders. Small differences are sensitive to placement and noise.
The portable improvement concerns runs of legal gaps. Irregular gaps can
still require a separate read for every span.

### Optimization decisions

The [research guide](../research.md#sharing-an-algorithm-across-layouts)
motivates checking generated control flow and working on runs directly.
The [trials](../data/vrx-22/batching/trials.csv) use the same pinned
control, flags, inputs and output assertions. Build names identify
intermediate local experiments.

| Build | Observation and decision |
|---|---|
| first | The archived width mapping updated a pending span per slice. State took 12,471 ns (+426%), split 26,857 ns (+100%). No extra allocation explained this cost. |
| scan, records | Keeping the open batch inside Work reduced state to 4,242 ns. Disassembly still showed layout tests and integer division in the repeated-unit loop. Switching to record counts and two call sites reduced split to 16,316 ns but GCC outlined a single scan. |
| inline, cursor | Forcing only the scan inline left an out-of-line sink. A B C A took 38,421 ns. Returning a materialized cursor per draw took 58,032 ns. A further cursor variant failed warnings as errors. Discard both designs. |
| fused, units | Inlining the sink too brought split to 13,690 ns. Excluding indivisible units from the split branch and testing remaining room once brought state from 4,031 to 2,573 ns. Keep these specializations of the same source. |
| matched, packed | A portable scan with one run per permitted record scored 17-record inputs in 306,695 ns. Grouping consecutive gaps reduced it to 56,626 ns. GCC outlined the reader, and unit scores rose to 45,935 ns. |
| portable-final, final | Inlining the operation reader brought unit scoring back to 13,115 ns. Share the inlining annotation across the scan and hot accessors with ordinary C11 inline elsewhere. Rebuild and remeasure portable passes. The three renderer probe executables compared byte for byte with the measured ones. |

**Bounded follow-up.** At the next Work scan change, compare keeping
the certified class value in a scalar with rereading the head entry.
Run eight alternating pairs on the same state, split and A B C A
inputs. Retain the change only if both state order medians improve by
over 5%, no other production case regresses over 5% in both orders,
all matched reports agree and heap stays fixed. Stop at eight pairs.
A remaining difference does not justify another renderer scheduler.

## Reproduction

Use `2c50978` for these results with its own fixtures and runners.
Run from the root with Bake, Bash, GCC, Clang 19, GNU binutils,
SDL 3.5.0 and Vulkan 1.4.357 headers. The renderer uses GNU C11 and
portable tests use strict C11. The probes check the two implementations
against explicit expected ranges. The [median table](../data/vrx-22/batching/medians.csv)
uses `total_thread_ns / repeats` per row. Match rows by case and pair,
then take the median of `100 × (after / before − 1)`. Odd pairs run
the control first. The linked comparison uses the current
fixtures on both public implementations.

```bash
set -eo pipefail
out=$(mktemp -d)
for cc in gcc clang-19; do
    for target in run isolate; do
        CC="$cc" sh "vendor/vrx/tests/work/$target.sh" > "$out/$cc-$target.log"
        cmp docs/data/vrx-22/batching/work.log "$out/$cc-$target.log"
    done
    CC="$cc" bash vendor/vrx/tests/run.sh --prefix
done
bake rebuild vendor/vrx
sh vendor/vrx/tests/archive.sh > "$out/archive.log"
cmp docs/data/vrx-22/batching/work.log "$out/archive.log"
bash benchmarks/vrx/cpu/selection.sh "$out/links" a862ca2
git archive a862ca2 vendor/vrx | tar -xf - -C "$out"
for name in equivalence vulkan-commands; do
    (cd "$out" && VRX_TEST_REPORTS="$out/base-$name" bash vendor/vrx/tests/run.sh "--$name" > "$name.log")
    VRX_TEST_REPORTS="$out/$name" bash vendor/vrx/tests/run.sh "--$name" > "$out/current-$name.log"
    for kind in production exchange select; do
        cmp "$out/base-$name/$kind.log" "$out/$name/$kind.log"
        gzip -dc "docs/data/vrx-22/native/$name-$kind.log.gz" | cmp - "$out/$name/$kind.log"
    done
done
CPU=4 bash benchmarks/vrx/cpu/batches.sh "$out/cpu"
```

For source counts and renderer links use the [same core commands](native-batches.md#reproduction)
in each tree. Use the current `tests/prefix/packets.c` with
`src/compiler/{batch,sort}.c` and `-Wl,--wrap=realloc` for the extra
baseline trace. To reproduce `first`, apply the archived
`tests/prefix/batch.patch` to an exported `a862ca2` batch object source
as in that revision's test runner. Compile with `-DVRX_TEST_PREFIX_WIDTHS`
and `-Isrc/compiler` in place of the production probe's batch source.
The remaining intermediate measurements describe local development
builds. Only the baseline, archived experiment and final implementation
are maintained as reproducible executables.
