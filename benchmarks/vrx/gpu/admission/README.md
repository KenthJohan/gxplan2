# Check whether shared costs change admission

Use the [9A.2 six-view strategy](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md#selected-controls)
on the [9A.1 workloads](../bottleneck/README.md). This is an offline
price comparison. No policy runs in the renderer.

## Request contract

The unchanged control requires six exports and every prefix overflow.
Each version belongs to one source frame even when its values recur.
In a separate application trace request all six every step. Require view
0 and offer views 1–5 in strict descending priority, all due this frame.
The application accepts a prefix in this order. Stop at the first refusal.
A missing optional export expires. Nobody reads its old color. Every
admitted draw needs the current frustum, lighting, table, command, guard,
records and flag, at age zero. No stale substitutes, cross-frame imports,
pending updates or quality changes. Compute the same input trace before
any omission. Keep both filter settings and both reader layouts separate.

For a proposed prefix of n views compile a distinct definition with
ceil(n/readers) producers. Include every declared flag as a readback
root and each admitted color as an export. Never remove the flag of
a declared prefix, even if its count is zero or its last draw expires.
If flags are independently required every frame, all producers remain
required. Do not assign their cost to an optional reader. All work for
the main camera including its visibility is required in every case.
For six readers the one enclosing frustum remains unchanged even for
the main view alone. For two readers the other frusta each serve a
secondary camera and reflection. Their update and flag are requested
together with the first reader. Keep buffers at full capacity per slot.
Rebuild all bindings in the retired slot, submit in strict phase order
and finish external observations before reusing that slot.

## Measurement and decision rule

Fix the matrix before timing. Use the original 18 backend and scene
combinations at both shader costs. Profile every prefix, regardless of
budget. For two readers also run **two and four draws with one additional
flag requested**, next to the identical draw set without that request.
The only added branch uploads one frustum, classifies, scatters and
publishes the extra overflow. No extra pixels or consumer work.
Difference the GPU start-to-first-render medians in these matched
pairs. Include transfers, dispatch dependencies and transitions.
This measures an incremental cost in context. Never charge the whole
pre-render interval. Also record changes in whole command-buffer time,
host work and uninstrumented cadence. Keep signed differences.

Audit each plan on all 11 steps and three slots against the CPU and
historical full update. Each timing process runs all shapes on three
rotating slots. Per shape warm 11 frames then use 22 consecutive frames.
No readback or per-frame idle. Use four fresh pairs per condition.
Reverse shape order for pairs 2 and 3. Alternate which process enables
the original timestamp layer so each traversal runs in both instrument
orders. Disable the layer completely in the other process. Keep host
clocks and digests identical. Compare frame-start spacings and active
host costs with and without the layer. Frame spacing is a throughput
check and includes CPU and queue effects. It is not request latency.

Use the same measurements for both estimates. For each repeat take
GPU command-buffer P50 and host active P50 (frame wall less slot wait)
as separate costs, in ns. Require both to fit 8,330,000 or 16,670,000 ns.
Keep the mandatory main view even on overrun. Prices for successive
readers are the differences between adjacent prefix costs, less the new
producer price on its first use. These increments telescope back to
the measured prefix. The independent estimate charges each optional
producer for each of its readers. The union charges it once. Price each
producer by its paired GPU delta above and the corresponding active
host delta, with a zero lower limit on charges. Neither estimate
duplicates required work. This fixes any non-additive rendering cost
in both arms. Never execute duplicated GPU work.

Replay every repeat and the median prices. For sensitivity span all
four measured prefix medians, include active host medians from both
processes and check the same budgets against median frame spacing
with and without probes. For the shared increment widen the signed
paired range at each end by the larger unchanged range of its two
measurement arms, then floor prices at zero. Thus weak signals always
include zero. Include uninstrumented host work in the host bounds.
Report signed headroom for every candidate and
the first refusal. A stable decision must agree in both orders and
at both ends of the cost ranges. A changed choice additionally
requires a positive marginal signal larger than unchanged variation
in every repeat on the deciding axis and a feasible measured prefix.
Report identical choices, changed choices and insufficient precision
separately. A trace with no optional sharing has structurally identical
estimates. Report instability in the selected prefix separately even
there. Keep unresolved cases open. This test makes no delivery claim.

## Reproduction

Use the [original dependencies](../bottleneck/README.md#reproduction),
a single RTX 5080, the NVIDIA ICD and a working X11 session. Run from the
repository root without another build or benchmark. The physical checks
use the original timestamp-capable queue and compiler configuration.

```bash
set -euo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
a=benchmarks/vrx/gpu/admission
b=benchmarks/vrx/gpu/bottleneck
o=$(mktemp -d)
mkdir "$o/checks"
record_admission_check() {
    local name=$1 status=0
    shift
    "$@" > "$o/checks/$name.log" 2>&1 || status=$?
    echo "$status" > "$o/checks/$name.status"
    return "$status"
}
record_admission_check build bash "$b/build.sh" "$o/build"
record_admission_check audit taskset -c 4-7 python3 -B "$a/collect.py" audit "$o/build" "$o/data"
record_admission_check outputs python3 -B "$a/observations.py" "$o/data"
record_admission_check smoke taskset -c 4-7 python3 -B "$a/smoke.py" "$o"
record_admission_check time taskset -c 4-7 python3 -B "$a/collect.py" time "$o/build" "$o/data"
record_admission_check report python3 -B "$a/report.py" "$o/data"
record_admission_check independent python3 -B "$a/crosscheck.py" "$o/data"
cat "$o/data/decision.csv"
```

[Build](../bottleneck/build.sh) exports `cc82332` and validates all shaders.
The original six-view CLI and optional hierarchical scan remain available.
The [profile](profile.h) adds a final traversal flag after scan 0.
[Collection](collect.py) records both file hashes and refuses changed
binaries. Audit with synchronization validation separately. The lighter
shader audits ascending plans, the heavier descending. Both have the
same outputs. Use each order's audit to check input and T2 digests on
every corresponding timed frame. The first 11 frames after switching
plans include initial attachment acquisition or retirement on three slots.
Only the next 22 enter the price. Frame start deltas use the prior start,
including the last warm start. One final drain follows all plans.

## Reading the evidence

[Observations](observations.py) checks plans against the original
9A.1 and preceding-sum 9A.2 audits. [Report](report.py) creates or
byte-compares tables, including deterministic gzip for large CSVs.
[Independent check](crosscheck.py) recovers each shape from native
pass counts and upload reservations, decomposes job costs and replays
the four repeats directly from raw timestamps. Verify archived evidence
without a GPU.

```bash
a=benchmarks/vrx/gpu/admission
d=docs/data/vrx-9a/admission
python3 -B "$a/report.py" "$d"
python3 -B "$a/crosscheck.py" "$d"
python3 -B "$a/test_admission.py" -v
```

Use ns throughout. API 0 selects SDL GPU and 1 native Vulkan. Cost 0
selects 128 rounds and 1 selects 1,408. Readers per frustum are 2 or 6.
`post` enables filtering. A view count n always means IDs 0 through n−1.
An extra producer at fixed n identifies the independent flag observation.

| Table | Contents |
|---|---|
| requests | One source cycle per scene and API. All requests expire in their own frame. Repeat the same priorities and fitted workload prices on every step. |
| windows | One row per paired plan window. GPU columns use the timing layer. Bare columns omit it. Delta is enabled minus bare. Sizes in bytes. |
| variation | Median, extrema and full range of the four unchanged repeats by shape, also for the paired observation deltas. |
| producers | Extra branch minus ordinary shape by repeat. Noise is the larger unchanged range. Prices and bounds use pre-render differences and active host differences. |
| choices | Each repeat, median and both limits for both models. Margins are budget less cost. The GPU columns in cadence rows substitute frame spacing. First refusal is zero when all fit, one on mandatory overrun. |
| decision | Median view counts, mandatory overrun, absence of optional sharing, repeat discrepancies and verdict after sensitivity checks. |

See the [report](../../../../docs/benchmarks/admission.md) for limitations.
