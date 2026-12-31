#!/usr/bin/env bash
# Use the pinned controls build for shader headers, layers and Flecs.
# Compile the unchanged host once per probe setting, then link in both orders.
set -euo pipefail
out=$(realpath "${1:?new directory}")
base=$(realpath "${2:?cc82332 --vulkan --controls build}")
mkdir "$out"
(cd "$base" && sha256sum -c "$OLDPWD/docs/data/vrx-9b2/checks/old.sha256")
git diff --exit-code cc82332 -- vendor/vrx/{src,include} vendor/work/include
git archive cc82332 vendor benchmarks support | tar -xf - -C "$out"
bash vendor/vrx/tests/compact/build.sh "$out/run" -O3 -DNDEBUG
read -ra libs <<<"$(pkg-config --cflags --libs sdl3)"
cd "$out"
src=benchmarks/external
flags=(-std=gnu11 -O3 -Wall -Wextra -Werror -DNDEBUG -DFLECS_NDEBUG -pthread
       -DVRX_DIRECT_VULKAN -Ivendor/vrx/include -Ivendor/work/include -I"$FLECS_DIR/distr"
       -I"$base" -I"$BGFX_DIR/include" -I"$BGFX_DIR/../bx/include")
compile() {
    cc "${flags[@]}" -c "$1" -o "$1.o"
}
host=("$src"/{main,sdl,bgfx,vulkan,probes}.c benchmarks/flecs/src/{Vrx,pool}.c)
renderer=(vendor/vrx/src/*.c vendor/vrx/src/{recording,resources,graph,compiler,backend,backend/sdlgpu,backend/vulkan}/*.c)
for file in "${renderer[@]}"; do compile "$file"; done
for probe in gate stages; do
    if [[ $probe == stages ]]; then
        sed -i '/uint64_t argument_ns;/a\    vrx_compile_stats_t stages;' "$src/scene.h"
        sed -i '/o->instance = stats.instance_ns;/a\    o->stages = stats;' "$src/sdl.c"
        sed -i '/Observation o = samples\[k\];/a\        printf("resolve_ns=%" PRIu64 " gather_ns=%" PRIu64 " packet_ns=%" PRIu64 " partition_ns=%" PRIu64 " sort_ns=%" PRIu64 " batch_ns=%" PRIu64 " allocate_ns=%" PRIu64 " copy_ns=%" PRIu64 " ", o.stages.resolve_ns, o.stages.gather_ns, o.stages.validate_ns, o.stages.partition_ns, o.stages.sort_ns, o.stages.batch_ns, o.stages.allocate_ns, o.stages.copy_ns);' "$src/main.c"
    fi
    for file in "${host[@]}"; do compile "$file"; done
    for layout in normal rotated; do
        sides=(base linked)
        order=("${renderer[@]}")
        if [[ $layout == rotated ]]; then
            sides=(linked base)
            order=("${renderer[@]:7}" "${renderer[@]:0:7}")
        fi
        for arm in "${sides[@]}"; do
            dest=$probe-$layout/$arm
            mkdir -p "$dest"
            cp -R "$base"/{light,audit,timing.so,vrx_timing.json} "$dest/"
            extra=()
            if [[ $arm == linked ]]; then extra=(run/compact.o); fi
            cc "${flags[@]}" "${host[@]/%/.o}" -lvulkan \
                -Wl,--wrap={vrx_validate_commands,vkx_replay,vrx_t2_sdlgpu_replay,SDL_WaitForGPUFences,vkWaitForFences} \
                "${order[@]/%/.o}" "${extra[@]}" "$base/flecs.o" \
                "$BGFX_DIR"/.build/linux64_gcc/bin/lib{bgfx,bimg,bx}Release.a \
                -L"$dest" -Wl,-rpath,'$ORIGIN' -l:timing.so "${libs[@]}" -lstdc++ -lX11 -ldl -lm -o "$dest/compare"
            sha256sum "$dest/compare"
            size "$dest/compare"
            nm -S "$dest/compare" | grep -E ' [Tt] (vrx_(compile|instantiate|allocate_tables|validate_commands|schedule_gather|graph_join)|run_compile)$'
        done
    done
done
cmp gate-normal/base/compare "$base/compare"
