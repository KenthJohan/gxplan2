#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

for project in examples/triangle examples/flecs_instancing examples/flecs_render_graph; do
    bake rebuild "$project"
    bake run "$project" -- --frames 12
    bake run "$project" -- --vulkan --frames 12
done
