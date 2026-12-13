#!/usr/bin/env bash
# Run from the repository root. CPU output is CSV, diagnostics go to stderr.
set -euo pipefail
if [[ $# -gt 1 || ( $# -eq 1 && $1 != --gpu && $1 != --extended ) ]]; then
    echo "Usage: bash tests/vrx_baseline.sh [--gpu|--extended]" >&2
    exit 2
fi
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror)
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
for test in vrx_stream vrx_compiler vrx_planning vrx_backend_dispatch vrx_resources vrx_uploads vrx_coalesce vrx_baseline; do
    cc "${flags[@]}" -pthread -Ivendor/vrx/include "tests/$test.c" tests/vrx_test_gpu.c vendor/vrx/src/*.c vendor/vrx/src/recording/*.c vendor/vrx/src/resources/*.c vendor/vrx/src/compiler/*.c vendor/vrx/src/backend/sdlgpu/*.c "${sdl[@]}" -o "$build/$test"
    if [[ $test == vrx_baseline && ${1:-} == --extended ]]; then
        "$build/$test" --extended
    else
        "$build/$test"
    fi
    echo "$test passed" >&2
done

if [[ ${1:-} != --gpu ]]; then
    exit 0
fi
cc "${flags[@]}" -fPIC -shared tests/vrx_gpu_time.c -o "$build/timing.so"
cat > "$build/time.json" <<'JSON'
{
  "file_format_version": "1.1.2",
  "layer": {
    "name": "VK_LAYER_VRX_timing",
    "type": "GLOBAL",
    "library_path": "./timing.so",
    "api_version": "1.3.0",
    "implementation_version": "1",
    "description": "VRX demo timestamp probe"
  }
}
JSON
bake run apps/demo1 -- --verify
VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing \
    bake run apps/demo1 -- --frames 12 | tee "$build/frames"
awk '
    /^frame=/ {cpu++}
    /^gpu_frame=/ {split($2, ns, "="); if (ns[2] > 0) gpu++}
    END {
        if (cpu != 12 || gpu != 12) {
            print "Expected twelve CPU and twelve GPU samples" > "/dev/stderr"
            exit 1
        }
    }
' "$build/frames"
