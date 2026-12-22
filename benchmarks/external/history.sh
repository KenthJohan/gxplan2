#!/usr/bin/env bash
# Build the archived program and its own library together. Load the same
# measurement layer as the current executable via its $ORIGIN runpath.
set -euo pipefail
case ${2:-} in
    validation|layout|allocation) exec bash benchmarks/external/validation.sh "$1" "$2" ;;
esac
out=$(realpath "$1")
export BGFX_DIR=$(realpath "${BGFX_DIR:?Set BGFX_DIR as in the integrated build}")
export FLECS_DIR=$(realpath "${FLECS_DIR:-../flecs}")
test -x "$out/compare"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
historical_build() {
    local dir="$tmp/$1"
    mkdir "$dir"
    git archive "$2" benchmarks support vendor/vrx/{include,src} | tar -xf - -C "$dir"
    # Stop at the default binary. Later commands build unrelated variants.
    (cd "$dir" && sed '/^build_renderer vendor\/vrx\/src compare$/q' benchmarks/external/build.sh |
        bash -s -- "$dir/bin" --vulkan)
    cp "$dir/bin/compare" "$out/$1"
}
historical_build 6k d4e8d1c14acf0180447f8e290f8cea8058ef5a65
historical_build 6l c505bb3f66e6fbfb0bd9eb506002181922f6ed34
