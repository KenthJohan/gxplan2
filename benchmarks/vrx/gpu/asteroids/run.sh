#!/usr/bin/env bash
# Linux x86-64, GNU ld and a visible X11 window. Use a single ICD.
set -euo pipefail
out=$(realpath "${1:?Supply a fresh output directory}")
src=benchmarks/vrx/gpu/asteroids
bash "$src/build.sh" "$out"
export SDL_VIDEO_DRIVER=x11 VK_LAYER_VALIDATE_SYNC=1 VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation
for layout in matrix compact; do
    for api in sdl vulkan; do
        args=()
        if [[ $api == vulkan ]]; then args=(--vulkan); fi
        for mode in 0 1; do
            name="$out/$layout-$api-$mode"
            MODE=$mode COMMANDS="$name.bin" CAPTURE="$name" "$out/$layout" "${args[@]}" --frames 168 2>&1 | tee "$name.log"
            if [[ $layout == compact ]]; then
                NO_TITLE_COUNTS=1 MODE=$mode COMMANDS="$name-plain.bin" "$out/$layout" "${args[@]}" --frames 21 2>&1 | tee -a "$name.log"
                cmp "$name.bin" "$name-plain.bin"
                if FAIL_RECORDING=1 MODE=$mode "$out/$layout" "${args[@]}" --frames 1 > "$name-failure.log" 2>&1; then
                    exit 1
                fi
                grep -F 'Cannot record asteroid frame: Invalid graph draw or encoder budget exhausted' "$name-failure.log"
            fi
            if grep -E 'Validation Error|VUID-|SYNC-HAZARD|ERROR / SPEC' "$name.log"; then exit 1; fi
        done
    done
done
python3 -B "$src/compare.py" "$out" | tee "$out/paused.csv"
