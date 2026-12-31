"""Verify every physical prefix before using any costs."""
import gzip
from pathlib import Path
from statistics import median
import sys
from typing import Iterator

from collect import ROOT, Run, runs
from metrics import DEVICE, Stats, check
from replay import KEYS, PERIOD, PHASES, Case, Row, numbers, verify_audits

LENGTH = 3 * PERIOD
Shape = tuple[int, int]
Audit = dict[tuple[Case, int], list[Row]]


def shapes(run: Run) -> list[Shape]:
    readers = run.case[2]
    choices = [(n, 1 + (n-1)//readers) for n in range(1, 7)]
    if readers == 2:
        choices.extend([(2, 2), (4, 3)])
    return sorted(choices, reverse=bool(run.reverse))


def samples(path: Path, audit: bool) -> Iterator[tuple[Run, list[Row]]]:
    name = "audit" if audit else "time"
    with gzip.open(path/(name+".log.gz"), "rt") as source:
        first, *parts = source.read().split("trial=")
    check(first == "", "unexpected preamble")
    for run, part in zip(runs(audit), parts, strict=True):
        tag, *lines = part.splitlines()
        check(tag == run.tag, "order "+tag)
        if run.layer:
            check(lines.pop(0) == "timestamp_device="+DEVICE, "adapter "+tag)
        header = numbers(lines.pop(0))
        check(header == dict(zip(KEYS[:4], run.case, strict=True), cost=run.cost,
                             audit=int(audit), reverse=run.reverse, plans=len(shapes(run))), tag)
        yield run, [numbers(line) for line in lines]


def verify_plan(rows: list[Row], reference: list[Row], shape: Shape) -> None:
    views, producers = shape
    check(rows[0] == dict(views=views, producers=producers), "wrong plan")
    exclude = {"commands", *(f"image{i}" for i in range(views, 6)),
               *(f"{name}{p}" for p in range(producers, 3) for name in ("count", "mask", "records"))}
    for actual, control in zip(rows[1:], reference, strict=True):
        expected = {k: v for k, v in control.items() if k not in exclude}
        check(expected == {k: v for k, v in actual.items() if k != "commands"},
              f"output mismatch {shape} {actual}")
        check(actual["commands"] > 0, "missing commands")


def verify(path: Path) -> Audit:
    data = ROOT/"docs/data/vrx-9a"
    original = verify_audits(data/"bottleneck")
    check(original == verify_audits(data/"strategy/dynamic/preceding"), "reference disagreement")
    commands: Audit = {}
    images = 0
    for run, rows in samples(path, True):
        trace = []
        check(len(rows) == (LENGTH+1)*len(shapes(run)), "audit length")
        for j, shape in enumerate(shapes(run)):
            block = rows[j*(LENGTH+1):(j+1)*(LENGTH+1)]
            verify_plan(block, original[run.case], shape)
            images += shape[0]*LENGTH
            trace.extend(block[1:])
        commands[run.case, run.reverse] = trace
    print(len(commands), "processes,", sum(map(len, commands.values())), "frames,", images,
          "complete images match 9A.1 and 9A.2")
    return commands


def window(run: Run, rows: list[Row], audit: list[Row]) -> list[Stats]:
    api, height, readers, post = run.case
    n = LENGTH*len(shapes(run))
    check(len(rows) == 1+n*(1+run.layer) and len(audit) == n, "missing samples "+run.tag)
    total, frames, stamps = rows[0], rows[1:n+1], rows[n+1:]
    check(total["drain"] > 0 and total["cpu"] > 0 and
          total["elapsed"] >= frames[-1]["start"] + frames[-1]["wall"] - frames[0]["start"]
          + total["drain"], "process clocks")
    colors = [0]*3
    windows: list[Stats] = []
    for j, (views, producers) in enumerate(shapes(run)):
        begin, end = j*LENGTH, (j+1)*LENGTH
        dispatches = 3+post+2*producers
        size = 32768+112*producers
        for i in range(begin, end):
            f = frames[i]
            colors[i % 3] = (views+3)*height*(height*16//9)
            check((f["frame"], f["slot"], f["step"]) == (i, i % 3, i % PERIOD)
                  and f["input"] == audit[i]["input"] and f["commands"] == audit[i]["commands"],
                  f"unaudited command {run.tag} frame {i}")
            check(f["wall"] == sum(f[k] for k in PHASES) and (f["wait"] > 0) == (i >= 3)
                  and min(f[k] for k in ("prepare", "record", "compile", "submit")) > 0
                  and (not i or f["start"] >= frames[i-1]["start"]+frames[i-1]["wall"]), "host clocks")
            check(f["draws"] == views and f["dispatch"] == dispatches and
                  f["live"] == views+dispatches and f["copies"] == 1 and f["bytes"] == size
                  and f["requests"] == 1+producers and f["t1"] == views*120 and f["t2"] > 0
                  and f["peak"] >= size and f["retained"] == sum(colors), f"work {run.tag} frame {i}")
            if run.layer:
                g = stamps[i]
                check(g["gpu_frame"] == i+1 and g["regions"] == 1 and g["bytes"] == size and
                      g["native_draws"] == g["indirect_calls"] == g["passes"] == views and
                      g["native_instances"] == 0 and g["dispatches"] == dispatches, "native work")
                check(0 < g["generation_ns"] <= g["pre_ns"] and g["render_ns"] > 0
                      and abs(g["gpu_ns"]-g["pre_ns"]-g["render_ns"]) <= 1
                      and (not i or g["end_interval_ns"] > 0), "timestamp")
        start = begin+PERIOD
        host = frames[start:end]
        gpu = stamps[start:end]
        result: Stats = dict(api=api, height=height, readers=readers, post=post, cost=run.cost,
                      pair=run.pair, layer=run.layer, reverse=run.reverse, views=views,
                      producers=producers, draws=views, dispatches=dispatches, bytes=size,
                      t2=host[0]["t2"], peak=host[0]["peak"], colors=host[0]["retained"])
        result.update(active=median(f["wall"]-f["wait"] for f in host),
                      cadence=median(frames[i]["start"]-frames[i-1]["start"] for i in range(start, end)))
        for key in ("pre", "generation", "gpu", "render", "end_interval"):
            if gpu:
                result[key] = median(g[key+"_ns"] for g in gpu)
        windows.append(result)
    return windows


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
