#!/usr/bin/env bash
# Called by history.sh in a fresh directory, independent of bgfx. Only instances uses the working tree.
set -euo pipefail
out=$(realpath "$1")
experiment=$2
mkdir "$out"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
tools=$(realpath benchmarks/external)
flecs=$(realpath "${FLECS_DIR:-../flecs}/distr")
flags=(-std=gnu11 -O3 -Wall -Wextra -Werror)
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
revision=63720119999eacc82e2b2ce41cddbd34192f21b6
git archive "$revision" benchmarks/support benchmarks/flecs/src/scaling_spv.h support/rendering | tar -xf - -C "$tmp"
layer() {
    local dir=$1
    shift
    mkdir -p "$dir"
    cp "$tmp/benchmarks/support/gpu/vrx_timing.json" "$dir"
    cc "${flags[@]}" -DVRX_BENCH_SCALING -DVRX_BENCH_EXTERNAL "$@" -fPIC -shared \
        "$tmp/benchmarks/support/gpu/vrx_gpu_time.c" -o "$dir/timing.so"
}
layer "$out"
layer "$out/audit" -DVRX_BENCH_AUDIT
layer "$out/light" -DVRX_BENCH_NO_DRAW_COUNTER
shader="$tmp/support/rendering/shaders/triangle.vert"
sed 's/triangle_vert/native_vert/' "$tmp/support/rendering/triangle_vert.h" > "$out/native_vert.h"
glslangValidator -V -DPUSH_BASE --vn push_vert -o "$out/push_vert.h" "$shader"
glslangValidator -V -DAFFINE_XY --vn affine_vert -o "$out/affine_vert.h" "$shader"
cc -std=gnu11 -O3 -pthread -DFLECS_NDEBUG -c "$flecs/flecs.c" -o "$tmp/flecs.o"

