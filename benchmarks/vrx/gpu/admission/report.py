"""Reconstruct the physical jobs, cost envelopes and both fixed-budget choices."""
from collections import Counter, defaultdict
import csv
from pathlib import Path
from statistics import median
import sys
from typing import Iterator

from collect import ROOT
from decide import Trial, marginal, replay, span
from observations import Audit, Shape, samples, verify, window
from metrics import Result, Stats, check, table
from replay import Case, KEYS, PERIOD


def requests(audits: Audit) -> list[Result]:
    # All requests expire in their own frame. Repeat this cycle unchanged
    # at both shader costs, both budgets and for every pricing method.
    rows: list[Result] = []
    for (case, reverse), observations in audits.items():
        if reverse:
            continue
        for step in range(PERIOD):
            rows.append(dict(zip(KEYS[:4], case, strict=True), step=step, due=step, max_age=0,
                             input=observations[step]["input"], required=0, priority="1>2>3>4>5"))
    return rows


def matched(path: Path, audits: Audit) -> Iterator[tuple[Result, list[Trial]]]:
    reference: dict[Case, tuple[int, int]] = {}
    with (ROOT/"docs/data/vrx-9a/bottleneck/windows.csv").open() as source:
        for record in csv.DictReader(source):
            reference[int(record["api"]), int(record["height"]), int(record["readers"]),
                      int(record["post"])] = (int(record["t2"]), int(record["peak"]))
    series: dict[tuple[Case, int], list[Trial]] = defaultdict(list)
    stream = samples(path, False)
    for first, a in stream:
        second, b = next(stream)
        check(first._replace(layer=1-first.layer) == second, "instrumentation order")
        tag, case = first.tag, first.case
        audit = audits[case, first.reverse]
        on = window(first if first.layer else second, a if first.layer else b, audit)
        off = window(second if first.layer else first, b if first.layer else a, audit)
        group: Trial = {}
        for detailed, bare in zip(on, off, strict=True):
            for key in ("views", "producers", "t2", "peak", "colors", "dispatches", "bytes"):
                check(detailed[key] == bare[key], "instrumented work "+tag)
            shape = int(detailed["views"]), int(detailed["producers"])
            if shape[0] == 6:
                check((detailed["t2"], detailed["peak"]) == reference[case], "changed control "+tag)
            detailed.update(bare_active=bare["active"], bare_cadence=bare["cadence"],
                            delta_active=detailed["active"]-bare["active"],
                            delta_cadence=detailed["cadence"]-bare["cadence"])
            group[shape] = detailed
        series[case, first.cost].append(group)
    for (case, cost), trials in sorted(series.items()):
        check([t[1, 1]["pair"] for t in trials] == [1, 2, 3, 4], "incomplete comparisons")
        name: Result = dict(zip(KEYS[:4], case, strict=True), cost=cost)
        yield name, trials


def variation(name: Result, shape: Shape, data: list[Stats]) -> Result:
    result = dict(name, views=shape[0], producers=shape[1])
    for key in ("gpu", "pre", "active", "bare_active", "cadence", "bare_cadence",
                "end_interval", "delta_active", "delta_cadence"):
        values = [row[key] for row in data]
        result.update({key: median(values), key+"_min": min(values), key+"_max": max(values),
                       key+"_range": span(values)})
    return result


def incremental(name: Result, p: int, trials: list[Trial]) -> Result:
    n = 2*p
    a = [t[n, p] for t in trials]
    b = [t[n, p+1] for t in trials]
    row = dict(name, producer=p, views=n)
    for key in ("pre", "generation", "gpu", "active", "bare_active", "cadence", "bare_cadence"):
        x, y = [s[key] for s in a], [s[key] for s in b]
        deltas = [v-u for u, v in zip(x, y, strict=True)]
        for i, d in enumerate(deltas, 1):
            row[key+str(i)] = d
        row.update({key: median(deltas), key+"_noise": max(span(x), span(y))})
    for key, other in (("pre", ""), ("active", "bare_active")):
        price = marginal(a, b, key, other)
        row.update({key+"_price": median(price.repeats), key+"_low": price.low,
                    key+"_high": price.high})
    return row


def analyze(path: Path) -> None:
    audits = verify(path)
    windows: list[Result] = []
    ranges, increments, choices, decisions = [], [], [], []
    for name, trials in matched(path, audits):
        for shape in sorted(trials[0]):
            data = [t[shape] for t in trials]
            windows.extend(dict(s) for s in data)
            ranges.append(variation(name, shape, data))
        for p in range(1, 6//int(name["readers"])):
            increments.append(incremental(name, p, trials))
        selected, verdict = replay(name, trials)
        choices.extend(selected)
        decisions.extend(verdict)
    for filename, rows in (("requests", requests(audits)), ("windows", windows), ("variation", ranges),
                           ("producers", increments), ("choices", choices), ("decision", decisions)):
        table(path/(filename+".csv"), rows)
    print(len(windows), "paired windows,", len(increments), "optional producer estimates,",
          len(decisions), "decisions", dict(Counter(d["status"] for d in decisions)))


if __name__ == "__main__":
    analyze(Path(sys.argv[1]))
