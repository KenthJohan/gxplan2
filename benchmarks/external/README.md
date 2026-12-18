# External Vulkan comparison

Each process owns one device and one scene. Prepare the 6G grid or run the
6H Flecs update, extraction and projection before starting the renderer clock.
All renderers receive the same visible slots and 20-byte vertices, local
16-bit indices, 64-byte transforms and one 16-byte indirection per instance.
The shader observes only the matrix, vertex color and sampled material.

First use strict single-instance draws with three packed uploads. Then use
resident geometry and allow instancing and opaque grouping. Preserve UI
painter order. Compare full offscreen images against the strict VRX run.
Require native indexed draws, instances, copy regions and transfer bytes to
agree with the workload. Keep startup and readbacks outside warmed timing.
Use three frame slots, one renderer thread and no presentation. Measure
latency through device idle separately from continuous completion intervals.

## Reproduction

Run from the repository root on Linux x86-64 with GCC and G++, Python 3.10+,
Bake, SDL3, Vulkan and X11 development files. The loader must support
`VK_ADD_LAYER_PATH`. Use a timestamp-capable physical device and a display
for SDL. Use the same GPU for all runs. The following pins the source
revisions used for the [report](../../docs/benchmarks/external.md).
The bgfx API and shader format depend on the revision.

```sh
deps=$(mktemp -d)
fetch_revision() {
    git init -q "$deps/$1"
    git -C "$deps/$1" fetch --depth 1 "https://github.com/$2/$1.git" "$3"
    git -C "$deps/$1" checkout --detach FETCH_HEAD
}
fetch_revision bx bkaradzic 7aa5c5952b9224b3d4ab8724c7929a033abc53c7
fetch_revision bimg bkaradzic 8ac8ecf85671fb4923bf8e4ca53c1af38563298a
fetch_revision bgfx bkaradzic 480b30456b652d39d5bff0e2cdba07755f3bb910
fetch_revision flecs KenthJohan fa6554710d0ddf8b87282aadcad574202493f580
export BGFX_DIR="$deps/bgfx" FLECS_DIR="$deps/flecs"
make -C "$BGFX_DIR" .build/projects/gmake-linux-gcc
make -C "$BGFX_DIR/.build/projects/gmake-linux-gcc" -j10 config=release64 bgfx bx bimg
make -C "$BGFX_DIR" -j10 shaderc
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json bash benchmarks/external/run.sh "$deps/results"
python3 -B benchmarks/external/test_samples.py
python3 -B benchmarks/external/samples.py docs/vrx-6i | cmp - docs/vrx-6i/summary.csv
python3 -B benchmarks/external/samples.py docs/vrx-6i/initial --initial | cmp - docs/vrx-6i/initial/summary.csv
```

Set `VK_DRIVER_FILES` to the target ICD on other systems. An existing sibling
`../flecs` is the default when `FLECS_DIR` is unset. Verify the pinned
`distr/flecs.c` SHA-256 against
`98cec3e472e3e262a3391cd7297cbfbc1b45629e3f49186cc2b7ffcbd95f9335`.
The [build](build.sh) compiles the shaders and links the measurement
layer into the experiment only. The [runner](run.sh) requires a fresh
directory and discards temporary images after verifying every comparison.

## Reading the evidence

Each block in `samples.log.gz` starts with mode, repeat, scene and API
indices, then the adapter, three image CRCs and setup and retained memory.
The [checker](samples.py) names the indices, pairs all CPU and GPU records
by ordinal, checks the expected configuration order, output and native work,
and prints nearest-rank percentiles. Use the raw log for paired analyses.
The first GPU end interval has no predecessor. Use only frames 6–106 for
throughput. Frames 107–207 measure isolated latency.

| Mode | Work |
|---|---|
| 0 matched | One immutable order, one draw per object and three dynamic copies |
| 2 automatic | VRX only, same packets and uploads with legal opaque sorting and batching enabled |
| 1 resident | Reuse geometry. VRX groups consecutive slots and compiles. SDL and bgfx build draw spans directly |
| 3 binned | VRX only, group the two opaque scenes with varying state before recording |

[Scene generation and clocks](main.c) use the [shared input contract](scene.h).
[SDL paths](sdl.c) use the grid assets and shared
[direct draw operations](../support/gpu/direct_draw.h). [bgfx](bgfx.c)
uses its own shaders and headless framebuffer. Reuse these inputs, physical
work checks and reference images for future comparisons. Keep API-specific
packing, binning, resource updates and submission inside the renderer clock.
