# Heavy SDL 4K display control

Follow up only the four [open cases](../../../../docs/benchmarks/admission.md#unresolved-mandatory-cost)
at 8,330,000 ns. Keep the [requests, plans and rule](README.md#measurement-and-decision-rule)
and replay the archived matrix first. Do not pool processes across environments.
The original 68 stable decisions stand.

## What this tests

Vary the X server used for SDL's hidden window. Compare the desktop and a
private Xvfb server with the **same RTX**. A separate X server controls
which display the client connects to. It cannot remove other clients from
the adapter. Record display activity, clocks and per-process utilization.
Missing utilization is unknown. A client with allocated memory may be
idle. Coarse utilization does not attribute an individual timestamp gap.
For a test without competing desktop work, repeat on the same RTX with
the desktop absent or served by another GPU and verify the client list.
Keep the margins open without that control.

Use the unchanged probe, shaders and four-stamp layer. Match the archived
binary hashes, including assertion paths. Audit both plan orders against
the original observations on each display before timing. Use the original
light ascending and heavy descending audits. Time only heavy shading, all
prefixes and both flag controls where applicable. Keep CPUs 4–7, the
NVIDIA ICD, SDL X11, three slots, 11 warm and 22 measured frames per plan.
No timed readback. The experimental unit is a fresh process.

Keep the four [original pairs](collect.py) in each environment. For each
case run the complete pair first on the desktop in rounds 1 and 2, first
on the private display in rounds 3 and 4. Each display goes first with
both traversals and both instrument orders. Run the four versus two
stamp diagnostic separately in the same order. Only four versus zero
stamps supplies admission prices. Keep both active host bounds, both
host spacing bounds, signed producer differences and their original
variation limits. Require agreement on both the selected prefix and
mandatory overrun in both estimates across repeats and bounds.

For each measured frame subtract its GPU duration from its consecutive
bottom interval **before** summarizing. Count crossings of the fixed
budget and report gap sequences, including the last warm predecessor.
Keep GPU duration, completion spacing and host start spacing separate.
Completion spacing diagnoses the boundary and cannot replace a price.
Neither it nor slot retirement measures request latency. For a display
effect compare like settings across both orders. Require a consistent
direction beyond the larger within-display range of the four window
medians. This diagnostic cannot relax the admission rule or qualify a
policy comparison.

## Reproduction

Use the [original dependencies](../bottleneck/README.md#reproduction),
Xvfb, xauth, taskset, setsid and NVIDIA's `nvidia-smi pmon` on GPU 0. Start in
the desktop X session with access to the RTX. Use the shell setup through
the definition of `record_admission_check` in the [original instructions](README.md#reproduction)
with a **fresh** `o`. Run serially. The compiler option maps only paths in
macros such as assertion messages. The original build location need not
exist. Compare hashes before using either timing layer.

```bash
d=docs/data/vrx-9a/admission
baseline=/tmp/vrx9a3.fbLThVOI/build
sha256sum -c "$d/checks/protocol.sha256"
record_admission_check original python3 -B "$a/report.py" "$d"
record_admission_check independent python3 -B "$a/crosscheck.py" "$d"
record_admission_check markers python3 -B "$a/boundary.py" "$d"
sed "s|^flags=(|flags=(-fmacro-prefix-map=$o/pinned=$baseline |" "$b/build.sh" > "$o/pinned.sh"
record_admission_check pinned bash "$o/pinned.sh" "$o/pinned"
cmp "$o/checks/pinned.log" "$d/checks/build.log"
mkdir "$o/two-stamps"
cp "$o/pinned"/{probe,vrx_timing.json} "$o/two-stamps"
record_admission_check two-build cc -std=gnu11 -O3 -Wall -Wextra -Werror -pthread \
    -DVRX_BENCH_SCALING -DVRX_BENCH_EXTERNAL -fPIC -shared \
    "-fmacro-prefix-map=$o/pinned=$baseline" "$o/pinned/benchmarks/support/gpu/vrx_gpu_time.c" -o "$o/two-stamps/timing.so"
record_admission_check audit taskset -c 4-7 python3 -B "$a/display.py" audit "$o/pinned" "$o/data"
record_admission_check time bash "$a/display_time.sh" "$o" time
record_admission_check boundary bash "$a/display_time.sh" "$o" boundary
mkdir "$o/data/checks"
cp "$o/checks"/{time,boundary}.log "$o/data/checks"
record_admission_check report python3 -B "$a/display_report.py" "$o/data"
```

[Collection](display.py) uses a fresh `xvfb-run -a` server per private
process. Record physical connector status by GPU and check `xrandr --current`
on both displays. [Monitoring](display_time.sh) runs on CPUs 0–3 in
both arms. It keeps device samples and each client's utilization fields
at one-second resolution, assigning local IDs and omitting unrelated
command names. A dash means unavailable. Save the check logs and exit
statuses separately. Retain the compressed probe logs and verify the
[CSV size and compression rule](../../../../AGENTS.md#vrx-benchmark-retention)
before committing. The reader accepts plain and gzip client tables.

## Replay without a GPU

```bash
a=benchmarks/vrx/gpu/admission
python3 -B "$a/display_report.py" docs/data/vrx-9a/display
python3 -B -m unittest discover -s "$a" -v
```

[Analysis](display_report.py) checks the fresh audits byte for byte
against their archived counterparts. It applies the original frame and
physical work checks, then calls [the original decision rule](decide.py)
and retains only the 8.33 ms rows. [Tests](test_display.py) also recover
prices through the first refusal directly from frames. Times are ns.

| Table | Meaning |
|---|---|
| `main` | One row per main-view window, including the archived controls. Bare processes have no GPU values. `switches` counts changes in the duration-fits-but-interval-exceeds condition between adjacent measured frames. |
| `comparison` | Medians of the four window medians. Paired changes are private minus desktop. Positive or negative direction requires all four changes to clear the larger unchanged range. |
| `windows` | Four-stamp and bare prices per plan, including both matched extra flags. |
| `choices`, `decision` | [Original columns](README.md#reading-the-evidence), grouped by display. Verdicts apply within that series only. |
| `*-gpu`, `*-clients` | Device and per-process observations during each timing series. Check launch order in the corresponding log. |

To describe alternation independently of budget crossings, use each
frame of the second measured cycle. Take the absolute change in the
gap from one, two, three or eleven frames earlier, then the median of
the eleven changes at each lag. Three returns to the same slot and
eleven to the same scene step. These exploratory columns in `main`
do not enter the decision.

For a diagnostic of host supply, take the earliest possible first GPU
top as the entry to the first submit call. Add the first duration and
successive bottom intervals at nominal rates, skipping the initial
interval without a predecessor. For each measured main frame subtract
the host submit return from the preceding bottom's lower bound
(`min_lead` gives the minimum). Check each available bottom against the
return from plan begin three frames later, after its slot fence
(`min_slack` gives the minimum upper bound minus lower bound). Positive
lead with consistent bounds argues against late application submission.
This compares elapsed times under a rate assumption. It gives no
calibrated cross-clock timestamps or driver scheduling information.
