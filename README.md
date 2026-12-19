# VRX

VRX is a C rendering library for recording draws on multiple workers,
compiling them in a declared order and submitting them through SDL GPU or native Vulkan.

## Run an example

Use Bake from the repository root with SDL3 and Vulkan development files.
The native path requires Vulkan 1.3 and dynamic rendering. The second example also needs Flecs available to Bake.

```sh
bake run examples/triangle
bake run examples/flecs_instancing
bake run examples/triangle -- --vulkan
bake run examples/flecs_instancing -- --vulkan
```

Start with [the triangle and particles](examples/triangle/) for the frame lifecycle.
[The rotating ring](examples/flecs_instancing/) shows how to extract Flecs components
into an instanced draw. Both use [shared rendering assets](support/rendering/).

## Build and verify

```sh
bake rebuild
bake rebuild examples/triangle
bake rebuild examples/flecs_instancing
bash vendor/vrx/tests/run.sh --gpu
bash format.sh --check
```

The [library](vendor/vrx/) includes its own CPU tests. For performance
measurements, use [the benchmark runner](benchmarks/) and the
[Flecs experiment](benchmarks/flecs/). Bake builds the latter separately
with `bake rebuild benchmarks/flecs`.

See the [architecture](docs/architecture.md), [roadmap](TODO.md),
[engineering findings](docs/engineering-findings.md) and
[benchmark history](docs/benchmarks.md).
