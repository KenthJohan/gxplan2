#!/usr/bin/env bash
set -euo pipefail
case "${1:-}" in
    "") flags=(-i) ;;
    --check) flags=(--dry-run -Werror) ;;
    *) echo "Usage: bash format.sh [--check]" >&2; exit 2 ;;
esac
# Skip Bake outputs and generated shader headers.
find examples benchmarks support vendor/vrx -name .bake -prune -o \
    \( -name '*.c' -o -name '*.h' \) \
    ! -name bake_config.h ! -name '*_spv.h' ! -name '*_vert.h' ! -name '*_frag.h' \
    -print0 | xargs -0 clang-format "${flags[@]}"
