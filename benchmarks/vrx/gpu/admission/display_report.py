"""Replay the display controls and locate the time outside each measured buffer."""
from collections import defaultdict
import csv
from datetime import datetime
import gzip
from pathlib import Path
from statistics import median
import sys
from typing import Iterator

from boundary import disputed
from display import DISPLAYS, ORIGINAL, check_audits, schedule
from collect import Run
from decide import BUDGETS, Trial, replay, span
from observations import Audit, LENGTH, samples, shapes, verify, window
from metrics import DEVICE, Result, Stats, check, table
from replay import Case, KEYS, PERIOD, Row, numbers

BUDGET = BUDGETS[0]
LAGS = (1, 2, 3, PERIOD)


def processes(path: Path, phase: str) -> Iterator[tuple[Run, list[Row]]]:
    if path == ORIGINAL and phase == "time":
        wanted = set(disputed())
        yield from ((r, rows) for r, rows in samples(path, False) if r in wanted)
        return
    with gzip.open(path/(phase+".log.gz"), "rt") as source:
        first, *blocks = source.read().split("trial=")
    check(not first, "unexpected preamble")
    for run, block in zip(disputed(), blocks, strict=True):
        tag, *lines = block.splitlines()
        check(tag == run.tag, "order "+tag)
        if run.layer or phase == "boundary":
            check(lines.pop(0) == "timestamp_device="+DEVICE, "adapter "+tag)
        header = dict(zip(KEYS[:4], run.case, strict=True), cost=1, audit=0,
                      reverse=run.reverse, plans=len(shapes(run)))
        check(numbers(lines.pop(0)) == header, tag)
        yield run, [numbers(line) for line in lines]


def gaps(host: list[Row], stamps: list[Row], start: int) -> Stats:
    # First bottom relative to the first top. The first end_interval has
    # no predecessor and carries the device clock origin.
    bottom = [stamps[0]["gpu_ns"]]
    for g in stamps[1:]:
        bottom.append(bottom[-1]+g["end_interval_ns"])
    # At nominal clock rates, the first submit entry is a lower bound
    # for the first top. A successful begin three slots later bounds
    # each bottom from above. Never subtract absolute clock epochs.
    origin = host[0]["start"]+host[0]["wall"]-host[0]["submit"]
    slack = [f["start"]+f["prepare"]+f["wait"]+f["begin"]-origin-b
             for f, b in zip(host[3:], bottom[:-3], strict=True)]
    stop = start+2*PERIOD
    leads = [bottom[i-1]-(host[i]["start"]+host[i]["wall"]-origin) for i in range(start, stop)]
    main = stamps[start:stop]
    values = [g["end_interval_ns"]-g["gpu_ns"] for g in main]
    cross = [g["gpu_ns"] <= BUDGET < g["end_interval_ns"] for g in main]
    # Compare the same 11 destinations at every lag. These differences
    # describe the observed alternation independently of budget crossings.
    changes = {f"lag{lag}": median(abs(values[i]-values[i-lag]) for i in range(PERIOD, 2*PERIOD))
               for lag in LAGS}
    return dict(gpu=median(g["gpu_ns"] for g in main),
                interval=median(g["end_interval_ns"] for g in main),
                gap=median(values), gap_min=min(values), gap_max=max(values),
                crossings=sum(cross), switches=sum(a != b for a, b in zip(cross, cross[1:])),
                min_lead=min(leads), min_slack=min(slack), **changes)


