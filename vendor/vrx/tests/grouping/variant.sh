#!/usr/bin/env bash
# Apply only to a new, private source tree. No installed header changes.
set -euo pipefail
dest=${1:?new directory}
here=$(cd "$(dirname "$0")" && pwd)
mkdir "$dest"
cp -R "$here/../../src" "$dest"
cp "$here/early.h" "$dest/src/rendering"
patch --batch --fuzz=0 -s -d "$dest/src" -p1 < "$here/compiler.patch"
