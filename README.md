# VRX

VRX is a C rendering library for recording draws on multiple workers,
compiling them in a declared order and submitting them through SDL GPU.

## Run an example

Use Bake from the repository root with SDL3 development files and a Vulkan
driver supporting SPIR-V. The second example also needs Flecs available to Bake.

```sh
bake run apps/demo1
bake run apps/flecs_demo1
```

Start with [the triangle and particles](apps/demo1/) for the frame lifecycle.
[The rotating ring](apps/flecs_demo1/) shows how to extract Flecs components
into an instanced draw. Both use [shared SDL assets](support/rendering/).

## Build and verify

```sh
bake rebuild
bake rebuild -r
bash vendor/vrx/tests/run.sh
bash format.sh --check
```

The [library](vendor/vrx/) includes its own CPU tests. For performance
measurements, use [the benchmark runner](benchmarks/) and the
[Flecs experiment](benchmarks/flecs/). Bake builds the latter separately
with `bake rebuild benchmarks/flecs`.

See the [architecture](docs/architecture.md), [roadmap](TODO.md),
[engineering findings](docs/engineering-findings.md) and
[benchmark history](docs/benchmarks.md).
