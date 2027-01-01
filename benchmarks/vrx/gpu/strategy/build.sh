#!/usr/bin/env bash
set -euo pipefail
out=$(realpath -m "$1")
src=benchmarks/vrx/gpu/driven
rev=cc8233222b1eb8a4573dc6fe181baa017d2c79e5
mkdir "$out"
git archive "$rev" vendor/vrx benchmarks/support/gpu | tar -xf - -C "$out"
# The control includes <work/graph.h>. Export that revision's private header.
git archive --prefix=vendor/vrx/include/ "$rev:vendor/work/include" work/graph.h | tar -xf - -C "$out"
# Freeze the last matching probe and build scripts with the pre-24 source tree.
git archive 7d3d8c2 "$src"/{build.sh,visibility.sh,main.c,visibility.c,measure.h,direct_runs.h,scene.vert,scatter.comp} | tar -xf - -C "$out"
cd "$out"
bash "$src/build.sh" "$out/table"
bash "$src/visibility.sh" "$out/light" --runs-light
bash "$src/visibility.sh" "$out/detail" --runs
sha256sum table/driven {light,detail}/visibility {light,detail,table}/timing.so table/*.h light/*.h
