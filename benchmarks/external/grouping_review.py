"""Recompute the 9B contrasts from individual frames, independently of the runners."""
import csv
import gzip
from itertools import combinations, permutations
from pathlib import Path
from statistics import median
from typing import NamedTuple

DATA = Path("docs/data")
OLD = DATA / "vrx-9b2"
REVIEW = DATA / "vrx-9b"
METHODS = ("ordinary", "staged", "linear", "compact", "mesh", "runs", "bins")


class Window(NamedTuple):
    stats: dict[str, float]
    work: dict[str, tuple[int, ...]]


Windows = dict[tuple[int, str], Window]


def partitions() -> None:
    # Generate witnesses first. A permutation admits every subset of its
    # forward edges and every division into consecutive nonempty blocks.
    print("vertices, graph/order pairs, contiguous orders, feasible graph/partition pairs")
    for n in range(1, 6):
        seen: set[tuple[tuple[tuple[int, int], ...], tuple[int, ...]]] = set()
        orders = contiguous = 0
        for p in permutations(range(n)):
            edges = [(i, j) for i, j in combinations(range(n), 2) if p.index(i) < p.index(j)]
            blocks = set()
            for cuts in range(1 << (n - 1)):
                parts = [0]
                for i, v in enumerate(p):
                    if i and cuts >> (i - 1) & 1:
                        parts.append(0)
                    parts[-1] |= 1 << v
                blocks.add(tuple(sorted(parts)))
            for mask in range(1 << len(edges)):
                graph = tuple(e for i, e in enumerate(edges) if mask >> i & 1)
                seen.update((graph, b) for b in blocks)
                orders += 1
                contiguous += len(blocks)
        print(n, orders, contiguous, len(seen))


def numbers(line: str) -> dict[str, int]:
    return {k: int(v) for k, v in (pair.split("=") for pair in line.split())}


def windows(path: Path) -> Windows:
    # Each timed process writes all host observations, then all device observations.
    result: Windows = {}
    with gzip.open(path, "rt") as lines:
        for line in lines:
            if not line.startswith(("case=time-", "case=light-")):
                continue
            phase, run, name = line.strip().split("-", 2)
            key = int(run), name
            device = next(lines).strip()
            if key in result or device != "timestamp_device=NVIDIA GeForce RTX 5080":
                raise ValueError((path, line, device))
            setup = numbers(next(lines))
            cpu = [numbers(next(lines)) for _ in range(207)]
            gpu = [numbers(next(lines)) for _ in range(207)]
            for i, (f, g) in enumerate(zip(cpu, gpu), 1):
                if f["frame"] != i or g["gpu_frame"] != i or bool(f["latency_ns"]) != (i == 1 or i > 106):
                    raise ValueError((key, i))
                if g["passes"] != 1 or (phase == "case=time" and g["native_draws"] != f["draws"]):
                    raise ValueError((key, i, "physical work"))
                f.update(g)
                # Counting and scatter are nested inside recording (packing for bins).
                f["ready_ns"] = sum(f[s + "_ns"] for s in ("prepare", "begin", "pack", "record"))
                f["front_ns"] = f["ready_ns"] + f["compile_ns"]
                if "count_ns" in f:
                    f["distribution_ns"] = f["count_ns"] + f["scatter_ns"]
                    f["pack_ns" if name.startswith("6-") else "record_ns"] -= f["distribution_ns"]
            steady = cpu[5:106]
            latency = sorted(f["prepare_ns"] + f["latency_ns"] for f in cpu[106:])
            row: dict[str, float] = {k: median(f[k] for f in steady) for k in steady[0]}
            row.update(host=101e9 / (setup["window_end"] - setup["window_start"]),
                       device=101e9 / sum(f["end_interval_ns"] for f in steady),
                       process_ns=setup["window_cpu"] / 101, p50=latency[50], p95=latency[95], p99=latency[99])
            work = "bytes regions passes packets selections draws requests native_instances t1_B t2_B peak_B"
            result[key] = Window(row, {k: tuple(f[k] for f in cpu) for k in work.split() if k in row})
    return result


def compare(label: str, pairs: list[tuple[Window, Window]], metrics: str, fixed: str) -> None:
    for a, b in pairs:
        for field in fixed.split():
            if a.work[field] != b.work[field]:
                raise ValueError((label, field))
    print(label, len(pairs), "pairs. Median ratio [min,max] and count below 1")
    for field in metrics.split():
        ratios = [b.stats[field] / a.stats[field] for a, b in pairs]
        print(f"  {field} {median(ratios):.4f} [{min(ratios):.4f},{max(ratios):.4f}] "
              f"{sum(x < 1 for x in ratios)}")


