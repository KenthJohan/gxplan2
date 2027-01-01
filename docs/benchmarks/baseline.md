# Renderer baseline at 6733fa9

Use the [samples](../data/baseline-6733fa9/) from 2027-01-01 for matching
workloads on main. The files named `work-model` came from the merged commit
`6733fa97349c37768d80ded1063227f341c1ebc8`. The two builds ran in alternating
order. Only the merged side is included here. For a regression decision, rerun
the control and candidate together on the same machine.

## What was measured

Ryzen 7 7800X3D, Linux 7.3.0-27, GCC 15.3, SDL 3.5.0, Vulkan headers
1.4.357 and GeForce RTX 5080 with driver 620.85.02. The desktop shared
the device and [GPU utilization](../data/baseline-6733fa9/gpu/adapter.csv)
was 10% before collection. These runs exclude presentation, standalone
portable Work compilation and Flecs extraction scaling.

| Workload | Boundary and repetitions |
|---|---|
| [CPU controls](../data/baseline-6733fa9/cpu/percentiles.csv) | Frame begin through serial compilation, including recording and synchronization. 19 groups, 1–8 persistent producers on CPUs 0–7, `-O2`. Two runs each with compiler timers on and off, one warmup and 101 samples per group per run. [Smoke checks](../data/baseline-6733fa9/cpu/smoke.csv) cover 32 reference and optimized rows. |
| [Compact graphs](../data/baseline-6733fa9/graph/) | Logical expansion through compact schedule return. Check live order and public dependencies outside the clock. 20 shapes, CPU 4, `-O2`, four runs with one warmup and 101 trials per shape. |
| [Offscreen frames](../data/baseline-6733fa9/gpu/summary.csv) | 800×600, three slots, one renderer thread, `-O3`. 32 probes, then four runs for each of [24 VRX and four bgfx cases](../data/baseline-6733fa9/gpu/cases.txt). One cold frame and four warmups precede 101 continuous and 101 individually drained frames. |

For 10,000 unique resident inputs, the median of the four run statistics
was as follows. FPS uses consecutive GPU completion intervals, including idle
gaps. Compile time excludes one-time plan setup. P99 uses drained frames.

| Backend | Recording | Completed FPS | Median compile µs | P99 latency ms |
|---|---|---:|---:|---:|
| SDL GPU | Explicit | 548.73 | 291.43 | 2.36 |
| SDL GPU | Fresh graph | 394.14 | 955.01 | 3.12 |
| SDL GPU | Reused plan | 391.64 | 874.64 | 3.31 |
| Vulkan | Explicit | 714.14 | 291.47 | 1.90 |
| Vulkan | Fresh graph | 462.02 | 951.91 | 2.69 |
| Vulkan | Reused plan | 474.22 | 873.82 | 2.55 |

## Verify the saved runs

Run from the repository root with Bash and Python 3. The graph comparison
checks seeds, accesses, live counts and published dependencies across runs.

```bash
set -euo pipefail
base=docs/data/baseline-6733fa9
(cd "$base" && sha256sum -c SHA256SUMS)
python3 -B benchmarks/tools/vrx_percentiles.py --paired \
    "$base"/cpu/work-model-{on,off}-1.csv.gz "$base"/cpu/work-model-{on,off}-2.csv.gz | cmp - "$base/cpu/percentiles.csv"
for file in "$base"/graph/*.csv; do
    cmp <(cut -d, -f1-6 "$base/graph/work-model-1.csv") <(cut -d, -f1-6 "$file")
done
PYTHONPATH=benchmarks/external python3 -B - "$base/gpu" <<'PY'
from pathlib import Path
import sys
from specialization import replay
gpu = Path(sys.argv[1])
replay(gpu, "graphs", gpu / "cases.txt")
PY
```

## Collect matching controls

Use a fresh output directory and the [pinned dependencies](../../benchmarks/external/README.md#reproduction).
Run `taskset -c 0-7 bash benchmarks/run.sh --controls "$out/cpu"` on each revision.
For graphs use the `-DLIVE_ONLY` build in [specialization.sh](../../benchmarks/vrx/cpu/specialization.sh)
with the fixture from `74f110c` and the current renderer includes. Compare
the four `after-compact-*.csv` runs. Keep CPU affinity and timer settings matched.

For the GPU, build from each checkout with
`bash benchmarks/external/build.sh "$build" --vulkan --controls`, using
different absolute build paths. Set `VK_DRIVER_FILES` to the same ICD.
From the candidate checkout run the paired comparison and check both logs.

```bash
cases=docs/data/baseline-6733fa9/gpu/cases.txt
python3 -B benchmarks/external/paired_graphs.py "$out/paired" "$control" "$candidate" --recheck "$cases"
python3 -B benchmarks/external/specialization.py graphs "$out/paired/before" "$out/paired/after" --replay --recheck "$cases"
```
