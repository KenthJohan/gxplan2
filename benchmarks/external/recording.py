"""Recheck the recording matrix, pair the paths and locate the original 23.4 losses."""
import csv
import gzip
import io
from pathlib import Path
import subprocess
import sys
from typing import Iterator

from integrated import (APIS, BARE, GRAPH_PATHS, RESIDENT, ROCKS, SCENES, VRX_PATHS,
                        matrix, report)
from samples import N, TOTAL, WARM, numbers, pair_frames, require

Row = dict[str, int | float | str]


def paired(summary: bytes) -> Iterator[Row]:
    """Pair within revision, instrumentation, producer, backend and order."""
    groups: dict[tuple[str, ...], dict[str, dict[str, str]]] = {}
    keys = ("scene", "mode", "api", "binary", "run")
    for row in csv.DictReader(io.StringIO(summary.decode())):
        paths = groups.setdefault(tuple(row[k] for k in keys), {})
        require(row["variant"] not in paths, "duplicate recording path")
        paths[row["variant"]] = row
    for key, paths in groups.items():
        expected = ["slices", *GRAPH_PATHS]
        require(list(paths) == (expected if key[-1] == "1" else expected[::-1]), "recording order")
        ref = paths["fresh"]
        for field in ("device", "inputs", "n", "packets_p50", "t1_B_p50", "draws_p50", "requests_p50",
                      "breakdown", "vk_vertex", "vk_index", "vk_pipeline", "vk_sets", "addresses"):
            require(all(r[field] == ref[field] for r in paths.values()), f"changed {field}")
        for path in ("slices", "plan"):
            result: Row = dict(zip(keys, key))
            result["vs_fresh"] = path
            for metric in ("compile", "record", "pack", "wall", "process", "gpu", "fps", "p99"):
                field = {"fps": "fps", "p99": "latency_ns_p99", "process": "window_cpu"}.get(
                    metric, metric + "_ns_p50")
                unit = 1 if metric == "fps" else 1000 * (int(ref["n"]) if metric == "process" else 1)
                result[metric] = round((float(paths[path][field]) - float(ref[field])) / unit, 4)
            yield result


def losses(raw: bytes, group: str, revision: str) -> Iterator[Row]:
    """Keep the P99 frame together. Never subtract independently ranked stage tails."""
    blocks = iter(raw.split(b"case=")[1:])
    for phase, repeat, c in matrix(group):
        header, block = next(blocks).split(b"\n", 1)
        require(header.decode() == f"{phase}-{repeat}-{c.name()}", "loss case order")
        if not repeat or c.scene not in (0, ROCKS) or c.mode != RESIDENT or c.api not in VRX_PATHS:
            continue
        lines = iter(block.decode().splitlines())
        next(lines)  # device, already checked by report()
        setup = numbers(next(lines))
        frames = pair_frames(lines, c.name(), TOTAL)
        continuous = frames[WARM:WARM + N]
        tail = sorted(frames[WARM + N:], key=lambda f: f["latency_ns"])[(99 * N + 99) // 100 - 1]
        row: Row = dict(build=revision or c.binary, run=repeat, scene=SCENES[c.scene], api=APIS[c.api],
                        path=c.variant, process=round(setup["window_cpu"] / N / 1000, 3),
                        interval=round(sum(f["end_interval_ns"] for f in continuous) / N / 1000, 3),
                        ordinal=tail["frame"], p99=tail["latency_ns"] / 1000,
                        drain=(tail["latency_ns"] - tail["wall_ns"]) / 1000)
        for key in ("prepare", "wall", "begin", "wait", "pack", "record", "compile", "instance", "submit",
                    "validation", "replay", "gpu"):
            field = key + "_ns"
            missing = c.binary in BARE and key in ("wait", "validation", "replay", "instance")
            row["mean_" + key] = "NA" if missing else round(sum(f[field] for f in continuous) / N / 1000, 3)
            row["tail_" + key] = "NA" if missing else tail[field] / 1000
        yield row


def history() -> Iterator[Row]:
    for side, revision in (("before", "ea437e3"), ("after", "fb37504")):
        folder = f"6733fa9:docs/data/vrx-23/closure/paired/{side}"
        raw, saved = (gzip.decompress(subprocess.check_output(["git", "show", f"{folder}/{name}"]))
                      for name in ("samples.log.gz", "summary.csv.gz"))
        require(report("graphs", raw) == saved, f"23.4 {side} replay")
        yield from losses(raw, "graphs", revision)


def write(path: Path, rows: list[Row]) -> None:
    with path.open("x") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


if __name__ == "__main__":
    root = Path(sys.argv[1])
    raw = gzip.decompress((root / "samples.log.gz").read_bytes())
    summary = report("recording", raw)
    require(summary == gzip.decompress((root / "summary.csv.gz").read_bytes()), "recording replay")
    out = Path(sys.argv[2])
    write(out / "paired.csv", list(paired(summary)))
    write(out / "losses.csv", [*history(), *losses(raw, "recording", "")])
