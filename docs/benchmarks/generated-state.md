# 10.2 Isolate state changes

[Benchmark index](../benchmarks.md) · [Device support](generated.md) ·
[Capture and replay](../../benchmarks/vrx/gpu/generated/README.md#capture-and-replay) ·
[Raw evidence](../data/vrx-10/state/)

**Both GPUs executed generated vertex and index changes within a view.
The RTX 5080 also executed graphics pipeline changes.** All 96 unmodified
pairs agreed with the independent scene reference. All 64 intentional
swaps changed exactly the predicted pixels. These are untimed direct
Vulkan submissions. VRX gained no new execution path.

Verified 2026-12-31 on `work-model` starting at `7b8d2d6`. The
[preflight](../data/vrx-10/state/checks/desktop.log) found DP-2 and HDMI-A-2
enabled on the RTX at 01:00.0. GNOME Shell used 9–16% of its SMs across
five one-second samples. The active desktop stayed in place. No new
[admission samples](admission.md#roadmap-decision) were collected. This
observation cannot explain the earlier alternating gaps.

## Matched groups

The [earlier controls](integrated-9.md#separating-occupancy-from-capacity)
changed pipeline handles between views. Each view already needed its own
call and identical shading could conceal a wrong handle. This experiment
holds the view fixed and makes the required state a function of the
**original candidate ID**. Preserve source order and the full input
partition. The CPU knows the state distribution before recording, with
no visibility readback. A call can span adjacent batches exactly while
the enabled bindings agree. All intervals fit an ordinary multi-draw.
That makes one call per maximal interval the minimum under these rules.

Use both [9.5 frusta](runs.md#workloads-and-attribution) at step 3.
Each uses a separate 256 × 256 RGBA8 render with 10,000 candidates,
1,248 visible instances and one covered pixel per visible ID. The low
and high frusta select coordinates 24–1,271 and 8,728–9,975 inclusive.
Scene 3 interleaves eight lanes by coordinate. Scenes 5 and 7 use the
source ID. Views have separate sequence bases 1 and 1,000,000.

| Scene | Meshes | Candidates per batch | Slots per view | Nonempty | Commands consumed per arm |
|---|---:|---:|---:|---:|---:|
| 3 mixed, fixed | 125 | 8 | 1,250 | 1,248 | 1,250 |
| 5 mixed, fixed | 125 | 8 | 1,250 | 156 | 1,250 |
| 7 unique, fixed | 10,000 | 1 | 10,000 | 1,248 | 10,000 |
| 7 unique, GPU counted | 10,000 | 1 | 10,000 | 1,248 | 1,248 |

Both arms read the same [run producer](../../vendor/vrx/tests/runs.comp)
outputs. It classifies in blocks of 128, sums preceding block totals and
scatters in order. A fixed call consumes even the empty slots. With one
counted interval both arms use the global compact prefix. Multiple
counted calls need known start offsets even though earlier groups can
emit nothing. A shared [partition dispatch](../../benchmarks/vrx/gpu/generated/groups.comp)
uses block totals to put each compact prefix at its interval's static
offset, zero its tail and write a separate count. Record ranks remain
global. The ordinary call reads this count directly. The
[sequence shader](../../benchmarks/vrx/gpu/generated/sequences.comp)
copies the count into a generated indexed count token pointing at the
same arguments. For fixed fetch it supplies the interval capacity.
Sequence count is fixed in both cases. No host step reads the results
between production and execution.

The [recorder](../../benchmarks/vrx/gpu/generated/execute.c) uses
`vkCmdDrawIndexedIndirect` or `vkCmdDrawIndexedIndirectCount` and
rebinds only changed state. The paired pass uses one
`vkCmdExecuteGeneratedCommandsEXT` with one ordered sequence per
identical group. Both use a fixed-offset uniform at record base four,
dynamic 8-byte vertex stride, identical packed geometry and the same
pipeline handles. Fixed pipelines use no execution set. Both RTX
members of each two-entry set share layout, stages, static and dynamic
state and fragment output interface. Slot zero is bound initially.
RADV's [compute-only binding mask](generated.md#stage-and-capacity-limits)
excludes the two pipeline cases.

| State variation | Groups | Max draws per group, mixed / unique | Token stride, B | RTX scratch, B | RADV scratch, B |
|---|---:|---:|---:|---:|---:|
| None | 1 | 1,250 / 10,000 | 16 | 12,544 | 768 |
| Pipeline every 256 IDs | 40 | 32 / 256 | 20 | 282,880 | Unsupported |
| Geometry every 512 IDs | 20 | 64 / 512 | 48 | 33,024 | 3,072 |
| Both periods | 40 | 32 / 256 | 52 | 303,360 | Unsupported |

The largest product is 10,240, below the [strict count bound](../research.md#gpu-generated-work)
of 2²⁴. The last interval uses its actual capacity. Each execution
queries its own layout, set or bound pipeline and maxima. Fresh scratch
uses the intersection of allowed memory types, 64-bit sizes and addresses,
and 256-byte alignment on both drivers. Compute writes are visible to
subsequent compute, vertex, indirect and preprocessing reads. Each
submission uses implicit preprocessing and drains before inspection.

## Observable selections

The ordinary pair uses the original [vertex](../../vendor/vrx/tests/visibility.vert)
and [fragment](../../vendor/vrx/tests/ids.frag) shaders. Separate diagnostic
pairs encode the object ID in red and green and three selection bits
in blue. The [fragment specialization](../../benchmarks/vrx/gpu/generated/selection.frag)
identifies the executing pipeline. The [vertex shader](../../benchmarks/vrx/gpu/generated/selection.vert)
observes a fractional y offset in the fetched vertex and the first
vertex of a cyclic index permutation. Each bank keeps the same mesh
packing, index width and coverage. Neither shader reads intended state
from the token buffer.

Swap one field between two live intervals within the generated view.
The low frustum uses the first boundary of the selected field, the
high frustum candidate 9,216. Counts and argument addresses stay fixed.
The [offline checker](../../benchmarks/vrx/gpu/generated/replay.py)
inverts the coordinate permutation, derives selections directly from
each candidate ID and compares **both complete images** to their own
expected bytes. It separately reconstructs maximal CPU groups, masks,
block totals, every slot, record prefixes, overflow flags, per-group
counts and all token words. Empty draws have no pixels. Their calls
and argument ranges are checked in the capture.

| Device | Ordinary pairs | Diagnostic pairs | Pipeline swaps | Vertex swaps | Index swaps | Pixels changed per swap |
|---|---:|---:|---:|---:|---:|---:|
| [RTX 5080](../data/vrx-10/state/nvidia.log), NVIDIA 620.85.02 | 32 | 32 | 16 | 16 | 16 | 62–1,000 |
| [Radeon Raphael](../data/vrx-10/state/radeon.log), RADV Mesa 26.2.4 | 16 | 16 | Unsupported | 8 | 8 | 126–1,000 |

## Verification and limits

The [build](../data/vrx-10/state/checks/build.log) used Linux x86-64,
Ryzen 7 7800X3D, GCC 15.3.0 with C11, `-O2 -Wall -Wextra -Werror`,
shaderc 2026.3 and Vulkan headers and validation 1.4.357. The
[source hashes](../data/vrx-10/state/checks/inputs.sha256) identify the
local additions. The renderer and work sources and headers and the three
original shaders match `cc82332`. The [existing renderer](../../vendor/vrx/README.md#native-vulkan)
remains a separate control. No warm-ups, timestamps, performance samples
or scheduling decisions. One submission per row with two offscreen passes.

The [statuses](../data/vrx-10/state/checks/status.txt) include object-only
rechecks on all three original profiles. Their logs matched byte for byte.
Both physical runs passed with synchronization validation enabled and
[empty stderr](../data/vrx-10/state/checks/validation.log).
The [RTX](../data/vrx-10/state/nvidia.bin.xz) and
[RADV](../data/vrx-10/state/radeon.bin.xz) captures restored byte for byte
against their originals. See [digests](../data/vrx-10/state/checks/devices.log),
[replay](../data/vrx-10/state/checks/replay.log) and
[negative checks](../data/vrx-10/state/checks/verification.log).
The initial link failed on the extension index bind. The recorder now
resolves it through the logical device. A subsequent build caught a name
collision between the group count buffer and the producer totals.
A preliminary run used a deprecated validation setting. The final capture used `VK_LAYER_VALIDATE_SYNC=1`.
Strict checking with mypy 2.5.0 passed after correcting the readback
types and test import. The tests reject changed bounds, argument and
image bytes, including the same wrong selection on both paths.

**Keep execution verification open.** Disjoint pixels detect wrong
selections but permit an exchange of two complete draws to leave the
image unchanged. Keep this fixture for attribution and add an ordered
overlap or effect with a whole-group reversal in
[Verify execution](../../TODO.md#verify-execution). The extra fixture
costs a separate check and can stay out of any timing workload.
An existing per-group observation that changed on reversal would
supply the same evidence. Empty, full and overflowing sequences,
preprocessing dependencies and scratch reuse in flight remain open.

The matched comparison fixes groups **within each pair**. Changing the
period changes group count and can change partition work. With counted
unique geometry the two frusta each touch only five of 40
pipeline groups and three of 20 geometry groups. A generator that
skips groups or changes compact offsets would change physical work.
Keep such a comparison separate from state selection. The controls
here establish correctness for these inputs only. They do not rank
strategies, model application knowledge of visibility, or establish
whether either binding change transfers profitably to VRX.
