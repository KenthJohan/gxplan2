#!/usr/bin/env bash
# Pinned exports, shaders and timing layers come from controls.sh.
set -euo pipefail
root=$(realpath "$1")
out=$(realpath -m "$2")
experiment=${3:-}
src=$PWD/benchmarks/vrx/gpu/validation
mkdir "$out"
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
build() (
    order=$1 rev=$2
    tree="$out/$order/$rev"
    mkdir -p "$tree"
    cp -R "$root/src-$rev"/{benchmarks,vendor,support} "$tree/"
    cd "$tree"
    if [[ $experiment == owners ]]; then
        patch --batch --fuzz=0 -p1 < "$src/owners.patch"
    fi
    lib=vendor/vrx/src
    flags=(-std=gnu11 -O3 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include -Ivendor/work/include -I"$lib" -Ivendor/vrx/tests/support)
    objects=()
    for file in "$lib"/*.c "$lib"/{recording,resources,graph,compiler,backend,backend/sdlgpu,backend/vulkan}/*.c; do
        if [[ $file != "$lib/backend/validate.c" ]]; then
            cc "${flags[@]}" -c "$file" "${libs[@]}" -o "$file.o"
            objects+=("$file.o")
        fi
    done
    full() {
        cc "${flags[@]}" -S "$lib/backend/validate.c" -o full.s
    }
    fragment() {
        patch --batch --fuzz=0 -o fragment.c "$lib/backend/validate.c" < "$src/fragment.patch"
        cc "${flags[@]}" -I"$lib/backend" -Dvrx_validate_commands=fragment_validate -S fragment.c -o fragment.s
    }
    extra=()
    if [[ $rev == 9af4e82 ]]; then
        if [[ $order == ab ]]; then full; fragment; else fragment; full; fi
        extra=(-DFRAGMENT)
    else
        full
    fi
    cc "${flags[@]}" "${extra[@]}" -c "$src/sealed.c" "${libs[@]}" -o sealed.o
    cc "${flags[@]}" -c "$src/../driven/host.c" "${libs[@]}" -o host.o
    cc "${flags[@]}" -c vendor/vrx/tests/support/test_gpu.c "${libs[@]}" -o device.o
    cc "${flags[@]}" -c "$src/../driven/alignment.c" -o alignment.o

    # Insert the observer after the stock submission timer and before unmap.
    # Print buffered observations with the harness's normal frame reporting.
    hook() {
        sed -i '/^const char \*__wrap_vrx_validate_commands/i void observe_sealed(const vrx_backend_t *, const vrx_t2cmd_list_t *, const vrx_validated_frame_t *);
            /^const char \*__wrap_vrx_validate_commands/,/^}/s/return error;/if (!error) observe_sealed(b, list, frame);\n\treturn error;/' "$1"
    }
    if [[ $rev != d729bb7 ]]; then
        h=benchmarks/external
        hook "$h/probes.c"
        sed -i '1i void print_sealed(void);
            /Observation o = samples\[k\];/a print_sealed();' "$h/main.c"
        host=("$h"/{main,sdl,bgfx,vulkan,probes}.c benchmarks/flecs/src/{Vrx,pool}.c)
        for file in "${host[@]}"; do
            cc "${flags[@]}" -DVRX_DIRECT_VULKAN -DNDEBUG -DFLECS_NDEBUG -I"$FLECS_DIR/distr" \
                -I"$root/$rev" -I"$BGFX_DIR/include" -I"$BGFX_DIR/../bx/include" \
                -c "$file" "${libs[@]}" -o "$file.o"
        done
    fi
    if [[ $rev != 537d503 ]]; then
        views=benchmarks/vrx/gpu/driven/visibility.c
        hook "$views"
        sed -i '1i void print_sealed(void);
            /printf("step=/i print_sealed(); putchar(10);' "$views"
        cc "${flags[@]}" -I"$root/$rev-views" -c "$views" "${libs[@]}" -o views.o
    fi
    wrap=(-Wl,--wrap={vrx_validate_commands,vkx_replay,vrx_t2_sdlgpu_replay})
    waiters=(-Wl,--wrap={SDL_WaitForGPUFences,vkWaitForFences})
    link=(-pthread -Wl,-rpath,'$ORIGIN' -l:timing.so "${libs[@]}")
    for offset in 0 16 32 48; do
        dest=$out/$order/$offset
        mkdir -p "$dest/$rev"
        # Preserve internal compiler choices and the following object's alignment.
        place() {
            sed "/^$2:/i .p2align 12\n.space $((4096+offset)),0x90" "$1.s" > placed.s
            printf '\n.text\n.p2align 12\n' >> placed.s
            cc -c placed.s -o "$1.o"
        }
        place full vrx_validate_commands
        validators=(full.o)
        if [[ $rev == 9af4e82 ]]; then
            place fragment fragment_validate
            validators+=(fragment.o)
        fi
        for variant in "${validators[@]}"; do
            if [[ $variant == fragment.o ]]; then
                objcopy --redefine-sym fragment_validate=vrx_validate_commands fragment.o candidate.o
                variant=candidate.o
            fi
            cc -pthread -Wl,--wrap=aligned_alloc host.o device.o alignment.o "${objects[@]}" "$variant" \
                "${libs[@]}" -o "$dest/$rev/${variant%.o}"
        done
        if [[ $offset == 16 || $offset == 48 ]]; then
            if [[ $rev != d729bb7 ]]; then
                cp -R "$root/$rev"/{light,audit,timing.so,vrx_timing.json} "$dest/$rev/"
                cc "${host[@]/%/.o}" "${wrap[@]}" "${waiters[@]}" sealed.o "${objects[@]}" "${validators[@]}" \
                    "$root/$rev/flecs.o" "$BGFX_DIR"/.build/linux64_gcc/bin/lib{bgfx,bimg,bx}Release.a \
                    -L"$dest/$rev" "${link[@]}" -lstdc++ -lX11 -ldl -lm -o "$dest/$rev/compare"
            fi
            if [[ $rev != 537d503 ]]; then
                opts=()
                if [[ $rev == 9af4e82 ]]; then opts=("${waiters[@]}" -Wl,--wrap=vrx_instantiate); fi
                for counter in views light; do
                    dir=$dest/$rev-$counter
                    mkdir "$dir"
                    cp "$root/$rev-$counter"/{timing.so,vrx_timing.json} "$dir/"
                    cc views.o "${wrap[@]}" "${opts[@]}" sealed.o "${objects[@]}" "${validators[@]}" \
                        -L"$dir" "${link[@]}" -o "$dir/visibility"
                done
                cmp "$dest/$rev-views/visibility" "$dest/$rev-light/visibility"
            fi
        fi
        for file in "$dest/$rev"/{compare,full,candidate} "$dest/$rev-views/visibility"; do
            if [[ ! -f $file ]]; then continue; fi
            sha256sum "$file"
            nm -S "$file" | grep -E ' T (vrx_validate_commands|fragment_validate)$'
            if [[ $order == ba ]]; then cmp "$file" "${file/\/ba\//\/ab\/}"; fi
        done
    done
)
if [[ $experiment == owners ]]; then
    build ab 9af4e82
    build ba 9af4e82
else
    for rev in 537d503 d729bb7 678ff78 9af4e82; do build ab "$rev"; done
    for rev in 9af4e82 678ff78 d729bb7 537d503; do build ba "$rev"; done
fi
