# Fix the rendering strategy

Use the unchanged `cc82332` renderer on one RTX Vulkan device, one
encoder and three slots. No policy, skipped work, occlusion test or
timed readback. A repeat is a fresh process. Keep audits separate.

## Comparisons

- Hold [9A.1](../bottleneck/README.md) fixed within each case. Test
  preceding-block sums against the in-place hierarchy. Keep a single
  command per consumer and one classification and scatter per frustum.
  Run the original cost gate separately for each scan including the
  360p negative control. Check every slot and every step against the
  CPU and archived observations. Only private block totals and the
  commands that implement the scan can differ.
- Use [table and visibility controls](../driven/README.md) separately.
  Compare static reuse, full copies, exact runs and 64-record pages
  with repacking at the same edit trace. Charge edits and updates to
  the frame. Compare CPU instancing on a plan with GPU single on
  populated, sparse and known ranges. Compare individual, fixed,
  compact padded and supported counted runs with identical packed
  geometry, order, frusta and slot limits. Keep the two view clears
  and loads even with no visible draws.

## Decision rule

Compare four matched rounds in both orders separately per workload,
backend and shader cost. Use mean consecutive GPU completion spacing
including queue gaps and wall time per frame through drain. For each
metric require all four paired savings to exceed the larger full
unchanged range across either arm to call a repeatable win. Report
reversals and inconclusive results. Keep the existing applicable control
when inconclusive. Apply the same range check to regressions in P95
and P99 before claiming a latency benefit. A throughput choice alone
does not qualify a latency claim. Use the [original four tests](../bottleneck/README.md#decision-rule)
for GPU sensitivity, independently of any strategy win.

## Protocol

[Cases](cases.py) fixes the matrix before collection. Each backend uses
the same physical device and CPU affinity. For six views, alternate scan
order every pair inside the original AB BA BA AB cost order. For the other
controls use forward, reverse, reverse, forward arm order and reverse the
workload traversal for the second half. Use separate processes throughout.

| Probe | Untimed checks | Timing |
|---|---|---|
| Six views | 11 steps × three slots, full device buffers and images with both shader costs and scans | 22 warm, 132 continuous, drain once. The last warm completion supplies the first interval. |
| 100k transforms | Repack against each policy. Check payload and instance records. Compare full RGBA sequences and the original six-frame digest. Six static frames cover all slots. For edits check all 264 steps. | Six warm, 129 continuous, 129 individually drained. Steps continue through both windows. |
| Two views | Twelve full frames, all four steps in each slot. Verify payloads, masks, guarded records, command arrays and flags where present. Reconstruct the RGBA sequence independently. | Six warm, then 257 continuous and 257 individually drained. Use 997 each on the sparse packed cases. Restart the four-step trace in each window. |

The last two probes idle before each window. Drop the leading interval
after that gap. This leaves 128, 256 or 996 consecutive spacings, including
whole cycles for moving frusta. Use all timed frames for the wall clock
through drain. In the table case the application uses the same edit loop
on both arms, including the per-destination history count. The table
clock encloses that loop in the window. Add its separate preparation to
the inner per-frame wall clock when measuring drained latency.

The visibility timing layer excludes per-draw probes. The corresponding
nine-frame continuous and drained counter windows check physical calls
and capacities independently on the same executable. Use the original
four-dispatch producer there. The detailed markers assume four dispatches.
Audit the hierarchy in its own image process and verify all six dispatches
in its light windows. Compacted command counts follow from checked buffers
and enabled Vulkan behavior. They are not hardware execution counters.

## Reproduction

Run at repository root on the [measurement host](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/strategy.md#method)
with the [9A.1 dependencies](../bottleneck/README.md#reproduction).
Both builds export the original renderer and instrumentation from Git.
Use only one driver. Keep other builds and timings off the host.

```bash
set -euo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
b=benchmarks/vrx/gpu/bottleneck
s=benchmarks/vrx/gpu/strategy
o=$(mktemp -d)
record_strategy_check() {
    local name=$1 status=0
    shift
    "$@" > "$o/$name.log" 2>&1 || status=$?
    echo "$status" > "$o/$name.status"
    return "$status"
}
record_strategy_check build-scan bash "$b/build.sh" "$o/scan"
record_strategy_check build-side bash "$s/build.sh" "$o/side"
for phase in audit time; do
    record_strategy_check "scan-$phase" taskset -c 4-7 python3 -B "$b/run.py" --scans "$phase" "$o/scan" "$o/dynamic"
done
record_strategy_check replay-scan python3 -B "$s/scans.py" "$o/dynamic"
for phase in audit detail time; do
    record_strategy_check "matched-$phase" taskset -c 4-7 python3 -B "$s/collect.py" "$phase" "$o/side" "$o/matched"
done
record_strategy_check replay-side python3 -B "$s/report.py" "$o/matched"
```

The [collector](collect.py) hashes executables and layers before audits
and requires the same build before timing. Use the two compressed raw
logs per scan and all three matched logs. Preserve hashes, progress and
exit codes separately. The [checks](verify.py) use the
[9.6 table and view references](../../../../docs/data/vrx-9/integrated/confirm/)
and [six-view reader](../bottleneck/replay.py). Use a fresh directory
for any rerun. Replay saved samples from the root without a GPU.

```bash
s=benchmarks/vrx/gpu/strategy
a=docs/data/vrx-9a/strategy
python3 -B "$s/scans.py" "$a/dynamic"
python3 -B "$s/report.py" "$a/matched"
python3 -B "$s/crosscheck.py" "$a"
python3 -B "$s/test_report.py"
```

## Reading the results

[Scan replay](scans.py) checks historical observations and reruns the
four-metric bottleneck decision per scan. [Matched replay](report.py)
verifies both timing boundaries, slots, device work and transfers.
Both write or byte-compare windows and [comparisons](metrics.py).
The [independent calculation](crosscheck.py) reads only timestamps,
elapsed clocks and saved CSVs to recheck rates, ranges and decisions.
Large CSVs use deterministic gzip. API 0 is SDL GPU and 1 is native
Vulkan. Cost 0 is 128 rounds and 1 is 1,408. Times are ns. Sizes are
bytes. Counts and bytes per frame in matched windows are means.
GPU and host phases are medians, CPU is mean process time per frame.
The slot fence wait has been subtracted from record or begin.
`peak` is peak occupied VRX working storage. `peak_vk` and `live_vk`
track Vulkan allocations. `retained` is the table payload plus CPU
generations or the visibility scratch for three slots. These overlap
other totals. Do not sum them.

`fps` measures wall rate and `completed_fps` uses completion intervals.
`interval95/99` measure delivery spacing. `latency50/95/99` measure
individual drains on matched controls. For six views they bound latency
from preparation start to the next successful begin on that slot
(129 observations per window). No display participates. Comparisons
report median paired B/A ratios and A−B time savings. For six views
A is preceding and B hierarchical. A direction of 1 favors B, −1
favors A, and 0 is inconclusive. The `delivery` decision requires
agreement on wall and mean interval. The `-h` suffix selects a hierarchy
instead of preceding-block sums on the other GPU producers.
