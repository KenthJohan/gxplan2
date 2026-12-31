"""Paired decisions use windows as repeats, never individual queued frames."""
import csv
import gzip
import io
from pathlib import Path
from statistics import median

Stats = dict[str, int | float]
Result = dict[str, str | int | float]
DEVICE = "NVIDIA GeForce RTX 5080"


def check(ok: bool, why: str) -> None:
    if not ok:
        raise ValueError(why)


def archive(path: Path, data: bytes) -> None:
    if path.suffix == ".gz":
        packed = gzip.compress(data, mtime=0)
        check(gzip.decompress(packed) == data, str(path))
    else:
        packed = data
    if path.exists():
        saved = path.read_bytes()
        check((gzip.decompress(saved) if path.suffix == ".gz" else saved) == data, f"stale {path}")
    else:
        with path.open("xb") as file:
            file.write(packed)
        check(path.read_bytes() == packed, str(path))


def table(path: Path, rows: list[Result]) -> None:
    stream = io.StringIO()
    writer = csv.DictWriter(stream, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    for row in rows:
        check(row.keys() == rows[0].keys(), "missing columns")
        writer.writerow({k: round(v, 3) if isinstance(v, float) else v for k, v in row.items()})
    data = stream.getvalue().encode()
    archive(path.with_suffix(".csv.gz") if len(data) >= 100*1024 else path, data)


def tails(stats: Stats, key: str, values: list[int]) -> None:
    ordered = sorted(values)
    check(ordered[0] > 0, key)
    for pct in (50, 95, 99):
        stats[f"{key}{pct}"] = ordered[(len(ordered)*pct-1)//100]


def compare(name: Result, a: list[Stats], b: list[Stats]) -> Result:
    check([s["pair"] for s in a] == [s["pair"] for s in b] == [1, 2, 3, 4], "pair order")
    result = name.copy()
    for field in ("host", "interval_mean", "interval95", "interval99", "latency95", "latency99"):
        x, y = [s[field] for s in a], [s[field] for s in b]
        band = max(max(x)-min(x), max(y)-min(y))
        gains = [u-v for u, v in zip(x, y, strict=True)]
        result[field+"_range"] = band
        result[field+"_min"] = min(gains)
        result[field+"_max"] = max(gains)
        result[field+"_wins"] = sum(d > 0 for d in gains)
        result[field+"_direction"] = int(min(gains) > band) - int(max(gains) < -band)
    for field in ("fps", "completed_fps", "cpu", "gpu", "interval95", "interval99",
                  "latency50", "latency95", "latency99"):
        result[field+"_ratio"] = median(v[field]/u[field] for u, v in zip(a, b, strict=True))
    result["delivery"] = (result["host_direction"] if
                          result["host_direction"] == result["interval_mean_direction"] else 0)
    return result