def observe(run: Run, rows: list[Row], phase: str, audits: Audit) -> tuple[Trial, Stats]:
    order = shapes(run)
    n = LENGTH*len(order)
    two = phase == "boundary" and not run.layer
    plans = window(run, rows[:n+1] if two else rows, audits[run.case, run.reverse])
    trial = {(int(p["views"]), int(p["producers"])): p for p in plans}
    host, stamps = rows[1:n+1], rows[n+1:]
    if two:
        for i, (f, g) in enumerate(zip(host, stamps, strict=True), 1):
            check(g["gpu_frame"] == i and g["gpu_ns"] > 0 and g["regions"] == 1 and
                  g["bytes"] == f["bytes"] and (i == 1 or g["end_interval_ns"] > 0)
                  and g["native_draws"] == g["indirect_calls"] == g["passes"] == f["draws"]
                  and g["native_instances"] == 0 and "pre_ns" not in g and "dispatches" not in g,
                  "two-stamp work or marker mismatch")
    main = trial[1, 1]
    result: Stats = dict(active=main["active"], cadence=main["cadence"])
    if stamps:
        result.update(gaps(host, stamps, LENGTH*order.index((1, 1))+PERIOD))
    return trial, result


def compare(main: list[Result]) -> list[Result]:
    groups: dict[tuple[int, int, str, int], dict[str, list[Result]]] = defaultdict(lambda: defaultdict(list))
    for row in main:
        group = int(row["readers"]), int(row["post"]), str(row["phase"]), int(row["stamps"])
        groups[group][str(row["display"])].append(row)
    result: list[Result] = []
    for (readers, post, phase, count), by_display in groups.items():
        check(all([s["pair"] for s in by_display[d]] == [1, 2, 3, 4]
                  for d in ("original", *DISPLAYS)), "missing pairs")
        for key in ("active", "cadence", "gpu", "interval", "gap"):
            if not count and key not in ("active", "cadence"):
                continue
            original, a, b = [[float(r[key]) for r in by_display[d]] for d in ("original", *DISPLAYS)]
            deltas = [v-u for u, v in zip(a, b, strict=True)]
            noise = max(span(a), span(b))
            result.append(dict(readers=readers, post=post, phase=phase, stamps=count, metric=key,
                               original=median(original), desktop=median(a), private=median(b),
                               delta_min=min(deltas), delta=median(deltas), delta_max=max(deltas),
                               noise=noise, direction=int(min(deltas) > noise)-int(max(deltas) < -noise)))
    return result


def activity(path: Path, phase: str) -> None:
    # Match the probe's first appearance to the process launch order.
    # A utilization sample can span several plans. Never label a GPU
    # frame with a particular client's activity.
    with (path/(phase+"-gpu.csv")).open() as source:
        device = list(csv.DictReader(source, skipinitialspace=True))
    check(bool(device) and all(r["name"] == DEVICE for r in device), "device telemetry")
    print(phase, len(device), "device samples, display states",
          sorted({r["display_active"] for r in device}))
    clients = path/(phase+"-clients.csv")
    samples_by_time: dict[str, list[dict[str, str]]] = defaultdict(list)
    with (clients.open() if clients.exists() else gzip.open(str(clients)+".gz", "rt")) as source:
        for row in csv.DictReader(source):
            samples_by_time[row["date"]+" "+row["time"]].append(row)
    probes: dict[str, list[str]] = defaultdict(list)
    positive = set()
    for when, rows in samples_by_time.items():
        for r in rows:
            if r["role"] == "probe":
                probes[r["client"]].append(when)
            elif r["sm"] != "-" and int(r["sm"]) > 0:
                positive.add(when)
    log = (path/"checks"/(phase+".log")).read_text().splitlines()
    launches = [line.split() for line in log if " stamps " in line]
    for display in DISPLAYS:
        observed = []
        for (server, run), times, launch in zip(schedule(phase), probes.values(), launches, strict=True):
            expected = 4 if run.layer else 2 if phase == "boundary" else 0
            check(launch[1:] == [server, run.tag, "reverse", str(run.reverse), "stamps", str(expected)],
                  "display or marker order")
            start = datetime.fromisoformat(launch[0]).replace(tzinfo=None)
            first = datetime.strptime(times[0], "%Y%m%d %H:%M:%S")
            check(-1 < (first-start).total_seconds() < 2, "client and launch disagree")
            if display == server:
                observed.append([t in positive for t in times])
        print(phase, display, "other positive SM samples", sum(map(sum, observed)), "of",
              sum(map(len, observed)), "with probe, in", sum(map(any, observed)), "of",
              len(observed), "processes")


