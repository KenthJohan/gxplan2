#!/usr/bin/env bash
# Compare the first 21 title checks with the frame-local application. Plan
# setup consumes one process-wide generation after the initial mesh upload.
set -euo pipefail
out=$(realpath "${1:?Supply the completed window run directory}")
repo=$(git rev-parse --absolute-git-dir)
src=benchmarks/vrx/gpu/asteroids
temp=$(mktemp -d)
trap 'rm -rf -- "$temp"' EXIT
git archive c0d7f22 vendor/vrx examples/flecs_render_graph support/rendering "$src" benchmarks/support/gpu | tar -xf - -C "$temp"
(
    cd "$temp"
    # Only the probe changes. Reserve one extra identity immediately before
    # recording to compare the original handles and commands without edits.
    cat >> "$src/controls.c" <<'PROBE'
#include "resources/registry.h"
extern __typeof__(vrx_graph_begin) __real_vrx_graph_begin;
vrx_encoder_t __wrap_vrx_graph_begin(vrx_renderer_t *r, vrx_texture_view_t target)
{
    if (!frame && getenv("MATCH_GENERATION"))
        assert(vrx_next_generation());
    return __real_vrx_graph_begin(r, target);
}
PROBE
    sed -i 's/{vrx_graph_build,vrx_backend_submit}/{vrx_graph_begin,vrx_graph_build,vrx_backend_submit}/' "$src/build.sh"
    GIT_DIR="$repo" GIT_WORK_TREE="$temp" bash "$src/build.sh" "$temp/build"
)
export SDL_VIDEO_DRIVER=x11 VK_LAYER_VALIDATE_SYNC=1 VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation
for api in sdl vulkan; do
    args=()
    if [[ $api == vulkan ]]; then args=(--vulkan); fi
    for mode in 0 1; do
        name="compact-$api-$mode-plain.bin"
        for match in 0 1; do
            (
                if ((match)); then export MATCH_GENERATION=1; else unset MATCH_GENERATION; fi
                NO_TITLE_COUNTS=1 MODE=$mode COMMANDS="$temp/$name" "$temp/build/compact" "${args[@]}" --frames 21
            ) > "$temp/log" 2>&1 || { cat "$temp/log"; exit 1; }
            if grep -E 'Validation Error|VUID-|SYNC-HAZARD|ERROR / SPEC' "$temp/log"; then exit 1; fi
            if ((match)); then
                cmp "$temp/$name" "$out/$name"
            else
                grep -F "  $name" docs/data/vrx-7i/asteroids/commands.sha256 | (cd "$temp" && sha256sum -c -)
            fi
        done
        echo "$api mode $mode matched all 21 plan frames at equal generations"
    done
done
