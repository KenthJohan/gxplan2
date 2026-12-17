# Flecs and VRX integration experiment

This app hosts the [Milestone 6H experiments](../../TODO.md#6h-flecs-and-vrx-integration-experiments).
It currently imports the [local Flecs module](src/Vrx.c), registers placeholder
components and polls SDL events. It does not open a window or render frames yet.

Build from the repository root with `bake rebuild apps/flecs_demo1`.
Use the [public VRX API](../../vendor/vrx/README.md#frame-lifecycle) for rendering
and [demo1](../demo1/src/main.c) as the standalone reference.
