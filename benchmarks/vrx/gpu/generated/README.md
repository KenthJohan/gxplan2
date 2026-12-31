# Check device support for generated commands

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