def active() -> None:
    fields = ("packets selections t1_B t2_B draws requests bytes retained_B peak_B pack_ns count_ns "
              "scatter_ns distribution_ns record_ns ready_ns compile_ns front_ns validation_ns "
              "replay_ns gpu_ns process_ns device host p50 p95 p99").split()
    fixed = "bytes regions passes selections"
    metrics = "host device process_ns gpu_ns p50 p95 p99"
    for series, count, runs in (("sweep", 456, 2), ("repeat", 256, 4), ("order", 48, 4)):
        rows = windows(OLD / series / "time.log.gz")
        if len(rows) != count:
            raise ValueError(series)
        print(series, "medians across runs, times in ns", *fields)
        pairs: dict[str, list[tuple[Window, Window]]] = {}
        for (run, name), a in rows.items():
            method, order, materials, cap, scene, n, api, mode, binary, path, workers, thread, busy = name.split("-")
            if (binary, workers, thread, busy) != ("compare", "0", "0", "0"):
                raise ValueError(name)
            if method in ("0", "1", "2", "3", "4"):
                for field in ("selections", "native_instances") if series != "repeat" else ("selections",):
                    if a.work[field] != (int(n),) * 207:
                        raise ValueError((name, field))
            if method == "0" and cap == "0":
                b = rows[run, "3-" + name.split("-", 1)[1]]
                label = {"1": "unique", "2": "materials-" + materials, "3": "asteroids", "4": "UI"}[scene]
                pairs.setdefault(label, []).append((a, b))
            if run != 1:
                continue
            group = [rows[r, name].stats for r in range(1, runs + 1)]
            print(name, METHODS[int(method)], *(f"{median(x[k] for x in group):.3f}" for k in fields))
        if series == "repeat":
            for label, matched in pairs.items():
                compare("compact/ordinary " + label, matched, metrics, fixed + " draws t2_B requests")
        if series == "order":
            for backend in (0, 6):
                for title, left, right, same in (
                        ("order", "3-3-1-1", "4-3-1-1", " draws"),
                        ("capacity", "4-3-1-1", "4-3-1-2", ""),
                        ("negative", "3-3-1-1", "3-3-1-2", " draws t2_B")):
                    suffix = f"-2-10000-{backend}-1-compare-slices-0-0-0"
                    matched = [(rows[r, left + suffix], rows[r, right + suffix]) for r in range(1, 5)]
                    compare(f"{title} api={backend}", matched, metrics, fixed + " packets t1_B" + same)


def disabled() -> None:
    selected = (OLD / "pairs/stages.txt").read_text().splitlines()
    for path in (OLD / "pairs/graphs", OLD / "pairs/stages", REVIEW / "pairs", REVIEW / "self"):
        a, b = [windows(path / side / "samples.log.gz") for side in ("before", "after")]
        if a.keys() != b.keys() or len(a) != (76 if path.name == "graphs" else 20):
            raise ValueError(path)
        print(path)
        for name in selected:
            pairs = [(a[r, name], b[r, name]) for r in range(1, 5)]
            stages = " resolve_ns partition_ns allocate_ns" if path.name == "stages" else ""
            compare(name, pairs, "host device process_ns compile_ns validation_ns gpu_ns p99" + stages,
                    "draws native_instances regions bytes t1_B t2_B peak_B")
            for field in ("host", "compile_ns", "validation_ns"):
                print(field, *(f"{x.stats[field]:.2f}/{y.stats[field]:.2f}" for x, y in pairs))


def standard() -> None:
    current = REVIEW / "checks/bench.log.gz"
    tables: list[dict[tuple[str, str, str], dict[str, str]]] = []
    for path in (current, OLD / "checks/new-bench.log.gz", OLD / "checks/old-bench.log.gz",
                 DATA / "vrx-12.4/checks/new-bench.log.gz", DATA / "vrx-baseline.csv"):
        original = path.suffix == ".csv"
        lines = (path.read_bytes() if original else gzip.decompress(path.read_bytes())).decode().splitlines()
        data = list(csv.DictReader(lines[:23 if original else 33]))
        rows = {(r["scene"], r["workers"], r["mode"]): r for r in data}
        if len(rows) != (22 if original else 32):
            raise ValueError(path)
        tables.append(rows)
        now = tables[0]
        for k, row in rows.items():
            fields = "result input draws batches instances pipelines materials requests useful_B"
            if not original:
                fields += " buffers copies transfer_B peak_B t1_B t2_B"
            for field in fields.split():
                if row[field] != now[k][field]:
                    raise ValueError((path, k, field))
        print(path, len(rows), "current/control", *(f"{field}={median(int(now[k][field]) / int(r[field]) for k, r in rows.items()):.4f}"
                                                for field in ("cpu_ns", "compile_ns")))
        print("empty cpu_ns", rows["empty", "1", "optimized"]["cpu_ns"], "sorted")
        print(*(k + "=" + rows["sorted", "1", "optimized"][k]
                for k in ("cpu_ns", "compile_ns", "peak_B", "copies", "transfer_B")))
        if not original:
            times = [numbers(line)["gpu_ns"] for line in lines if line.startswith("gpu_frame=")]
            if len(times) != 12 or "images=equal pixels=480000" not in lines:
                raise ValueError(path)
            print("GPU median ns", median(times))


if __name__ == "__main__":
    partitions()
    standard()
    disabled()
    active()
