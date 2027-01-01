#!/usr/bin/env bash
# Build the pinned ordinary harness in both orders. The only change to
# the candidate host is its timed call to the new recording entry point.
set -euo pipefail
out=$(realpath "${1:?new directory}")
base=$(realpath "${2:?cc82332 --vulkan --controls build}")
mkdir "$out"
(cd "$base" && sha256sum -c "$OLDPWD/docs/data/vrx-9b2/checks/old.sha256")
mode=${3:-}
probes=(gate stages)
if [[ $mode == --placement ]]; then
    probes=(gate)
    git diff --exit-code cc82332 9af4e82 -- vendor/vrx/{src,include} vendor/work/include
    git archive 9af4e82 vendor/vrx/{src,tests/compact} | tar -xf - -C "$out"
    private=$out/vendor/vrx/tests/compact
else
    bash benchmarks/tools/check-specialization.sh --renderer
    private=vendor/vrx/tests/compact
fi
read -ra libs <<<"$(pkg-config --cflags --libs sdl3)"
src=benchmarks/external
flags=(-std=gnu11 -O3 -Wall -Wextra -Werror -DNDEBUG -DFLECS_NDEBUG -pthread
       -DVRX_DIRECT_VULKAN -Ivendor/vrx/include -Ivendor/work/include -I"$FLECS_DIR/distr"
       -I"$base" -I"$BGFX_DIR/include" -I"$BGFX_DIR/../bx/include")
host=("$src"/{main,sdl,bgfx,vulkan,probes}.c benchmarks/flecs/src/{Vrx,pool}.c)
link() {
    local dest=$1
    shift
    mkdir "$dest"
    cp -R "$base"/{light,audit,timing.so,vrx_timing.json} "$dest/"
    cc "${flags[@]}" "${host[@]/%/.o}" -lvulkan \
        -Wl,--wrap={vrx_validate_commands,vkx_replay,vrx_t2_sdlgpu_replay,SDL_WaitForGPUFences,vkWaitForFences} \
        "$@" "$base/flecs.o" \
        "$BGFX_DIR"/.build/linux64_gcc/bin/lib{bgfx,bimg,bx}Release.a \
        -L"$dest" -Wl,-rpath,'$ORIGIN' -l:timing.so "${libs[@]}" -lstdc++ -lX11 -ldl -lm -o "$dest/compare"
    sha256sum "$dest/compare"
    size "$dest/compare"
}
build() (
    dir=$out/$1/$2
    mkdir -p "$dir"
    git archive cc82332 vendor benchmarks support | tar -xf - -C "$dir"
    if [[ $2 == choice ]]; then
        bash "$private/build.sh" "$dir/candidate"
        mv "$dir/vendor/vrx/src" "$dir/original"
        mv "$dir/candidate/src" "$dir/vendor/vrx/src"
        flags+=(-Ivendor/vrx/src)
        sed -i '1i#include "runs.h"
            /CHECK(vrx_backend_begin(\&backend));/,/CHECK(vrx_frame_begin(\&frame,/c\
        CHECK(vrx_backend_begin(\&backend));\
        CHECK(vrx_begin_recording(\&frame, backend.resources, \&backend.ring, (vrx_recording_desc_t){\
            .format = VRX_PACKETS, .passes = s->controls.recording ? NULL : \&desc,\
            .graph = s->controls.recording ? \&color_view : NULL, .plan = plan}));' "$dir/$src/sdl.c"
    fi
    cd "$dir"
    renderer=(vendor/vrx/src/*.c vendor/vrx/src/{recording,resources,graph,compiler,backend,backend/sdlgpu,backend/vulkan}/*.c)
    for file in "${renderer[@]}"; do
        if [[ $mode == --placement ]]; then
            cc "${flags[@]}" -S "$file" -o "$file.s"
            cc -c "$file.s" -o "$file.o"
        else
            cc "${flags[@]}" -c "$file" -o "$file.o"
        fi
    done
    for probe in "${probes[@]}"; do
        if [[ $probe == stages ]]; then
            sed -i '/uint64_t argument_ns;/a\    vrx_compile_stats_t stages;' "$src/scene.h"
            sed -i '/o->instance = stats.instance_ns;/a\    o->stages = stats;' "$src/sdl.c"
            sed -i '/Observation o = samples\[k\];/a\        printf("resolve_ns=%" PRIu64 " gather_ns=%" PRIu64 " packet_ns=%" PRIu64 " partition_ns=%" PRIu64 " sort_ns=%" PRIu64 " batch_ns=%" PRIu64 " allocate_ns=%" PRIu64 " copy_ns=%" PRIu64 " ", o.stages.resolve_ns, o.stages.gather_ns, o.stages.validate_ns, o.stages.partition_ns, o.stages.sort_ns, o.stages.batch_ns, o.stages.allocate_ns, o.stages.copy_ns);' "$src/main.c"
        fi
        for file in "${host[@]}"; do cc "${flags[@]}" -c "$file" -o "$file.o"; done
        for layout in normal rotated; do
            order=("${renderer[@]}")
            if [[ $layout == rotated ]]; then order=("${renderer[@]:7}" "${renderer[@]:0:7}"); fi
            dest=$probe-$layout
            echo "$1 $2"
            link "$dest" "${order[@]/%/.o}"
            nm -S "$dest/compare" | grep -E ' [Tt] (run_instantiate|vrx_(compile|begin_recording|graph_draw_indexed|instantiate|allocate_tables|validate_commands|schedule_gather|graph_join))$'
            if [[ $1 == ba ]]; then cmp "$dest/compare" "$out/ab/$2/$dest/compare"; fi
        done
    done
)
build ab base
cmp "$out/ab/base/gate-normal/compare" "$base/compare"
build ab choice
build ba choice
build ba base
for order in ab ba; do
    cmp "$out/$order"/{base,choice}/vendor/vrx/src/compiler/instantiate.c.o
    sha256sum "$out/$order"/{base,choice}/vendor/vrx/src/compiler/instantiate.c.o
done
if [[ $mode == --placement ]]; then
    for order in ab ba; do
        python3 -B "$src/compact_layout.py" "$out/$order" build
        arms=(base choice)
        if [[ $order == ba ]]; then arms=(choice base); fi
        for arm in "${arms[@]}"; do (
            cd "$out/$order/$arm"
            lib=vendor/vrx/src
            objects=("$lib"/*.c.placed.o "$lib"/{recording,resources,graph,compiler}/*.c.placed.o
                     "$lib"/{backend,backend/sdlgpu,backend/vulkan}/*.c.o)
            for layout in base choice; do
                echo "$order $arm at $layout"
                link "$layout" -Wl,-T,"$layout.ld" "${objects[@]}"
                if [[ $order == ba ]]; then cmp "$layout/compare" "$out/ab/$arm/$layout/compare"; fi
            done
        ); done
        python3 -B "$src/compact_layout.py" "$out/$order" verify
    done
fi
