# 6K.3 Native Vulkan execution

Verified 2026-12-19 against `8df321c` plus this change. [API](../../vendor/vrx/README.md#native-vulkan) · [Target lifecycle](../architecture.md#native-vulkan-target-lifecycle) · [Run files](../data/vrx-6k3/)

## Output and lifetime checks

The [shared image test](../../vendor/vrx/tests/ids.c) recorded six frames per backend and mode. Three readbacks per run covered the first frame and two reused slots after reversing material registrations. All 12 RGBA8 images matched the first SDL reference image byte for byte. Six known centers and the background also matched expected colors. The [vertex shader](../../vendor/vrx/tests/ids.vert) checks raw IDs at non-stride-aligned vertex offsets, both index sizes, the matrix selection, zero record words and logical IDs. On alternating frames two batchable input draws select their columns by sequence. Reference emitted five draws and optimized emitted four. Both emitted four on the other frames.

An empty discard pass preceded clear/store and load/store passes. The second drawing pass changed just the second sampler pair while retaining its model matrix. The [fragment shader](../../vendor/vrx/tests/ids.frag) exposes both bindings. The same test cancels an active frame, rejects its expired encoder, recompiles sealed input, releases pinned handles and checks stale identities. It submits several frames between readbacks. No readback timing enters the benchmark.

The [lifetime test](../../vendor/vrx/tests/vulkan.c) used real devices, offscreen and window targets, driver commands and fences. GNU link wrappers inject individual failures and count destruction, swapchains and present calls. The [suite log](../data/vrx-6k3/tests.log) includes the portable and nine SDL suites.

| Case | Verified outcome |
|---|---|
| Explicit borrowed device, image, pipeline and vertex buffer | Both modes submitted. Failed stride, sampler count, draw kind and stale plan checks kept the mapping for retry. The owner could re-import the buffer after borrower teardown. |
| Acquisition failure and out-of-date skip | The first released its pins without rotating. The second released pins and fenced an empty submission. |
| Failed presentation after queue submission | Pipeline destruction waited for the original slot, including a failed fence wait and retry. A subsequent real window resize replaced the swapchain. |
| Partial slot creation, setup wait failure and failed queue submissions | Incomplete setup unwound. Unconfirmed submissions blocked reuse. Failed finalization retained ownership. An abandoned acquire was consumed once across teardown retries. |

The backend retains the [6K.2 stream](contracts.md#private-t2-decisions). Vulkan uses a dynamic uniform for each emitted push and a per-submission material set for each selected nonempty material. Descriptor memory scales with the highest selected sampler-bearing table index. A frame fence protects each slot. Recreation drains the queue and can stall other work. No comparative replay or upload-placement result follows from these checks.

## Reproduction and limits

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0, SDL 3.5.0, Vulkan loader and Khronos validation 1.4.357, RTX 5080 with driver 620.73.04, Wayland desktop. No fixed clocks or thread pinning. Run from the repository root with fresh output paths. The test runner builds the shaders with glslc and enables synchronization validation on the GPU tests. Keep validation separate from the timed smoke command.

```sh
bake rebuild
bake rebuild -r
bake rebuild benchmarks/flecs
bash vendor/vrx/tests/run.sh --gpu
for app in triangle flecs_instancing; do
    bake rebuild examples/$app
    bake run examples/$app -- --frames 12
    VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_VALIDATE_SYNC=1 \
        bake run examples/$app -- --vulkan --frames 12
done
bash benchmarks/run.sh --gpu
```

[Triangle on SDL](../data/vrx-6k3/triangle-sdl.log), [triangle on Vulkan](../data/vrx-6k3/triangle-vulkan.log), [Flecs on SDL](../data/vrx-6k3/flecs_instancing-sdl.log) and [Flecs on Vulkan](../data/vrx-6k3/flecs_instancing-vulkan.log) exited successfully. No validation errors were reported. The [before](../data/vrx-6k3/before.log) and [after](../data/vrx-6k3/demo.log) SDL smoke tests matched 480,000 pixels across modes. Both had a 9.12 µs median over 12 GPU timestamps including copies and rendering, excluding CPU preparation and presentation waits. These short series establish execution only.

The [additional driver runs](../data/vrx-6k3/drivers.log) built the two GPU tests with GCC `-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer`, leak detection disabled. Select one driver with `VK_DRIVER_FILES=/usr/share/vulkan/icd.d/{driver}_icd.json`, replacing `{driver}` with `nvidia`, `lvp` or `radeon`. NVIDIA and llvmpipe passed both tests. Forced integrated RADV 26.2.4 passed the offscreen comparisons. [Window presentation failed](../data/vrx-6k3/radv.log) on this NVIDIA desktop. Wayland rejected the supplied DMA buffers and closed the connection. With `SDL_VIDEO_DRIVER=x11`, both backends failed swapchain creation. This leaves presentation from the secondary GPU unverified. Retest on a Radeon-driven display. No implicit device switch was added.

Formatting, shell syntax, compiler warnings as errors, installed header and example checks with Clang 19, benchmark caller syntax, strict mypy 2.5.0 by benchmark directory, six Python tests, SPIR-V validation, Doxygen and ten Mermaid renders passed.

## CPU controls

The standard [measurement boundary](../benchmarks.md#sources-and-measurement-boundaries) covers begin through compilation with SDL doubles, excluding replay and submission. For each revision run `bash benchmarks/run.sh` with GCC `-O2`. One warm-up precedes five trials per row, 101 for pairs. The harness keeps the median CPU trial with its own stage times.

All 32 [before](../data/vrx-6k3/before.csv), [after](../data/vrx-6k3/after.csv) and [6K.2](../data/vrx-6k2/after.csv) rows agreed on input, draw, batch, instance, binding, upload and copy counts and on useful, transferred, peak, T1 and T2 bytes. Median row CPU change was 0.0% against before and +1.5% against 6K.2. All 22 shared [M1](../data/vrx-baseline.csv) rows preserved inputs, draws, instances and useful bytes. Nonempty transfers were one third the M1 volume. Optimized 100k unique took 7.35 / 4.13 / 4.15 ms for M1 / 6K.2 / 6K.3. Optimized empty took 160 / 511 / 611 ns. M1 omitted backend begin and later ownership and validation work.

Optimized 8,192-write uploads rose from 49 to 147 µs in the first pair. Recording rose from 37 to 135 µs while compilation stayed near 12 µs. Repeating the same standard binaries in [old](../data/vrx-6k3/old-1.csv), [new](../data/vrx-6k3/new-1.csv), [new](../data/vrx-6k3/new-2.csv), [old](../data/vrx-6k3/old-2.csv) order gave 49.3 / 50.9 / 48.5 / 48.7 µs. Fragmented optimized uploads gave 113.6 / 95.7 / 91.2 / 91.6 µs. No row regressed by more than 5% in both repeat pairs. The initial increase did not reproduce. These trials cannot establish tail behavior or a backend ranking.
