#!/bin/sh
# Exercise the installed VRX archive in an empty Bake home.
set -eu
cd "$(dirname "$0")/.."
projects=$(find . -name .bake -prune -o -name project.json -print)
test "$projects" = ./project.json
dest=$(mktemp -d)
trap 'rm -rf "$dest"' EXIT
mkdir -p "$dest/home" "$dest/vendor/vrx"
cp -R src include project.json "$dest/vendor/vrx/"
rm -f "$dest/vendor/vrx/include/vrx/bake_config.h"
clean_env() {
    env -i PATH="$PATH" HOME="$dest/home" "$@"
}
(
    cd "$dest"
    clean_env bake rebuild vendor/vrx
) >&2
lib=$(find "$dest/home" -type f -path '*/lib/libvrx.a')
test -f "$lib"
test -z "$(find "$dest/home" -name libwork.a)"
# Compare the full multiset. The renderer and Work share some basenames.
find src -name '*.c' -exec basename {} \; | sed 's/$/.o/' | sort > "$dest/expected"
ar t "$lib" | sort > "$dest/members"
diff -u "$dest/expected" "$dest/members"
nm "$lib" > "$dest/symbols"
grep ' T work_compile$' "$dest/symbols" >&2
grep ' T work_free$' "$dest/symbols" >&2
if grep -E ' (ref_[[:alnum:]_]+|check_blocks|work_compile_policy|compile_comparison|schedule_classes|work_group_classes|work_class_batches)(\.|$)' "$dest/symbols" >&2; then
    exit 1
fi

# No other library, test objects or source-tree headers on the consumer link.
installed=$dest/home/bake3/include/vrx
cmp include/vrx/vrx_work.h "$installed/vrx/vrx_work.h"
clean_env cc -std=c11 -pedantic-errors -Wall -Wextra -Werror -I"$installed" \
    tests/work/consumer.c "$lib" -o "$dest/consumer"
clean_env "$dest/consumer"
sh tests/work/isolate.sh > "$dest/source.log"
clean_env sh tests/work/run.sh "$lib" > "$dest/archive.log"
cmp "$dest/source.log" "$dest/archive.log"
cat "$dest/archive.log"
