#!/usr/bin/env bash
set -euo pipefail
out=$1
src=benchmarks/vrx/gpu/bottleneck
rev=cc8233222b1eb8a4573dc6fe181baa017d2c79e5
mkdir "$out"
# Compile the original renderer, shader pair and layer directly from the control.
git archive "$rev" vendor/vrx vendor/work/include benchmarks/support/gpu | tar -xf - -C "$out"
lib=$out/vendor/vrx
support=$out/benchmarks/support/gpu
flags=(-std=gnu11 -O3 -Wall -Wextra -Werror -pthread)
cc "${flags[@]}" -DVRX_BENCH_SCALING -DVRX_BENCH_EXTERNAL -DVRX_BENCH_SPLIT -DVRX_BENCH_VISIBILITY \
    -fPIC -shared "$support/vrx_gpu_time.c" -o "$out/timing.so"
cp "$support/vrx_timing.json" "$out"
compile_shader() {
    local name=$1
    shift
    glslc "$@" -o "$out/$name.spv"
    spirv-val "$out/$name.spv"
    python3 - "$out/$name.spv" > "$out/$name.h" <<'PYTHON'
import struct
import sys
from pathlib import Path
words = struct.iter_unpack("<I", Path(sys.argv[1]).read_bytes())
print("{", *(f"0x{word:08x}," for word, in words), "}")
PYTHON
}
compile_shader classify "$lib/tests/visibility.comp"
compile_shader scatter -DCOMPACT "$lib/tests/visibility.comp"
compile_shader scan "$lib/tests/scan.comp"
compile_shader prefix -DCOMPACT -DHIERARCHICAL "$lib/tests/visibility.comp"
compile_shader shadows -DSHADOW "$src/field.comp"
compile_shader lighting -DLIGHT "$src/field.comp"
compile_shader filter -DBLUR "$src/field.comp"
compile_shader expand "$src/field.comp"
compile_shader view "$src/view.vert"
compile_shader light -DROUNDS=128u "$src/cost.frag"
compile_shader heavy -DROUNDS=1408u "$src/cost.frag"
# Check that only one literal differs in the two validated modules.
python3 - "$out" <<'PYTHON'
import struct
import sys
from pathlib import Path
def words(name):
    data = (Path(sys.argv[1])/name).read_bytes()
    return struct.unpack(f"<{len(data)//4}I", data)
differences = [(a, b) for a, b in zip(words("light.spv"), words("heavy.spv"), strict=True) if a != b]
if differences != [(128, 1408)]:
    raise ValueError(differences)
PYTHON
cc "${flags[@]}" -I"$out" -I"$lib/include" -I"$out/vendor/work/include" -I"$lib/tests/support" "$src/main.c" \
    "$lib"/src/{*,{recording,resources,graph,compiler,backend,backend/sdlgpu,backend/vulkan}/*}.c \
    -Wl,--wrap={SDL_WaitForGPUFences,vkWaitForFences} -L"$out" -Wl,-rpath,'$ORIGIN' -l:timing.so \
    $(pkg-config --cflags --libs sdl3 vulkan) -o "$out/probe"
(cd "$out" && sha256sum probe timing.so *.spv)
