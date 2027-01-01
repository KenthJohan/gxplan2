#!/usr/bin/env bash
# Materialize the private candidate once, without touching the installed VRX.
# Use the same headers and sources for every caller in this build.
set -euo pipefail
out=${1:?new directory}
here=$(cd "$(dirname "$0")" && pwd)
mkdir "$out"
cp -R "$here/../../src" "$out/"
cp "$here"/{runs,lower}.h "$out/src/rendering/"
cp "$here"/{runs,run_plan}.c "$out/src/rendering/compiler/"
patch --batch -s --fuzz=0 -p1 -d "$out/src" <"$here/compiler.patch"