def analyze(path: Path) -> None:
    audits = verify(ORIGINAL)
    check_audits(path)
    with gzip.open(ORIGINAL/"windows.csv.gz", "rt") as source:
        control = {(int(r["readers"]), int(r["post"]), int(r["pair"]),
                    int(r["views"]), int(r["producers"])): r
                   for r in csv.DictReader(source)
                   if r["api"] == "0" and r["height"] == "2160" and r["cost"] == "1"}
    main: list[Result] = []
    windows: list[Result] = []
    choices: list[Result] = []
    decisions: list[Result] = []
    for display in ("original", *DISPLAYS):
        folder = ORIGINAL if display == "original" else path/display
        series: dict[Case, list[Trial]] = defaultdict(list)
        for phase in ("time", "boundary"):
            stream = processes(folder, phase)
            for first, a in stream:
                second, b = next(stream)
                check(second == first._replace(layer=1-first.layer), "instrument order")
                case = first.case
                pair: dict[int, Trial] = {}
                for run, rows in ((first, a), (second, b)):
                    pair[run.layer], values = observe(run, rows, phase, audits)
                    count = 4 if run.layer else 2 if phase == "boundary" else 0
                    main.append(dict(display=display, phase=phase, readers=case[2], post=case[3],
                                     pair=run.pair, reverse=run.reverse, stamps=count, **values))
                for shape, detailed in pair[1].items():
                    bare = pair[0][shape]
                    ref = control[case[2], case[3], first.pair, *shape]
                    for k in ("t2", "peak", "colors", "dispatches", "bytes"):
                        check(detailed[k] == bare[k] == int(ref[k]), "changed work "+first.tag)
                    if phase == "time":
                        detailed.update(bare_active=bare["active"], bare_cadence=bare["cadence"])
                        if display != "original":
                            windows.append(dict(display=display, **detailed))
                if phase == "time":
                    series[case].append(pair[1])
        for case, trials in sorted(series.items()):
            name: Result = dict(zip(KEYS[:4], case, strict=True), cost=1, display=display)
            selected, verdict = replay(name, trials)
            if display == "original":
                check(verdict[0]["status"] == "uncertain", "unexpected archived decision")
                continue
            choices.extend(r for r in selected if r["budget"] == BUDGET)
            decisions.append(verdict[0])
    # A missing GPU observation in a bare process has no numeric value.
    for row in main:
        for key in ("gpu", "interval", "gap", "gap_min", "gap_max", "crossings", "switches",
                    "min_lead", "min_slack", *(f"lag{lag}" for lag in LAGS)):
            row.setdefault(key, "")
    comparisons = compare(main)
    for filename, records in (("main", main), ("comparison", comparisons), ("windows", windows),
                              ("choices", choices), ("decision", decisions)):
        table(path/(filename+".csv"), records)
    print(len(windows), "fresh paired plan windows,", len(choices), "choices and",
          len(decisions), "within-display verdicts")
    print("Display differences beyond variation", [r for r in comparisons if r["direction"]])
    for phase in ("time", "boundary"):
        activity(path, phase)
    for display in ("original", *DISPLAYS):
        for phase, count in (("time", 4), ("time", 0), ("boundary", 4), ("boundary", 2)):
            subset = [r for r in main if (r["display"], r["phase"], r["stamps"]) ==
                      (display, phase, count)]
            print(display, phase, count, "stamps,", len(subset), "windows above budget",
                  {k: sum(float(r[k]) > BUDGET for r in subset)
                   for k in ("gpu", "interval", "cadence") if subset[0][k] != ""})
            if count:
                print("Crossings", sum(int(r["crossings"]) for r in subset), "of", 2*PERIOD*len(subset),
                      "switches", sum(int(r["switches"]) for r in subset),
                      "minimum nominal lead and fence slack",
                      *(min(int(r[k]) for r in subset) for k in ("min_lead", "min_slack")))


if __name__ == "__main__":
    analyze(Path(sys.argv[1]))
