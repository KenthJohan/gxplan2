#!/bin/sh
# Copy only the Work module. Missing renderer headers or sources must not matter.
set -eu
cd "$(dirname "$0")/../.."
dest=$(mktemp -d)
trap 'rm -rf "$dest"' EXIT
mkdir -p "$dest/include/vrx" "$dest/src" "$dest/tests" "$dest/home"
cp include/vrx/vrx_work.h "$dest/include/vrx/"
cp -R src/work "$dest/src/"
cp -R tests/work "$dest/tests/"
env -i PATH="$PATH" HOME="$dest/home" CC="${CC:-cc}" sh "$dest/tests/work/run.sh"
