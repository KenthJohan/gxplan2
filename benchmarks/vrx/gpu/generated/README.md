# Check device support for generated commands

For command submission see [10.2 Isolate state changes](#102-isolate-state-changes),
[10.3 Verify execution](#103-verify-execution) and
[10.4 Measure end-to-end costs](#104-measure-end-to-end-costs).

This headless Vulkan probe stops after layout creation, execution set
updates and preprocessing memory queries. It creates no command buffer,
submits no work and links neither VRX nor the work compiler. Run once
per driver with exactly one device visible. Keep software results separate.
Use Khronos validation throughout.

## What qualifies

* Query [features and limits](../../../../docs/research.md#gpu-generated-work)
  before requesting a fresh Vulkan 1.3 device. Require graphics and
  compute on one queue, dynamic rendering, buffer device address,
  maintenance5 for 64-bit flags and device-generated commands. Report
  supported and enabled bits separately, including the ordinary indirect
  controls. Use explicit pipeline layouts. Check device entry points.
* Use the [indexed run shaders](../driven/visibility.sh) and the same
  two storage buffers, base uniform and two samplers. Use a uniform with
  a fixed descriptor offset because execution sets exclude dynamic buffer
  descriptors. Enable dynamic vertex binding stride for vertex tokens.
  Both changes are local to the probe.
* Check the vertex and fragment bits together in the command mask. Only
  pipeline selection additionally requires both in the pipeline binding
  mask and room for two pipelines. Keep the shader object mask separate.
  Create two compatible, indirectly bindable pipelines and write the
  second to the last slot of a set sized to the reported pipeline limit.
  The fixed case uses an ordinary pipeline with no execution set.
* Cross each path with unchanged geometry or a vertex and index binding
  in each advertised input mode, then indexed draw or indexed count.
  Keep sequences ordered. Check token count, offsets, stride and sequence
  capacity before asking the driver. Skip unsupported combinations with
  the reason. A failed Vulkan call or validation error fails the check.
* For one draw per sequence query the maximum sequence count. For a count
  token query one sequence of up to 20,000 draws, subject to the separate
  product limit and count-token support. The [ordinary counted control](../../../../docs/benchmarks/strategy.md#selected-controls)
  has its own enablement. Neither query allocates the stream or proves
  execution, output, resource lifetime or speed.

## Reproduction

From the repository root use a C11 compiler, Vulkan headers with
`VK_EXT_device_generated_commands`, the loader, Khronos validation,
`glslc`, `vulkaninfo` and Python 3.10 or later. Each driver name below
selects one ICD on the [measurement host](../../../../docs/benchmarks/generated.md#devices-and-enablement).
To inspect another device, use its own manifest with the built binary.
Exit 77 indicates an unsupported device profile. Partial support appears
in the log even on a successful run. Inspect stderr for driver messages.

```bash
set -euo pipefail
s=benchmarks/vrx/gpu/generated
o=$(mktemp -d)
mkdir "$o/data" "$o/data/checks"
c="$o/data/checks"
bash -x "$s/build.sh" "$o/build" > "$c/build.log" 2>&1
echo "build $?" > "$c/status.txt"
(
    unset DISPLAY WAYLAND_DISPLAY
    for icd in nvidia radeon lvp; do
        export VK_DRIVER_FILES="/usr/share/vulkan/icd.d/${icd}_icd.json"
        {
            echo "$VK_DRIVER_FILES"
            vulkaninfo | sed -nE '/^[[:space:]]*(apiVersion |deviceName |driverName |driverInfo |driverID |deviceType |vendorID |deviceID |maxDrawIndirectCount |VK_EXT_device_generated_commands |VK_KHR_maintenance5 |VK_KHR_extended_flags |VK_EXT_shader_object |deviceGeneratedCommands |dynamicGeneratedPipelineLayout |bufferDeviceAddress |dynamicRendering |maintenance5 |multiDrawIndirect |drawIndirectFirstInstance |drawIndirectCount |shaderObject )/p; /^VkPhysicalDeviceDeviceGeneratedCommandsPropertiesEXT:/,/^$/p'
        } > "$c/$icd-info.log" 2>&1
        echo "$icd-info $?" >> "$c/status.txt"
        status=0
        "$o/build/support" > "$o/data/$icd.log" 2>> "$c/validation.log" || status=$?
        echo "$icd $status" >> "$c/status.txt"
        test "$status" = 0
    done
)
python3 -B "$s/check.py" "$o/data"
```

## Replay without Vulkan

The [checker](check.py) is specific to the three recorded profiles. It
matches device identities, features and limits to the filtered inventory,
checks the expected masks, reconstructs all legal combinations and checks
the recorded tokens, offsets, strides, set slots and query bounds.
For raw logs, mode 0 leaves geometry bound, 1 selects Vulkan and 2 DXGI.
Token numbers follow `VkIndirectCommandsTokenTypeEXT`. `bytes`, `alignment`
and `types` describe the returned preprocessing memory requirements.

```bash
python3 -B benchmarks/vrx/gpu/generated/check.py docs/data/vrx-10/support
```

## 10.2 Isolate state changes

The execution experiment is a separate, untimed direct Vulkan binary.
The original support executable still submits nothing. Neither uses VRX.
Keep `cc82332` as the external renderer control.

Use [run scenes](../../../../docs/benchmarks/runs.md#workloads-and-attribution)
3 and 5 (mixed) and 7 (unique), both view frusta at step 3. Check fixed
fetch on all three and GPU-counted fetch on sparse unique. Retain the
original classify and stable scatter shaders, preceding block sums, ordered
records, packed triangles, fixed base descriptor and dynamic vertex stride
on both consumers. Each view is inspected separately.

The source order is required. Pipeline changes every 256 candidates and
geometry every 512 when enabled. Compare constant state, each change alone
and their combination where graphics sets are legal. CPU grouping joins
every adjacent batch with the same enabled state. Never read visibility
back to record calls. Compare one indirect call per maximal interval with
one ordered generated sequence per identical interval. A group may end
with a short batch range. The final token references the same argument
array as the CPU call. Fixed fetch includes empty slots. Counted fetch
uses GPU-written counts and compact prefixes at known group offsets.
Check both maxima, the count product and actual scratch requirements
before using the stream. Use fresh scratch with implicit preprocessing.

Run ordinary shaders first. Separately identify the object, selected
pipeline, vertex bank and index bank from rendered pixels. Swap two
valid selections inside a view, one field at a time. Require the exact
affected pixels to change with the other fields intact. Derive expected
work and pixels directly from scene rules without parsing commands to
decide what the image should contain. No timing, policy or adoption claim.

### Capture and replay

Use the 10.1 dependencies plus `spirv-val`, XZ Utils and the Python
`lzma` module. [capture.sh](capture.sh) targets the archived Linux
profiles. It builds with GCC-compatible C11 and the loader, validates
the eight shader variants and checks the object-only probe against all
three original logs. Only the NVIDIA and Radeon ICDs execute draws.
Keep the pinned sources and device profiles for exact comparisons.
The desktop can remain active for these headless checks.

```bash
s=benchmarks/vrx/gpu/generated
out=$(mktemp -d)
bash "$s/capture.sh" "$out/run"
python3 -B "$s/replay.py" "$out/run/data"
```

[execute.sh](execute.sh) can also build just the execution binary into a
fresh directory. Select one physical ICD per process. Run
`VK_LAYER_VALIDATE_SYNC=1 build/execute fresh.bin` with that directory
in place of `build`. Capture stdout separately and require empty stderr.
The executable checks pair equality or a swap difference. Run the
[independent checker](replay.py) to verify exact results on both profiles.

For the saved [10.2 results](../../../../docs/benchmarks/generated-state.md)
use the following offline checks from the repository root.

```bash
s=benchmarks/vrx/gpu/generated
d=docs/data/vrx-10/state
python3 -B "$s/replay.py" "$d"
python3 -B "$s/test_replay.py" -v
```

### Reading the captures

One log row per submission after the device profile. Each pairs an
ordinary grouped pass with a generated pass on a freshly cleared image.
State bits 1 and 2 enable pipeline and geometry variation respectively.
Swap 0 is unchanged. Values 1, 2 and 3 swap the pipeline, vertex or
index selection on the generated side of a diagnostic pair.
`groups` and `draws` are maximum sequences and draws per sequence.
`commands` and `records` are the producer totals. `changed` counts
different RGBA pixels. Each little-endian binary concatenates these
sections in log order, without padding between sections.

| Section | Contents |
|---|---|
| CPU calls | Per group, four 64-bit addresses for arguments, optional count, vertex and index bindings, then 32-bit pipeline index and call capacity |
| Visibility | Four header words, 79 pairs of block totals, four words per candidate |
| Output | Two counts, every 20-byte argument slot, both overflow flags and the valid 16-byte record prefix |
| Counted multi-group only | One count per group, then 10,000 argument slots with zero tails per interval |
| Generated sequences | One row of `stride` bytes per group, using the [10.1 count layout](../../../../docs/benchmarks/generated.md#what-the-drivers-accepted) |
| Images | All 256 × 256 RGBA8 pixels for ordinary indirect, then generated commands |

Device addresses are specific to one submission. Use the logged bases
to recover relative bindings. The checker reconstructs groups from
adjacent source IDs and verifies even the intervals that shade no pixels.

## 10.3 Verify execution

Keep the 10.2 matrix and its reference intact. Use a separate headless
binary without an ordinary pass. Exercise generated vertex and index
bindings with a fixed pipeline on both physical devices. Also select
compatible pipelines on RTX. Use both ordered implicit and explicit
preprocessing. Submit positive maxima of four sequences and three
indexed draws per sequence. Compute writes the bounded sequence count,
four independent token counts, overflow flags and all commands. Give
every unused slot a valid, visible draw so excess execution is observable.
Keep the same allocations through full-to-empty transitions.

Each draw has two instances. Use a diagonal pixel for each identity and a
shared pixel for each pair. The later instance must win every overlap.
Exchange two complete live sequences, including their argument pointers.
Require the exact changed overlaps and identical diagonal observations.
Derive all expected bytes from the input scene independently of device
outputs. Retain the complete command buffers' input data and RGBA8 images.

Use storage for per-lane requests. Hold the first two executions on a
timeline semaphore after production and any explicit preprocessing.
Check both preparation fences complete while both execution fences remain
pending. Release one, inspect it after execution and reuse it with different
inputs while the other is still pending. Follow with ungated production
and execution in the same submission. Regenerate preprocessing contents
for every execution. Never use opaque scratch as readback.

### Execution capture and replay

Use the [10.2 prerequisites](#capture-and-replay) and a device with
shader draw parameters and timeline semaphores. The capture script
rebuilds the original controls and the separate [verification binary](verify.c).
It checks the three support profiles and runs the two physical ICDs
with synchronization validation. Keep the output directory fresh.
No timed work or display connection is required.

```bash
s=benchmarks/vrx/gpu/generated
out=$(mktemp -d)
bash "$s/capture.sh" "$out/run" --verify
python3 -B "$s/replay.py" "$out/run/data"
python3 -B "$s/audit.py" "$out/run/execution"
```

The script saves status, source hashes and validation output under
`run/data/checks`. For just the generated-only binary use
`bash "$s/verify.sh" "$out/build"` and run
`VK_LAYER_VALIDATE_SYNC=1 "$out/build/verify" "$out/fresh.bin"`
with one ICD selected as in [Reproduction](#reproduction).
Capture stdout separately. An empty validation log alone cannot prove
correctness. Use the independent [scene and trace audit](audit.py).
Replay the [saved evidence](../../../../docs/benchmarks/generated-execution.md)
and test both checkers without Vulkan from the repository root.

```bash
s=benchmarks/vrx/gpu/generated
python3 -B "$s/audit.py" docs/data/vrx-10/execution
python3 -B -m unittest discover -s "$s" -v
```

### Generated-only readbacks

Each little-endian file starts with the 16-byte base uniform and two
288-byte vertex banks followed by two 72-byte index banks. Each plan
has two slot descriptions and 14 executions. The log records the
addresses, actual barrier masks, serials and slot retirements. A peer
serial names an unretired slot. The two initial gates prove pending
execution directly. Later peer fences may already be signaled.

| Per retirement, in order | Bytes |
|---|---:|
| Requested sequence count, four requested draw counts, reversal flag, scene epoch | 28 |
| Bounded sequence count, sequence overflow, four draw counts and four draw overflow flags | 40 |
| Four ordered sequences, each with optional pipeline, vertex, index and indexed count | 4 × 48 or 4 × 52 |
| Twelve indexed argument records, including live unused tails | 240 |
| Four base words and 24 logical IDs | 112 |
| Complete 32 × 32 RGBA8 image | 4,096 |

## 10.4 Measure end-to-end costs

Use the two physical profiles and the [10.2 partition](#102-isolate-state-changes).
One case fixes device, scene, fetch, view and state. That gives 32 RTX cases
and 16 RADV cases. Exclude the 16 unsupported RADV graphics set cases.
Keep resident inputs, fixed group offsets, every empty group and the same
draw capacities. Build the CPU group list once from the known periods and
time its construction separately. Replay the list every frame. Regenerate
arguments, records and any group counts every frame on both arms. Only
generated execution writes tokens and explicitly preprocesses them, using
the rendering command buffer's state as in [10.3](#103-verify-execution).

Before timing, rerun the original controls and independently check each
new path with synchronization validation, ordinary and diagnostic shaders.
Check actual ordered calls or tokens, counts, tails, effects and images
against the scene. Require the separate overlap and lifetime tests.
Timing uses ordinary shaders, two fence-owned slots, one queue submit
per frame and no validation, image or buffer readback, diagnostic
overlap or host gate.

### Fixed collection and decision rule

Use **64 warm-ups, drain, then 1,024 completed frames per run**. Use
one continuous interval through the last execution fence including
recording, submission and waits. Pair request start with observation of
its own fence. That latency includes time spent submitting the peer.
Measure device stages on one frame in eight, alternating slots. Read
timestamps after the final drain. Record desktop and GPU clients during
the experiment. Keep observations with missing utilization marked unknown.

For each case use the following order once. G means grouped, D generated.
Two identical runs use the same path and settings. Do not retry noisy
cases or add pairs.

| Round | First pair | Second pair |
|---|---|---|
| 1 | GD | GG |
| 2 | DD | DG |
| 3 | GD | DD |
| 4 | GG | DG |

For each pair use the symmetric percent difference in completed FPS,
200 × (D − G) / (D + G) for matched runs. For controls use the absolute
difference of the two runs with the same normalization. Call a gain
or loss only if **all four** matched differences have that sign and each
absolute difference strictly exceeds the largest of the four controls
for that case. Missing controls, disagreement or overlap leave it open.
Keep results separate by view and fetch. A repeatable gain still needs
to justify storage, preprocessing and request tails before adoption.

### Cost capture and replay

Use the [10.3 prerequisites](#execution-capture-and-replay), Linux
`taskset`, `setsid`, `stdbuf`, `fuser`, NVIDIA SMI and gzip. The scripts
target the archived drivers, PCI devices, CPU set and DRM mapping. Keep
one fresh directory for both phases. The [first phase](costs.sh) compares
the original captures byte for byte, builds [cost.c](cost.c) with the
same shader headers and checks the new recordings with [costs.py](costs.py).
The [second phase](time.sh) rechecks inputs, executable hash, validation
status and the offline audit before reserving the timing directory.
It runs each device once. Keep the logs and exit status outside the data
tables. Do not run a second series to resolve an open case.

```bash
set -eu
s=benchmarks/vrx/gpu/generated
out=$(mktemp -d)
status=0
bash "$s/costs.sh" audit "$out/run" > "$out/audit.log" 2>&1 || status=$?
echo "$status" > "$out/audit.status"
test "$status" = 0
bash "$s/time.sh" "$out/run" > "$out/time.log" 2>&1 || status=$?
echo "$status" > "$out/time.status"
test "$status" = 0
```

For offline verification use the [saved series](../../../../docs/benchmarks/generated-costs.md).
The [reducer](results.py) checks schedule order, profile, slot retirement,
raw intervals and allocation deltas. It checks existing summaries against
a fresh reduction and creates missing ones.

```bash
s=benchmarks/vrx/gpu/generated
python3 -B -m unittest discover -s "$s" -v
python3 -B "$s/results.py" docs/data/vrx-10/costs
```

Each audit frame uses the [10.2 sections](#reading-the-captures) for
one path only. Grouped frames omit the generated stream. Generated frames
omit the CPU calls. Each ends with a single complete image. Frame 2
reuses frame 0's slot and frame 3 reuses frame 1's slot. The separate
[10.3 capture](#generated-only-readbacks) checks changing data and
order-sensitive effects.

The timing logs give case, path, process CPU and elapsed nanoseconds,
grouping time outside the frame loop, and two-slot allocation totals.
Scratch and token sizes are per slot. Each raw CSV row identifies its
run and zero-based frame. Host fields from `request` to `complete` are
monotonic nanoseconds relative to the first request. The last four fields
are raw device ticks or blank. Convert differences with `bits` and
`nsPerTick` from the device log. Subtract within a frame before taking
nearest-rank percentiles. The two middle stamps are adjacent on G.
D records explicit preprocessing and its dependency between them.
