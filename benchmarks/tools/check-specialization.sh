#!/usr/bin/env bash
# Compare with the 12.4 control across the module move. Normalize the
# archived layout in a temporary tree, leaving both measured trees intact.
set -euo pipefail
case ${1:-} in
    --renderer|--compiler) ;;
    *) echo "Expected --renderer or --compiler" >&2; exit 2 ;;
esac
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
git archive cc82332:vendor vrx/{src,include} work/{src,include} | tar -xf - -C "$tmp"
lib=vendor/vrx
base=$tmp/vrx
# The relocated public header now includes Doxygen comments.
cc -std=c11 -E -P "$tmp/work/include/work.h" > "$tmp/control.h"
cc -std=c11 -E -P "$lib/include/vrx/vrx_work.h" > "$tmp/current.h"
diff -ubB "$tmp/control.h" "$tmp/current.h"
sed -i -e 's/Umbrella include for the VRX rendering command library/Portable Work compiler and rendering command interfaces/' \
    -e '/^#include <stddef.h>$/a#include "vrx/vrx_work.h"' "$base/include/vrx.h"
sed -i 's|<work/graph.h>|"../work/graph.h"|' "$base/src/graph/graph.c"
# Bake no longer injects the old private Work package into the renderer.
sed -i '/Headers of private dependencies/,/^$/d' "$base/include/vrx/bake_config.h"
diff -ru -x vrx_work.h "$base/include" "$lib/include"
diff -ru -x work "$base/src" "$lib/src"
cmp "$tmp/work/include/work/graph.h" "$lib/src/work/graph.h"
if [[ $1 == --compiler ]]; then
    mv "$tmp/work/include/work/graph.h" "$tmp/work/src/"
    sed -i 's|"work.h"|<vrx/vrx_work.h>|' "$tmp/work/src/internal.h"
    sed -i 's|"work/graph.h"|"graph.h"|' "$tmp/work/src/graph.c"
    diff -ru "$tmp/work/src" "$lib/src/work"
fi
