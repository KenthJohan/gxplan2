# 10.1 Check device support

[GPU-generated commands](../../TODO.md#gpu-generated-commands) ·
[Probe and reproduction](../../benchmarks/vrx/gpu/generated/README.md) ·
[Raw logs](../data/vrx-10/support/) · [Benchmark index](../benchmarks.md)

**Both physical GPUs accepted indexed layouts with generated vertex
and index bindings. Only the RTX 5080 qualified for graphics pipeline
selection.** The RADV driver exposes vertex and fragment command stages
but restricts pipeline and shader object binding to compute. Keep its
fixed-pipeline case. These are device and object creation results.
The [10.2 execution controls](generated-state.md) subsequently checked
state selection and image equivalence. Performance remains untested.

## Devices and enablement

Verified 2026-12-31 on `work-model` starting at `a73a5cf`. The
[desktop check](../data/vrx-10/support/checks/desktop.log) found both
DP-2 and HDMI-A-2 enabled on PCI 01:00.0, the RTX, and no active Radeon
connector. In five one-second process samples a graphics client reached
20% SM utilization before the probe. Missing samples cannot establish
idleness. This rules out an isolated [9A.3 repeat](admission.md#roadmap-decision)
and cannot attribute any earlier gap. No desktop settings changed.

The [build](../data/vrx-10/support/checks/build.log) used Linux x86-64,
Ryzen 7 7800X3D, GCC 15.3.0, C11, `-O2 -Wall -Wextra -Werror`,
shaderc 2026.3 and Vulkan headers and validation 1.4.357. The renderer,
work compiler and two input shaders match `cc82332`. The
[previous inventory](integrated-9-review.md#hardware-inventory-for-follow-up)
queried physical devices. Here each row has a fresh filtered inventory
and a separate headless process that actually created a logical device.

| Inventory | Driver | Device API | Validated layouts, fixed pipeline / pipeline selection |
|---|---|---|---|
| [RTX 5080](../data/vrx-10/support/checks/nvidia-info.log) | NVIDIA 620.85.02 | 1.4.357 | [6 / 6](../data/vrx-10/support/nvidia.log) |
| [Radeon Raphael](../data/vrx-10/support/checks/radeon-info.log) | RADV Mesa 26.2.4 | 1.4.354 | [6 / unsupported](../data/vrx-10/support/radeon.log) |
| [llvmpipe, software](../data/vrx-10/support/checks/lvp-info.log) | Mesa 26.2.4, LLVM 22.1.8 | 1.4.354 | [6 / 6](../data/vrx-10/support/lvp.log) |

The [probe](../../benchmarks/vrx/gpu/generated/support.c) requested
Vulkan 1.3 and graphics and compute on queue family 0. Successful
`vkCreateDevice` calls used a separate feature chain enabling
`VK_EXT_device_generated_commands` revision 1 and
`deviceGeneratedCommands`, `VK_KHR_maintenance5` and `maintenance5`,
buffer device address and dynamic rendering. All enabled multi-draw,
indirect first instance and ordinary indirect count. The probe resolved
the layout, pipeline set, memory, preprocess, execution and indexed
count entry points. All advertised `dynamicGeneratedPipelineLayout`.
It stayed disabled because the probe supplied an explicit layout. That
feature does not grant pipeline selection. Shader objects stayed disabled.
The [VRX device contract](../../vendor/vrx/README.md#native-vulkan)
remains unchanged.

## Stage and capacity limits

| Reported property | RTX | RADV | llvmpipe |
|---|---:|---:|---:|
| Command stages | `0xff` | `0x3fff` | `0x7fffffff` |
| Pipeline binding stages | `0xff` | `0x20` | `0x7fffffff` |
| Shader object binding stages | `0xff` | `0x20` | `0x7fffffff` |
| Index input modes | Vulkan, DXGI | Vulkan, DXGI | Vulkan, DXGI |
| Tokens per layout | 32 | 128 | 16 |
| Token offset, B | 4,294,967,295 | 2,047 | 2,047 |
| Indirect stride, B | 4,294,967,295 | 2,048 | 2,048 |
| Sequences | 4,194,303 | 1,048,576 | 1,048,576 |
| Pipelines per set | 16,384 | 4,096 | 4,096 |
| Shader objects per set | 16,384 | 4,096 | 4,096 |
| Ordinary indirect draws | 4,294,967,295 | 4,294,967,295 | 4,294,967,295 |
| Generated multi-draw count tokens | Yes | Yes | Yes |

The run shaders require vertex and fragment together (`0x11`). The
RTX mask includes those stages, both tessellation stages, geometry,
compute, task and mesh. RADV's command mask adds the ray tracing stages.
Its binding masks contain only compute (`0x20`). We skipped graphics
execution set creation on RADV. Its 4,096
pipeline limit cannot qualify a single graphics pipeline. No other
shader stages were exercised.

## What the drivers accepted

Use the [9.5 run shaders](../../benchmarks/vrx/gpu/driven/visibility.sh)
with one vertex binding, RGBA8 UNORM and an explicit three-set layout.
The fixed path supplied a pipeline in the memory query and no execution
set. For dynamic selection we created two indirectly bindable pipeline handles
with identical shaders and state. The first occupied slot zero. We wrote
the other to slot 16,383 on RTX and 4,095 on llvmpipe. This checks set
capacity and indexing with two populated entries. It says nothing about
populating every slot or switching between them during a draw.

Each row has two final actions. Both use the same offsets. Generated
geometry rows were created once per index input mode. Vulkan and DXGI
describe different index format encodings in the same 16-byte record.

| Ordered tokens through final action | Offsets, B | Indexed stride, B | Indexed count stride, B |
|---|---|---:|---:|
| Action only | 0 | 20 | 16 |
| Vertex, index, action | 0, 16, 32 | 52 | 48 |
| Pipeline, action | 0, 4 | 24 | 20 |
| Pipeline, vertex, index, action | 0, 4, 20, 36 | 56 | 52 |

For `DRAW_INDEXED` the final token holds one 20-byte argument.
We queried preprocessing requirements at the reported sequence maximum.
For `DRAW_INDEXED_COUNT` the 16-byte token points to a separate argument
array and supplies its stride and count. We queried one sequence with
up to 20,000 draws. The [Vulkan bounds](../research.md#gpu-generated-work)
require the product of the two maxima below 2²⁴ for count tokens.
At 20,000 draws per sequence that permits at most 838 sequences. A
device-supplied sequence count, a count within one token and the
[ordinary indirect count](../../vendor/vrx/README.md#compatible-indexed-runs)
are three different controls.

The [RTX memory query](../data/vrx-10/support/nvidia.log) for 4,194,303
sequences with pipeline, vertex, index and indexed draw returned
5,033,165,056 B. That exceeds a 32-bit byte count. Preserve
`VkDeviceSize` and query the actual capacity before allocation.
No scratch or command stream was allocated. The queries cover different
bounds and cannot estimate relative costs. Maximum token counts,
offsets and strides are reported limits. The table gives the tested
sizes.

## Controls for isolating state changes

The [native pipeline](../../vendor/vrx/src/rendering/backend/vulkan/renderer.c)
uses a dynamic uniform for the record base and makes only viewport
and scissor dynamic. The [direct control](../../benchmarks/vrx/gpu/driven/direct_runs.h)
shares that graphics layout. An execution set
[excludes dynamic buffer descriptors](https://docs.vulkan.org/refpages/latest/refpages/source/VkIndirectExecutionSetPipelineInfoEXT.html)
and a vertex token [requires dynamic binding stride](https://docs.vulkan.org/refpages/latest/refpages/source/VkGeneratedCommandsInfoEXT.html)
for these pipelines. Reusing the production setup would invalidate the
test. Changing only the generated side would mix binding costs into the
result.

Use the same fixed-offset uniform descriptor and dynamic vertex stride
on both sides of any affected direct Vulkan pair. Keep the existing
shaders and match effective bases. Restrict pipeline changes to
[compatible members](https://docs.vulkan.org/refpages/latest/refpages/source/vkUpdateIndirectExecutionSetPipelineEXT.html)
with matching stages, state and fragment output interfaces. Keep the
unchanged renderer as an external control. The resulting comparison
can isolate selection, but transferring it to VRX would require a
separate check of the binding change. Revisit RADV selection only if
a driver exposes both binding stages and accepts the corresponding
set and layouts.

## Verification

The [exit statuses](../data/vrx-10/support/checks/status.txt) and
[checks](../data/vrx-10/support/checks/verification.log) cover all
three devices. The [offline replay](../../benchmarks/vrx/gpu/generated/README.md#replay-without-vulkan)
checks 30 layouts, both execution sets and the RADV exclusion. It
rejected 11 altered logs. The [first strict type check](../data/vrx-10/support/checks/pre-types.log)
found one local name used for both an input encoding label and a
numeric mode. Renaming the label in the offline checker resolved it.
The verification log records the final checker hash. The capture code
and data are unchanged. No Vulkan validation warnings or errors.
No command submission, frames, warm-ups, timings or scheduling decisions.
Renderer integration and performance checks remain with the open parent.
