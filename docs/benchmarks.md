# VRX benchmarks

Use the [renderer baseline at `6733fa9`](benchmarks/baseline.md) for new comparisons.
It covers CPU recording and compilation, compact graph construction and
offscreen SDL GPU, Vulkan and bgfx runs. Keep the unchanged path as the
control for each experiment.

## Using saved samples

Use the [baseline replay commands](benchmarks/baseline.md#verify-the-saved-runs)
to validate the saved CPU, graph and GPU results without a device.
Follow the [benchmark instructions](../benchmarks/README.md) to collect fresh samples.

| Evidence kept with the code | Reason |
|---|---|
| [Current measurements](data/baseline-6733fa9/) | Compare like workloads and check raw samples against the summaries. |
| [Recording paths](benchmarks/recording-paths.md) | Compare explicit passes, fresh graphs and plan reuse with matched inputs, compiler clocks and unprobed controls. Includes a decomposition of the 23.4 losses. |
| [First-index replay](benchmarks/first-index.md) | Compare slice binding with first index on identical T2. Includes 80 pairs, both counter settings, asteroid wall costs and the mixed-draw decision. |
| [Frame admission](benchmarks/admission.md) | 9A.3 retains the original trace and both display controls for four unresolved margins. |
| [Generated command costs](benchmarks/generated-costs.md) | 10.4 keeps the prescribed pairs and four unresolved RTX cases. |
| [Command reports](data/vrx-22/native/), graph traces and parser fixtures | Check valid results and intentional faults. A fixture's milestone number identifies its format. |

The [graph window fixture](data/fixtures/graph-window.log) contains the
first 21 decompressed lines of `docs/data/vrx-85/matrix/samples.log.gz`
at `6733fa9`. The [memory checks](../benchmarks/vrx/gpu/graph/test_check.py)
alter individual fields to verify rejection. The [run checks](../benchmarks/vrx/gpu/driven/test_runs.py)
share the 9.6 traces with the strategy checks.

## Benchmark history

The [previous index](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks.md)
links the original reports, data and reproduction tools at `6733fa9`.
The [engineering findings](engineering-findings.md) and [completion records](../TODO-DONE.md)
preserve decisions and limitations. Historical links point to that snapshot.
Use the revision specified in each report for the actual experiment.

### Restore the archive

The full snapshot is available at commit `6733fa9`. From a full clone, restore
its complete tree into a fresh directory. This also supplies the matching
scripts and fixtures for the retired recording variants and historical
comparisons. The SHA-256 below covers the uncompressed Git tar archive.

```bash
set -euo pipefail
rev=6733fa97349c37768d80ded1063227f341c1ebc8
out=$(mktemp -d)
expected=77d08a371c814448e2c6154910d76ef0ce00eeabe4315eddc9314c86c7b08f52
git archive --format=tar "$rev" | sha256sum -c <(echo "$expected  -")
git worktree add --detach "$out/vrx" "$rev"
```

A separate full-history bundle was restored and checked on 2027-01-02.
The copy on the measurement host is beside the repository. From its root
use the following commands to verify and restore that copy independently.

```bash
set -euo pipefail
bundle=../gxplan2-6733fa9.bundle
echo "1a0eab910934dcf587931b161fdea8669bdf71873081f7b326f4606517aaa4fd  $bundle" | sha256sum -c -
git clone --branch work-model "$bundle" "$(mktemp -d)/vrx"
```

## Future comparisons

- Follow the [roadmap metrics](../TODO.md#performance-and-regression-tracking). Keep existing snapshots immutable. Record revision, hardware, driver, compiler flags, backend, warm-up, sample count and timing boundaries with each new snapshot.
- Match input sizes, ordering guarantees and expected output. Check correctness first. Alternate old and new builds when investigating timing changes. Record new workloads separately when no matching baseline exists.
- Retain individual post-warm-up observations for extended runs. Report median and, with sufficient samples, nearest-rank P95 and P99. Record the sample count and repeat runs to assess tail stability. The archived five-trial summaries and twelve-frame demo medians cannot establish tail latency.
- Report undefined ratios as unavailable when the denominator is zero. Keep absolute counts beside ratios so empty frames and copy-only workloads remain interpretable.
