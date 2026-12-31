"""Recompute the matched controls from raw audit, counter and timing logs."""
from collections import defaultdict
from pathlib import Path
from statistics import median
import sys
from typing import Iterator

from cases import TABLES, VIEWS, Case, arms
from metrics import Result, Stats, check, compare, table, tails
from verify import audit, frames, groups, numbers, verify_detail


def window(c: Case, lines: list[str]) -> Stats:
    samples = frames(c, lines, False)
    first, second = numbers(lines, "drained")
    n = c.n
    steady = samples[:n]
    for phase, info in enumerate((first, second)):
        check(info["drained"] == phase and min(info["cpu"], info["drain"]) > 0 and
              sum(f["wall"] for f in samples[phase*n:(phase+1)*n])+info["drain"] <= info["elapsed"],
              "window boundary "+c.label)
    base, = numbers(lines, "base")
    if c.table:
        memory, = numbers(lines, "peak_vk")
        peak, live = memory["peak_vk"], memory["live_vk"]
        plan, scratch = 0, base["retained"]
    else:
        rss, = numbers(lines, "rss")
        retained, = numbers(lines, "retained")
        peak, live = rss["peak_vk"], retained["retained"]
        plan = numbers(lines, "plan_ns")[0]["plan_ns"]
        scratch = 3*base["scratch"]
        check(retained["stream"] >= max(f["t2"] for f in steady), "stream capacity")
    check(peak >= live > 0, "missing allocation counts")
    # These probes idle after warm-up. Never treat that gap as a frame.
    intervals = [f["end_interval_ns"] for f in steady[1:]]
    stats: Stats = dict(pair=c.pair, samples=n, setup=base["base"]+base["setup"], plan=plan,
                        host=first["elapsed"]/n, fps=n*1e9/first["elapsed"],
                        completed_fps=(n-1)*1e9/sum(intervals), interval_mean=sum(intervals)/(n-1),
                        cpu=first["cpu"]/n, drain=first["drain"], peak_vk=peak, live_vk=live,
                        retained=scratch, peak=max(f["peak"] for f in steady))
    tails(stats, "interval", intervals)
    tails(stats, "latency", [f["wall"] for f in samples[n:]])
    for field in ("prepare", "pack", "wait", "record", "compile", "submit", "pre_ns", "gpu_ns", "render_ns"):
        stats[field.removesuffix("_ns")] = median(f[field] for f in steady)
    for field in ("visible", "nonempty", "calls", "executed", "dispatch", "bytes", "copies", "t1", "t2"):
        stats[field] = sum(f[field] for f in steady)/n
    return stats


def comparisons(workload: str, api: int) -> Iterator[tuple[str, str]]:
    options = arms(workload, api)
    if workload in TABLES:
        for alt in options[1:]:
            yield "repack", alt
        if "exact" in options:
            yield "exact", "page64"
        return
    for a, b in (("plan", "single"), ("plan", "fixed"), ("single", "fixed"),
                 ("individual", "fixed"), ("fixed", "padded"), ("fixed", "counted"),
                 ("padded", "counted"), ("plan", "counted")):
        if a in options and b in options:
            yield a, b
    for arm in options:
        if arm.endswith("-h"):
            yield arm[:-2], arm


def analyze(path: Path) -> None:
    audit(path)
    verify_detail(path)
    rows: list[Result] = []
    data: dict[tuple[str, int, str], list[Stats]] = defaultdict(list)
    for c, lines in groups(path, "time"):
        result = window(c, lines)
        rows.append(dict(workload=c.workload, api=c.api, arm=c.arm, **result))
        data[c.workload, c.api, c.arm].append(result)
    pairs = [compare(dict(workload=name, api=api, a=a, b=b), data[name, api, a], data[name, api, b])
             for name in (*TABLES, *VIEWS) for api in (0, 1) for a, b in comparisons(name, api)]
    table(path/"windows.csv", rows)
    table(path/"comparisons.csv", pairs)
    print(len(rows), "windows", len(pairs), "comparisons")
    for p in pairs:
        print(p["workload"], p["api"], p["a"], p["b"], p["delivery"],
              *(round(float(p[k+"_ratio"]), 3) for k in ("fps", "completed_fps", "gpu", "latency99")))


if __name__ == "__main__":
    analyze(Path(sys.argv[1]))
