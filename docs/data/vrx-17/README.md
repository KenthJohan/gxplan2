# Work integration checks

Verified 2027-01-01 on x86-64 Linux against `0d3da52`. GCC 15.3 and
Clang 19.1 compiled the C11 tests. Renderer tests used GCC, SDL 3.5.0
and Vulkan 1.4.357 headers. No GPU execution or timings.

Each row records the common output before and after integration. We compared
the complete files with `cmp`. [Digests](outputs.sha256) cover uncompressed bytes.

| Output | Observations |
|---|---|
| [Work](work.log) | Ten reference groups, 7,011 compiler comparisons, 16 detected plan faults and 54,253 partition cases |
| [Portable](portable.log.gz) | 955 graph and 35 plan projections, including rejection diagnostics, plus the portable assertions |
| [Models](models.log) | Pass adjacency, lifetimes and view edits |
| [Compiler commands](equivalence.log.gz) | 312 production, 402 early grouping and 456 recording choice streams, 88 expected rejections per build |
| [Vulkan recording](vulkan-commands.log.gz) | Same compiler cases, 12 supported indexed runs and 12 rejected before replay per build, including fault checks |

## Reproduce the comparison

Run from the repository root with the baseline revision available.
Each tree uses its own runner. The [isolated C11 test](../../../vendor/vrx/tests/work/isolate.sh)
exports only the portable module. The [archive test](../../../vendor/vrx/tests/archive.sh)
separately builds VRX in a fresh Bake home and runs a Work application.
The last check runs the [full headless suite](renderer.log) on the integrated tree.

```bash
set -euo pipefail
out=$(mktemp -d)
mkdir "$out"/{base,before,after}
git archive 0d3da52 vendor | tar -xf - -C "$out/base"
checks() (
    cd "$1"
    sh "$2/run.sh" > "$3/work.log"
    CC=clang-19 sh "$2/run.sh" | cmp - "$3/work.log"
    for suite in portable models equivalence vulkan-commands; do
        VRX_TRACE_PROJECTIONS=1 bash vendor/vrx/tests/run.sh "--$suite" > "$3/$suite.log" 2>&1
    done
)
checks "$out/base" vendor/work/tests "$out/before"
checks "$PWD" vendor/vrx/tests/work "$out/after"
CC=clang-19 sh vendor/vrx/tests/work/isolate.sh | cmp - "$out/after/work.log"
sh vendor/vrx/tests/archive.sh | cmp - "$out/after/work.log"
diff -qr "$out/before" "$out/after"
(cd "$out/after" && sha256sum -c "$OLDPWD/docs/data/vrx-17/outputs.sha256")
bash vendor/vrx/tests/run.sh > "$out/renderer.log"
cmp "$out/renderer.log" docs/data/vrx-17/renderer.log
```

## Build boundaries

The initial two-project layout passed the behavioral comparison but left
the compiler outside the VRX archive. The corrected check requires one
[project](../../../vendor/vrx/project.json), its installed header and a
working link against `libvrx.a` alone. See the [build and link results](archive.txt).

- A clean `bake rebuild -r` with an empty home, no generated headers and
  no caches built VRX. Building the full library requires the rendering
  SDK headers. The archive contained all 45 production objects, including
  the four [Work sources](../../../vendor/vrx/src/work/). No reference or
  contiguity test code was linked into the library.
- The four compiler dependency files under `.bake` list only
  `src/work/` and `include/vrx/vrx_work.h`. Only graph analysis in the
  renderer includes the private traversal. From `vendor/vrx/`,
  `cc -std=c11 -Iinclude -M src/work/*.c tests/work/*.c` also showed no
  renderer, SDL, Vulkan or Flecs headers in the independent builds.
- The [consumer](../../../vendor/vrx/tests/work/consumer.c) compiled with
  the installed `<vrx/vrx_work.h>` and again with `<vrx.h>`. Both binaries
  ran a one-operation plan. Their only dynamic dependency was `libc.so.6`.
  The isolated module needs only a C11 compiler and the standard library.
- Graph and plan tests linked against the archive reproduced all 990
  projections. After supplying Flecs, individual `bake rebuild` calls
  passed for all five examples, `benchmarks/flecs` and
  `benchmarks/vrx/gpu/smoke`. These were build checks only.
- The [specialization comparison](../../../benchmarks/vrx/cpu/specialization.sh)
  uses the same production fixture on both sides. The control at `3584321`
  predates the two private variants. Production command, graph and plan
  results matched. The headless comparisons above also cover both variants.
  The [source check](../../../benchmarks/tools/check-specialization.sh)
  accounts for file moves, includes and API documentation relative to
  `cc82332`. The current and pinned build paths were checked without timings.