validation_build() (
    local name=$1 dir="$tmp/$1" src=benchmarks/external lib=vendor/vrx/src
    echo "$name $2"
    mkdir "$dir"
    local paths=(benchmarks/{external,flecs/src,support} support/rendering vendor/vrx/{include,src})
    if [[ $2 == current ]]; then
        cp -R --parents "${paths[@]}" vendor/work/include vendor/vrx/tests/support/plan_inputs.h "$dir"
    else
        git archive "$2" "${paths[@]}" | tar -xf - -C "$dir"
    fi
    cd "$dir"
    patch -s -F0 -d "$src" -p1 < "$tools/validation.patch"
    cp "$tools"/validation.{c,h} "$src/"
    if [[ $experiment == instances || $experiment == reuse ]]; then
        python3 -B "$tools/instances/prepare.py" "$name"
        if [[ $experiment == reuse ]]; then
            flags+=(-DVRX_SELECTION_TIMING)
            python3 -B "$tools/instances/stages.py" "$name"
        fi
        cp "$tools/instances/producer.h" "$src/"
        sed 's/triangle_vert/native_vert/' support/rendering/triangle_vert.h > "$src/native_vert.h"
        flags+=(-DVRX_SELECTION_AUDIT)
        case $name in
            7g) flags+=(-DVRX_BITMAP); sed -i "s/\\.instances/\\.transforms/g" "$src/producer.h" ;;
            matrix) ;;
            *) flags+=(-DVRX_BYTES) ;;
        esac
        case $name in
            owner|frozen) flags+=(-DVRX_OWNER) ;;
        esac
        if [[ $name == owner ]]; then
            patch -s -F0 -d "$lib" -p1 < "$tools/instances/owner.patch"
        fi
    else
        cmp "$tmp/support/rendering/triangle_vert.h" support/rendering/triangle_vert.h
    fi
    cmp "$tmp/benchmarks/flecs/src/scaling_spv.h" benchmarks/flecs/src/scaling_spv.h
    sha256sum support/rendering/triangle_vert.h benchmarks/flecs/src/scaling_spv.h
    flags+=(-DNDEBUG -DFLECS_NDEBUG -DVRX_DIRECT_VULKAN -pthread -Ivendor/vrx/include -Ivendor/work/include -I"$flecs" -I"$out")
    local wraps=(-Wl,--wrap={vrx_validate_commands,vkx_replay,vrx_t2_sdlgpu_replay,SDL_WaitForGPUFences,vkWaitForFences})
    if [[ $experiment == allocation || $experiment == instances || $experiment == reuse ]]; then
        # Both builds record one input per object. Only the compiler may batch.
        sed -i '/^static bool record_range(/,/^}/ { /if (s->resident)/,+2d; }' "$src/sdl.c"
        sed -i '/measuring->validate =/a\    measuring->validation.compiler_validation_ns = list->stats.validate_ns;' "$src/probes.c"
        sed -i '/print_validation(o.validation);/a\        printf("compiler_validation_ns=%" PRIu64 " ", o.validation.compiler_validation_ns);' "$src/main.c"
        flags+=(-DVRX_RESERVATIONS)
        local common=() file
        for file in "$lib"/*.c "$lib"/{recording,resources,graph,compiler,backend,backend/sdlgpu,backend/vulkan}/*.c; do
            case $file in
                "$lib/compiler/validate.c"|"$lib/backend/validate.c") ;;
                *) common+=("$file") ;;
            esac
        done
        cc "${flags[@]}" "${wraps[@]}" -r "$src"/{main,sdl,vulkan,probes,validation}.c benchmarks/flecs/src/{Vrx,pool}.c \
            "${common[@]}" -o common.o
        for stage in compiler backend; do
            cc "${flags[@]}" -c "$lib/$stage/validate.c" -o "$stage.o"
        done
        for offset in 0 16 32 48; do
            for stage in compiler backend; do
                local entry
                entry=$(nm "$stage.o" | awk '/ T vrx_validate_(packets|commands)$/ {print $1}')
                printf '.text\n.balign 64\n.fill %d,1,0x90\n.section .note.GNU-stack,"",@progbits\n' "$(((offset - 16#$entry) & 63))" |
                    as -o "$stage-pad.o"
            done
            local bin="$out/$name-$offset"
            cc common.o "$tmp/flecs.o" compiler-pad.o compiler.o backend-pad.o backend.o \
                -L"$out" -Wl,-rpath,'$ORIGIN' -l:timing.so -pthread "${libs[@]}" -lm -o "$bin"
            for stage in packets commands; do
                entry=$(nm "$bin" | awk -v sym="vrx_validate_$stage" '$3 == sym {print $1}')
                echo "$name-$offset $entry vrx_validate_$stage"
                (( 16#$entry % 64 == offset ))
            done
        done
        exit 0
    fi
    # Compile isolated copies. Leave the validator used for submission intact.
    local validator="$lib/backend/validate.c"
    sed '/^#include .*attachment.h/a #define vrx_registry_binding(...) true' "$validator" > no_registry.c
    sed '/if (!cmd.count || !cmd.instance_count/,/instance_index_offset = false;/c\
            (void)binding; (void)instance_index_base; next_table += op.op == VRX_T2OP_DRAW_INDEXED; instance_index_offset = false;' "$validator" > no_draw.c
    sed '/result.buffers |= 1u << vrx_binding_slot(cmd.slice.buffer.id);/d' "$validator" > no_mask.c
    for variant in no_registry no_draw no_mask; do
        # No submitted-buffer mask existed at 6L. Its identical second
        # copy measures variation from link placement and walk order.
        if [[ $variant == no_mask && $name == 6l ]]; then
            cmp "$validator" "$variant.c"
        elif cmp -s "$validator" "$variant.c"; then
            echo "Missing $variant edit for $name" >&2
            exit 1
        fi
        cc "${flags[@]}" -I"$lib/backend" -Dvrx_validate_commands="$variant" \
            -c "$variant.c" -o "$variant.o"
    done
    shopt -s nullglob
    if [[ $experiment == layout ]]; then
        # Compile each walk once. Reuse its machine code at four offsets
        # within a 64-byte line while holding the rest of the text fixed.
        cc "${flags[@]}" -Dvrx_validate_commands=repeat_full -c "$validator" -o repeat_full.o
        cc "${flags[@]}" -DVRX_LAYOUT "${wraps[@]}" -r "$src"/{main,sdl,vulkan,probes,validation}.c benchmarks/flecs/src/{Vrx,pool}.c \
            "$lib"/*.c "$lib"/{recording,resources,graph,compiler,backend,backend/sdlgpu,backend/vulkan}/*.c -o common.o
        # GCC may place a static helper before the entry point.
        local entry
        entry=$(nm repeat_full.o | awk '$3 == "repeat_full" {print $1}')
        for offset in 0 16 32 48; do
            printf '.text\n.balign 64\n.fill %d,1,0x90\n.section .note.GNU-stack,"",@progbits\n' "$(((offset - 16#$entry) & 63))" |
                as -o pad.o
            cc common.o "$tmp/flecs.o" pad.o repeat_full.o pad.o no_registry.o pad.o no_draw.o pad.o no_mask.o \
                -L"$out" -Wl,-rpath,'$ORIGIN' -l:timing.so -pthread "${libs[@]}" -lm -o "$out/$name-$offset"
            nm "$out/$name-$offset" | awk '/ T (repeat_full|no_draw|no_mask|no_registry|vrx_validate_commands)$/'
        done
        exit 0
    fi
    cc "${flags[@]}" "$src"/{main,sdl,vulkan,probes,validation}.c benchmarks/flecs/src/{Vrx,pool}.c \
        "$lib"/*.c "$lib"/{recording,resources,graph,compiler,backend,backend/sdlgpu,backend/vulkan}/*.c \
        no_*.o "$tmp/flecs.o" "${wraps[@]}" \
        -L"$out" -Wl,-rpath,'$ORIGIN' -l:timing.so "${libs[@]}" -lm -o "$out/$name"
)
if [[ $experiment == allocation ]]; then
    validation_build 7g "$revision"
    validation_build 7h2 561ae26
    exit 0
fi
if [[ $experiment == reuse ]]; then
    validation_build 7g 781a1ad
    validation_build matrix 561ae26
    validation_build owner 92c15e2
    validation_build frozen 92c15e2
    exit 0
fi
if [[ $experiment == instances ]]; then
    validation_build 7g 781a1ad
    for name in matrix bytes next; do validation_build "$name" 561ae26; done
    validation_build owner current
    validation_build frozen current
    exit 0
fi
validation_build 6l c505bb3f66e6fbfb0bd9eb506002181922f6ed34
validation_build 7c c820dd93496421626f9a1c73ffc1400e47535eba
validation_build 7d 2dc731402aa9ddfda9373ae1bcd1c58b3adfdfc1
validation_build 7e 3f5605bb4d739bf59b25dc0f45a927724e72f16b
validation_build 7g "$revision"
