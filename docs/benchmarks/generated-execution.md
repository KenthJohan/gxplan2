# 10.3 Verify execution

[Benchmark index](../benchmarks.md) · [Device support](generated.md) ·
[Matched controls](generated-state.md) · [Reproduction](../../benchmarks/vrx/gpu/generated/README.md#execution-capture-and-replay) ·
[Raw evidence](../data/vrx-10/execution/)

**Generated execution passed all 84 image checks on two physical GPUs.**
Each of 12 whole-group reversals changed exactly 36 shared pixels while
preserving all 24 individual identities. The [recorder](../../benchmarks/vrx/gpu/generated/verify.c)
issued no ordinary draw. The [original pairs](generated-state.md#observable-selections)
ran in a separate process and reproduced both archives byte for byte,
including the 96 matches and 64 detected selection swaps.

Verified 2026-12-31 on `work-model` starting at `269bb02`. Both VRX paths
and the work compiler retain the `cc82332` implementation. This is a
bounded direct Vulkan experiment with no timing, warm-ups, production
adoption or scheduling policy comparison.

## Independent counts

Each sequence points to three tightly packed 20-byte indexed draws of
two instances each. The [producer](../../benchmarks/vrx/gpu/generated/bounded.comp)
writes a GPU sequence count and four independent draw counts into
separate fields. Only the bounded sequence word is addressed by
`sequenceCountAddress`. Each final token carries its own bounded draw
count. The GPU also writes a separate overflow bit for each of the five
requests. Maxima stay at four and three, including on empty updates.
Excess requests never become submitted counts. Every unused command
points to live geometry and valid records. An extra fetch that executes a
draw would leave a distinct diagonal pixel. The [VRX zero-tail contract](../../vendor/vrx/README.md#compatible-indexed-runs)
and the [10.2 partition](generated-state.md#matched-groups) remain intact.

Each serial below runs once per layout and preprocessing mode. Serial numbers
start at one. Odd and even serials use separate slots. Within serials 1–8
each slot keeps its own IDs, geometry, pipeline selections and addresses
fixed. This isolates sequence count in one slot and draw counts in the
other. Both transition directly from full to empty on the same storage.

| Serial | Requested sequences | Requested draws per group | Executed draws | Overflow |
|---|---:|---|---:|---|
| 1, 2 | 4 | 3, 3, 3, 3 | 12 | None |
| 3 | 0 | 3, 3, 3, 3 | 0 | None |
| 4 | 4 | 0, 0, 0, 0 | 0 | None |
| 5 | 5 | 3, 3, 3, 3 | 12 | Sequence |
| 6 | 4 | 4, 4, 4, 4 | 12 | All four draw counts |
| 7 | 2 | 3, 3, 3, 3 | 6 | None |
| 8 | 4 | 0, 1, 2, 4 | 6 | Group 3 |
| 9 | 3 | 1, 0, 3, 2 | 4 | None |
| 10 | UINT32_MAX | UINT32_MAX, 1, 0, 3 | 7 | Sequence and group 0 |
| 11, 12 | 4 | 3, 3, 3, 3 | 12 | None |
| 13, 14 | 4 | 3, 3, 3, 3 with groups 1 and 2 exchanged | 12 | None |

The [checker](../../benchmarks/vrx/gpu/generated/audit.py) starts from its
own request matrix and the declared scene. It reconstructs the complete
geometry, packed argument ranges, first indices, instance offsets,
records, generated token words, counts, flags and images. Absolute GPU
addresses come from the allocation log. It checks alignment, spans,
allowed memory types and non-overlap, then derives each relative binding.
Neither a generated count nor an observed token determines expected pixels.

## Ordered effects

The [vertex shader](../../benchmarks/vrx/gpu/generated/order.vert) reads a
logical ID at uniform base four plus `InstanceIndex`. Its tag encodes
the fetched mesh and vertex bank in an exactly representable fraction.
A cyclic index permutation identifies the index bank through the
provoking vertex. The [fragment shader](../../benchmarks/vrx/gpu/generated/order.frag)
adds the specialized pipeline bit. The RGBA8 bytes are logical ID,
`InstanceIndex`, provoking `VertexIndex` and the packed mesh, vertex
bank, local `DrawIndex` and pipeline. Serials 9–12 change the scene
in each slot. Local draw indices restart at zero within each counted token in
this fixture. The VRX run contract continues to use records for IDs.

For each instance i, write the diagonal pixel (i, i) and all pairs
(x, y) with 0 ≤ x < y < 24 for which i is x or y. An opaque store
makes the later instance win. The checker resolves the last writer
independently for each pair and checks all 1,024 pixels including the
clear region. With all instances present, 276 comparisons expose the
complete relative order.

Serials 13 and 14 exchange groups 1 and 2 as whole records, including
their argument addresses. Compare each to the preceding use of its own
slot, serial 11 or 12. The two groups each have six instances. Only the
6 × 6 overlaps between them change. The [negative test](../../benchmarks/vrx/gpu/generated/test_audit.py)
also substitutes the reversed image alone under the original valid
commands. The normal image check rejects it with all diagonals intact.
This observation covers relative order of distinct instances. Repeated
identical opaque stores can still be invisible. Check multiplicities
and command ranges separately.

## Preprocessing and retirement

The [dependency rules](../research.md#gpu-generated-work) apply even
when counts are zero. Publish compute writes to preprocessing reads,
indirect fetch and vertex shader reads. For explicit preprocessing,
snapshot the actual rendering command buffer after binding its initial
state. Use the same execution information, input bytes and descriptors
and make preprocessing writes visible to draw-indirect reads. The
implicit layout leaves that step to the driver. Copy the stored image
after color writes and publish compute and transfer writes to the host.
The audit checks recorded barrier masks in both modes.

The first two preparations use distinct scene data and scratch ranges.
Both preparation fences complete while both render submissions are
held on a timeline semaphore. In the explicit case two preprocessed
results are live at once. Release the first, wait for its execution
fence and check the second still pending. Inspect and reuse the first
slot before releasing the second. Serials 3–14 submit preparation and
execution together without gates or intervening host waits. Each slot
is used seven times with fresh generation after its previous execution
fence, including transitions that change only counts or only order.
The 72 reuses used one queue per device. This establishes ownership through the
last user. It makes no claim about parallel GPU execution or throughput.

| Device and generated bindings | Modes | Images | Reversals | Scratch per slot, B | Fenced reuses |
|---|---:|---:|---:|---:|---:|
| [RTX 5080](../data/vrx-10/execution/nvidia.log), geometry | 2 | 28 | 4 | 33,024 | 24 |
| RTX 5080, pipeline and geometry | 2 | 28 | 4 | 303,360 | 24 |
| [RADV Raphael](../data/vrx-10/execution/radeon.log), geometry | 2 | 28 | 4 | 1,024 | 24 |

Query the exact layout, bound pipeline or set and capacities before
allocation. Both modes returned 256-byte alignment. The product of
the maxima is 12. The same host guard accepts 4,095 × 4,097 (2²⁴ − 1)
and rejects 4,096², a 65,536² wrap case, zero capacities and excess
sequences before any invalid Vulkan call. The [maximum layout](generated.md#what-the-drivers-accepted)
query on RTX returned 5,033,165,056 bytes for 4,194,303 single-draw
sequences. The live allocation arithmetic retained 5,033,165,311 bytes
including worst-case alignment padding and rejected 64-bit overflow.
That maximum was queried only. No multi-GiB allocation or execution.

## Verification and limits

The [build](../data/vrx-10/execution/checks/build.log) used Linux x86-64,
Ryzen 7 7800X3D, GCC 15.3.0 C11 with `-O2 -Wall -Wextra -Werror`,
shaderc 2026.3, Vulkan headers and validation 1.4.357, NVIDIA 620.85.02
and Mesa RADV 26.2.4. [Input hashes](../data/vrx-10/execution/checks/inputs.sha256)
identify the local sources. The [statuses](../data/vrx-10/execution/checks/status.txt)
and [replay](../data/vrx-10/execution/checks/replay.log) include the
three original support profiles, both control runs and both generated-only
runs with synchronization validation and [empty stderr](../data/vrx-10/execution/checks/validation.log).
The [RTX](../data/vrx-10/execution/nvidia.bin.xz) and
[RADV](../data/vrx-10/execution/radeon.bin.xz) captures restored exactly.
See [digests](../data/vrx-10/execution/checks/devices.log) and
[archive, type and mutation checks](../data/vrx-10/execution/checks/verification.log).
The installed mypy launcher lacked its package. The project’s existing
mypy 2.5.0 environment passed after annotating the image list.

Three [preliminary runs](../data/vrx-10/execution/checks/preliminary/)
are excluded. The first exposed [transfer hazards](../data/vrx-10/execution/checks/preliminary/transfer/)
on both drivers. Its captures are partial. The RTX process timed out
during exit with a gate still held. The recorder now orders the transition
after the prior image read and the new writes after the prior transfer
and shader work. It releases gates before returning validation failure.
The [second run](../data/vrx-10/execution/checks/preliminary/counts/radeon.log)
passed validation yet RADV produced four zeros for serial 8 where RTX
returned 0, 1, 2, 3. The shader indexed a push-constant array per lane,
violating the [uniform indexing requirement](../research.md#gpu-generated-work).
This invalidated the second run on both devices. That capture has 12
executions per plan with requests in the console log instead of the
28-byte binary request section. Moving requests to slot-owned storage
corrected the mismatch. The third pilot passed with matching initial
slot contents. The final run distinguishes those contents and varies
pipeline independently of vertex bank. Only the final captures use the
matrix and trace checked by the current audit.

**Implication for the next cost study.** Equal full and overflow images
hide different flags. Zero sequences and four empty tokens also clear
the same image. Require an untimed check of per-group counts, tails,
overflow and order on each candidate before timing. Use the matched
10.2 partition for the state-selection question. Keep altered sequence
counts and skipped groups separate until equal physical work is shown.
This costs a separate audit but keeps the overlap shader, readbacks and
host gates out of measurements. No cost comparison ran here.

The [desktop preflight](../data/vrx-10/execution/checks/desktop.log)
found DP-2 and HDMI-A-2 enabled on RTX at 01:00.0. GNOME Shell reached
22% SM utilization in the initial interactive check. The saved preflight
and [second sample](../data/vrx-10/execution/checks/clients.log) had
missing readings. The [post-run sample](../data/vrx-10/execution/checks/after.log)
again recorded active desktop work. No settings changed. This cannot
explain the [alternating gaps](admission.md#private-display-control).
All four unresolved margins and the policy prerequisite remain open.
