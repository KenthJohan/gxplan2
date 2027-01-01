# Scheduling state and candidate ownership

**Milestone 22, first subsection, verified 2027-01-01.** The control is
[Milestone 21](../../TODO-DONE.md#21-choose-algorithms-from-work-properties)
at `7f46578`. Only the roadmap changed between that revision and the
starting tree at `e22910e`. [Measurements and checks](../data/vrx-22/checks.txt)
cover the public Work compiler and private comparisons. Production VRX
rendering, public headers and the independent reference are unchanged.

## State ownership

Previously the selector installed a grouped order before knowing whether
exchange would win. It recovered the original from spent
graph counts and read test counters to price a group and size its allocation.
The native count pass also reset phase accounting. Now the search reads
trial positions, and each domain installs only its own winner.

| Fact | Owner and lifetime | Removed dependency |
|---|---|---|
| Safe ranks, semantics and storage | [Work preparation](../../vendor/vrx/src/work/compiler/compile.c) fixes the live order, arcs and location-sorted sources through comparison at one binding. [Storage](../../vendor/vrx/src/work/compiler/storage.c) borrows first and last use for each trial. Even a forbidden trial can overwrite them. Finalization restores the winner once. | Policy no longer reconstructs the original order or decides when to refresh lifetimes. |
| Support, classes and score | [Work partitioning](../../vendor/vrx/src/work/compiler/batch.c) checks spans and classifies once. After the last storage retry the heap allocation holds classes by rank for this profile. The initial score belongs to the prepared order. The plan receives its count at emission. | No trial writes a plan count or repeats classification. |
| Free Work regions | [Work admission](../../vendor/vrx/tests/work/regions.h) marks each live rank with its region start in the spent pending slot. Predecessors are already marked. Check incoming arcs, unit widths, break owners and all possible destinations once on this order. | Policy sees region facts. It never interprets queue slots, pending counts, adjacency or source layout. No inverse permutation remains. |
| Candidate and cost | [Exchange](../../vendor/vrx/src/work/scheduling/exchange.h) takes an initial cost and a domain scorer and returns a cost and pair position. [Grouping](../../vendor/vrx/tests/work/classes.h) lends a sorted run on improvement. The [selector](../../vendor/vrx/tests/work/policies.c) owns the allocation, exact grouped score and tie rule until installation. | No mutable entry accessor in exchange. No counter supplies a score, branch or allocation size. A gain in scratch counts separately from committing the winning ranks. |
| Native permissions and cuts | [Ordering](../../vendor/vrx/src/rendering/compiler/sort.c) fixes exclusive interval ends and state proofs in the other entry span. Only optimized unordered intervals admit moves. Effects stay isolated. Direct unit eligibility, [binding equality](../../vendor/vrx/tests/exchange/select.h) and device capacity apply to this snapshot. | No trial rediscovers a cut from the entry now at its start. Native entries stay 16 bytes. |
| Native cost and execution | The [private batch scan](native-batches.md#decision-ownership) uses local draw and byte counts. Only [emission](../../vendor/vrx/src/rendering/compiler/batch.c) receives a writable phase and checks cumulative table bytes. A score error aborts. | No trial resets phase totals, grows the output or writes selections. A later failure still requires retry from production order. |

## Order and cut traces

At capacity two, letters denote classes, digits identify distinct inputs
and brackets delimit emitted batches. Follow the [Work controls](../../vendor/vrx/tests/work/compiler.c)
and [decoded native commands](../work-equivalence.md#orders-and-commands).

| Input | Analysis | Selection | Execution |
|---|---|---|---|
| Free A B A | Work has three independently movable events with distinct reads. VRX has an unordered interval of compatible direct units, with different geometry for B. Both see an inversion and a three-batch start. | Stable grouping reaches the two-class bound. The exchange control independently picks its leftmost improvement. | Both private selectors emit `[13][2]`. Exchange gives `[2][13]`. Production Work chooses exchange. Production VRX keeps `[1][2][3]`. |
| Strict A B A | Work's 1 → 2 → 3 arcs forbid both reversals and free grouping. VRX strict order grants no movement. | Work rejects both exchange trials before the storage scan. VRX skips selection altogether. | Every path emits `[1][2][3]` with the original read and command identities. |

**Where cuts differ.** Both [mixed Work cases](../../vendor/vrx/tests/work/large.c)
have a crossing edge 2 → 6. With event 4 owning both gaps, `123 | 4 | 567`
allows two free triples. Grouping wins with `[13][2][4][6][57]` against
exchange's `[2][13][4][5][6][7]`. Cull 4 and let 5 own a break before
it. From `123 | 567`, grouping still saves one with `[13][2][5][6][7]`.
Exchanging 5 and 6 on the original saves two with `[1][2][36][57]`.
The break remains before 5. The selector installs zero grouped ranks on
that loss. Repeat both controls with a distinct imported cell per step.
Each last use must be the winning read instant, including when the last
trial lost.

In VRX, `1 | 234` with classes A | B A B becomes `[1][3][24]`. The
marked B moves but the cut after position one stays. Joining 1 and 3
would violate it. The [phase checks](../../vendor/vrx/tests/exchange/packets.c)
also fail the first merge allocation and a single-interval exchange
budget. Both failures retain the original entries and prior accounting.
Multi-interval emission still fails a one-byte-short cumulative budget.

## Work and storage

Step and slice counts start after the first safe Work order or production
packet sort. The public Work allocation probe covers the whole compile.
The [original controls](work-selection.md#selection-comparison) and
[native costs](../work-equivalence.md#native-costs-and-limits) give the
inputs and bounds. Positive requested heap bytes exclude allocator
metadata, stack, zero-byte calls and caller inputs.

| Matched input, both revisions | Work before → after | Requests and peak scratch |
|---|---|---|
| Public Work, 10,000 unit events | 9,999 batches and 200,010,000 step visits both times. Rank writes for exchange fall from 39,998 to two. | Five positive requests, 880,000 B temporary, 639,976 B returned, 1,519,976 B peak total. |
| Private Work, same input | Selected 6,667 batches, 50,000 linear visits, 73,379 merge comparisons, 140,000 copies and 10,000 committed ranks both times. Grouping alone takes 60,000 visits. The unchanged-order control increases from 20,000 to 30,000 visits because finalization always restores lifetimes. | Grouping and selection each add one request of 160,000 B, giving 1,040,000 B peak scratch. The unchanged-order control adds none. |
| Production VRX, free A B A / A B C A | 3 / 4 slice visits and draws. | Existing two input spans total 32 B per packet. No scheduling allocation. Each small phase uses one 160 B output allocation. |
| Private VRX, same inputs | Exchange still takes 12 / 20 visits including emission. Entry writes fall from 10 / 12 to 2 / 0. Selection still takes 12 / 16 linear visits plus 6 / 8 merge copies and emits 2 / 3 draws. | Same output allocation. Exchange adds no heap. Selection adds one 96 / 128 B request. Two separate free triples need two requests with a 96 B peak. |

[Position mapping](../../vendor/vrx/src/work/scheduling/order.h) adds index tests on
trial reads. Exchange still rescans each legal order and can be quadratic
on unit inputs. Work must also recheck co-located sources. Certified unit
grouping remains O(n log n). The mixed Work path may pay for both searches.
A merge of length m at offset i needs two m-entry runs starting at i.
They fit in the remaining 2n − i slots and leave earlier winners intact.
Assembling unchanged gaps and moving second-run results into the first
half costs at most n extra rank stores. A whole-order merge lends either
run directly. Release the block before allocating output. No extra
operation array, packet expansion, per-trial allocation or production
dispatch was introduced.

## Source and linked size

[Raw counts](../data/vrx-22/checks.txt) on Ryzen 7 7800X3D, x86-64
Linux 7.3.0-27. Source totals count all files under each VRX directory
as in [21](../data/vrx-21/native.txt), including test scripts and patches.
Subsets overlap. The Work link script also reports C and header counts
alone. Public headers and the measurement script are outside the totals.

| Area | Lines / bytes before → after | GCC 15.3 executable .text B | Clang 19.1.7 executable .text B |
|---|---:|---:|---:|
| Production src | 13,382 / 511,329 → 13,386 / 511,679 | | |
| Work production and standalone consumer | 1,067 / 34,402 → 1,071 / 34,752 | 14,032 → 14,022 | 14,589 → 14,122 |
| All tests | 25,700 / 1,069,604 → 25,837 / 1,074,875 | | |
| Work tests and comparison | 4,881 / 166,379 → 4,942 / 168,494 | 86,736 → 87,808 | 118,759 → 119,191 |
| Native exchange and selection tests | 442 / 15,747 → 518 / 18,903 | | |

| GCC headless executable .text B | Production batcher | Exchange | Selection |
|---|---:|---:|---:|
| SDL | 193,582 unchanged | 194,126 → 194,462 | 195,902 → 195,822 |
| Vulkan | 219,118 unchanged | 219,662 → 219,998 | 221,438 → 221,358 |

GCC stack estimates in bytes per frame also changed. Public
`work_compile` grew 288 → 320 and `work_exchange` fell 112 → 96.
The test comparison grew 544 → 608. Native `vrx_batch_phase` stayed
208 in production and 352 for selection, and grew 224 → 272 for
exchange. The separate scan grew 112 → 128. These are individual frame
estimates. No elapsed time or GPU performance follows from them.

## Verification and reproduction

[Checks](../data/vrx-22/checks.txt) compared 19,441 public calls on
identical current inputs, including two new lifetime controls. Plans,
diagnostics, read sources, intervals and allocation reports matched.
[Independent replay](../../vendor/vrx/tests/work/replay.c) checked
outputs and ordered effects. The [C11 report](../data/vrx-21/work.log)
matched exactly, including all 4,866 original rejections, 16 plan faults
per policy and the 604 gains with no losses on free words. Both consumer
links exclude research code and counters, including inlined sources.

The [SDL](../data/vrx-21/native-equivalence.log.gz) and
[Vulkan](../data/vrx-21/native-vulkan.log.gz) reports match except for
private code size and stack lines. Each main build checked 384 streams,
88 expected rejections and the same injected faults. Selection retained
the 36 draw and 45 T2 buffer-bind savings. The command checks use test
devices and independent decoders. No device execution or FPS runs.

Use `e7ac1bd` for these results with its own fixtures and runners.
Run from the root with Bash, GNU binutils, SDL 3.5.0 and Vulkan 1.4.357
headers for integration. Standalone C11 checks need no rendering SDK.
Use the [sanitizer command](work-selection.md#isolation-and-reproduction)
with leak detection outside process tracing. Work links use C11
`-O2 -g`, headless links GNU C11 `-O2`, without LTO.

```bash
set -eo pipefail
out=$(mktemp -d)
for cc in gcc clang-19; do
    for target in run isolate; do
        CC="$cc" sh "vendor/vrx/tests/work/$target.sh" > "$out/$cc-$target.log"
        cmp docs/data/vrx-21/work.log "$out/$cc-$target.log"
    done
done
bake rebuild vendor/vrx
sh vendor/vrx/tests/archive.sh > "$out/archive.log"
cmp docs/data/vrx-21/work.log "$out/archive.log"
bash benchmarks/vrx/cpu/selection.sh "$out/links" 7f46578
for name in equivalence vulkan; do
    flag=--equivalence
    if [[ $name == vulkan ]]; then flag=--vulkan-commands; fi
    bash vendor/vrx/tests/run.sh "$flag" > "$out/$name.log"
    gzip -dc "docs/data/vrx-21/native-$name.log.gz" > "$out/$name.21"
    skip='^(stack |(exchange|select) linked \.text )'
    diff <(grep -vE "$skip" "$out/$name.21") <(grep -vE "$skip" "$out/$name.log")
done
```

For source counts use the [21 recipe](../data/vrx-21/native.txt) with
`7f46578` as the control. For Work stack reports compile
`src/work/{compile,batch,storage}.c` and `tests/work/policies.c` individually
from each VRX tree with the [link flags](../../benchmarks/vrx/cpu/selection.sh)
and `-fstack-usage -c`. Use `e7ac1bd` for this subsection's candidate.
Both sides still maintained a separate comparator and patched the batcher.
[Share equivalent decisions](native-batches.md) supersedes those dependencies.
