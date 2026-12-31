"""Check both scans against the immutable 9A.1 trial stream and its decision rule."""
from collections import defaultdict
from pathlib import Path
import sys

import metrics

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"bottleneck"))
import replay as control

REFERENCE = Path(__file__).resolve().parents[4]/"docs/data/vrx-9a/bottleneck"


def observations(rows: list[control.Row]) -> list[control.Row]:
    return [{k: v for k, v in row.items() if k != "commands"} for row in rows]


def latency(rows: list[control.Row]) -> list[int]:
    # The next begin on this slot proves completion. Omit the last
    # three submissions whose only remaining observation is final drain.
    frames = rows[1+control.WARM:1+control.WARM+control.SAMPLES]
    for first, second in zip(frames, frames[1:]):
        metrics.check(first["start"] + first["wall"] <= second["start"], "overlapping host frames")
    return [b["start"] + b["prepare"] + b["wait"] + b["begin"] - a["start"]
            for a, b in zip(frames, frames[3:])]


def analyze(dest: Path) -> None:
    reference = control.verify_audits(REFERENCE)
    windows: list[metrics.Result] = []
    decisions: list[metrics.Result] = []
    by_cost: dict[tuple[control.Case, int, str], list[metrics.Stats]] = defaultdict(list)
    for scan in ("preceding", "hierarchy"):
        path = dest/scan
        audits = control.verify_audits(path)
        controls: dict[control.Case, list[control.Row]] = {}
        by_case: dict[control.Case, list[control.Stats]] = defaultdict(list)
        for case in control.CASES:
            metrics.check(observations(audits[case]) == observations(reference[case]), "changed outputs")
        old = control.groups(REFERENCE, False, metrics.DEVICE)
        new = control.groups(path, False, metrics.DEVICE)
        for (trial, rows), (baseline, original) in zip(new, old, strict=True):
            cost = trial[4]
            case = trial[:4]
            metrics.check(trial == baseline, "changed trials")
            if scan == "preceding":
                metrics.check(audits[case] == reference[case], "changed audit commands")
                for now, then in zip(rows[1:], original[1:], strict=True):
                    for key in ("commands", "t1", "t2", "peak", "input"):
                        metrics.check(now.get(key) == then.get(key), f"9A.1 changed {key}")
            window = control.window(trial, rows, audits[case], controls, scan == "hierarchy")
            by_case[case].append(window)
            metrics.check(rows[0]["peak_vk"] >= rows[0]["live_vk"] > 0, "missing allocations")
            stats: metrics.Stats = dict(window)
            stats.update(completed_fps=1e9/window["interval_mean"], live_vk=rows[0]["live_vk"],
                         peak_vk=rows[0]["peak_vk"], colors=rows[control.WARM+1]["retained"])
            metrics.tails(stats, "latency", latency(rows))
            by_cost[case, cost, scan].append(stats)
            windows.append(dict(scan=scan, **stats))
        for case in control.CASES:
            decisions.append(dict(scan=scan, **control.evaluate(case, by_case[case])))
    pairs = [metrics.compare(dict(zip(control.KEYS[:4], case), cost=cost),
                             by_cost[case, cost, "preceding"], by_cost[case, cost, "hierarchy"])
             for case in control.CASES for cost in (0, 1)]
    metrics.table(dest/"windows.csv", windows)
    metrics.table(dest/"bottleneck.csv", decisions)
    metrics.table(dest/"comparisons.csv", pairs)
    for scan in ("preceding", "hierarchy"):
        failed = [d for d in decisions if d["scan"] == scan and
                  not d["cpu_bound" if d["height"] == 360 else "gpu_bound"]]
        print(scan, "failed bottleneck checks", failed)
    print(len(windows), "windows;", sum(p["delivery"] == 1 for p in pairs), "hierarchy wins;",
          sum(p["delivery"] == -1 for p in pairs), "preceding wins")


if __name__ == "__main__":
    analyze(Path(sys.argv[1]))
