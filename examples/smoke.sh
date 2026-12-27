#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

bake rebuild examples/flecs_modules
bake run examples/flecs_modules -- --frames 12

for project in examples/triangle examples/flecs_instancing examples/flecs_render_graph examples/flecs_incremental; do
    bake rebuild "$project"
    bake run "$project" -- --frames 12
    bake run "$project" -- --vulkan --frames 12
done

# Repeat the same edits with every description rebuilt from Flecs.
bake run examples/flecs_incremental -- --full --frames 12
bake run examples/flecs_incremental -- --full --vulkan --frames 12
