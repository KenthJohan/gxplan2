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
for symbol in work_compile work_plan_fini vrx_plan_frame_acquire vrx_plan_frame_release vrx_plan_release \
    vrx_renderer_begin_graph vrx_renderer_begin_plan vrx_frame_compile vrx_t2cmd_list_fini; do
    grep " T $symbol$" "$dest/symbols" >&2
done
if grep -E ' (work_free|vrx_(plan_acquire|plan_begin|graph_begin|graph_cancel|graph_present|frame_compile_parallel|t2cmd_list_(init|clear|free)))$' "$dest/symbols" >&2; then
    exit 1
fi
if grep -E ' (ref_[[:alnum:]_]+|check_blocks|work_compile_policy|compile_comparison|schedule_classes|work_group_classes|work_class_batches)(\.|$)' "$dest/symbols" >&2; then
    exit 1
fi

# No other library, test objects or source-tree headers on the consumer link.
installed=$dest/home/bake3/include/vrx
for header in include/vrx.h include/vrx/vrx_*.h; do
    cmp "$header" "$installed/${header#include/}"
done
clean_env cc -std=c11 -pedantic-errors -Wall -Wextra -Werror -I"$installed" \
    tests/work/consumer.c "$lib" -o "$dest/consumer"
clean_env "$dest/consumer"
sh tests/work/isolate.sh > "$dest/source.log"
clean_env sh tests/work/run.sh "$lib" > "$dest/archive.log"
cmp "$dest/source.log" "$dest/archive.log"
cat "$dest/archive.log"
