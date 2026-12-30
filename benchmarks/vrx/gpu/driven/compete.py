"""Replay the same full-upload visibility traces beside the external Flecs simulation."""
import csv
import gzip
import io
import os
from pathlib import Path
from statistics import median
import subprocess
import sys
import tempfile

from strategy import Case, label, summary, trials
from visibility import check
from runs import numbers


def order() -> list[tuple[Case, int, int]]:
    return [(c, r, busy) for c, r in trials("plans", "light") for busy in ((0, 1) if r == 1 else (1, 0))]


def replay(raw: bytes) -> bytes:
    head, *chunks = raw.decode().split("load=")
    check(not head, "unexpected preamble")
    runs: list[list[str]] = [[], []]
    stats: list[list[tuple[int, int]]] = [[], []]
    for (c, r, busy), chunk in zip(order(), chunks, strict=True):
        name, log = chunk.split("\n", 1)
        check(name == f"{busy},{label(c, r)}", name)
        first, second = numbers(log.splitlines(), "window_start")
        w, d = numbers(log.splitlines(), "drained")
        check(first["window_start"]+w["elapsed"] <= first["window_end"] <= second["window_start"]
              and second["window_start"]+d["elapsed"] <= second["window_end"], "clock "+name)
        durations = []
        if busy:
            log, ticks = log.split("sample,start_ns,tick_ns\n")
            previous = 0
            for i, row in enumerate(ticks.splitlines()):
                index, start, duration = map(int, row.split(","))
                check(index == i and start >= previous and duration > 0, "tick "+name)
                previous = start+duration
                if first["window_start"] <= start and previous <= first["window_end"]:
                    durations.append(duration)
            check(bool(durations), "no overlapping ticks "+name)
        stats[busy].append((len(durations), int(median(durations)) if durations else 0))
        runs[busy].append(f"case={label(c, r)}\n"+log)
    records = []
    for busy in range(2):
        data = summary("plans", "light", "".join(runs[busy]).encode())
        for fields, (count, ns) in zip(csv.DictReader(data.decode().splitlines()), stats[busy], strict=True):
            records.append(dict(fields, busy=str(busy), ticks=str(count), tick_ns=str(ns)))
    check(len({row["device"] for row in records}) == 1, "device change")
    output = io.StringIO()
    writer = csv.DictWriter(output, list(records[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(records)
    return output.getvalue().encode()


def run(build: Path, simulation: Path, dest: Path) -> None:
    dest.mkdir()
    env = dict(os.environ, VK_ADD_LAYER_PATH=str(build), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
    with tempfile.TemporaryDirectory() as work:
        ticks = Path(work)/"ticks.csv"
        for c, r, busy in order():
            name = f"load={busy},{label(c, r)}"
            print(name, flush=True)
            sim = None
            if busy:
                sim = subprocess.Popen([simulation, ticks], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
            try:
                if sim:
                    check(bool(sim.stdout and sim.stdout.readline() == b"ready\n"), "Flecs startup")
                result = subprocess.run([build/"visibility", *map(str, c.arguments())], stdout=subprocess.PIPE,
                                        stderr=subprocess.STDOUT, env=env)
                check(result.returncode == 0, result.stdout.decode())
            finally:
                if sim:
                    sim.communicate()
                    check(sim.returncode == 0, "Flecs results")
            with (dest/"samples.log").open("ab") as out:
                out.write((name+"\n").encode()+result.stdout)
                if busy:
                    out.write(ticks.read_bytes())
    raw = (dest/"samples.log").read_bytes()
    path = dest/"samples.log.gz"
    path.write_bytes(gzip.compress(raw, mtime=0))
    check(gzip.decompress(path.read_bytes()) == raw, "archive")
    (dest/"summary.csv").write_bytes(replay(raw))
    (dest/"samples.log").unlink()


if __name__ == "__main__":
    if len(sys.argv) == 2:
        sys.stdout.buffer.write(replay(gzip.decompress(Path(sys.argv[1]).read_bytes())))
    else:
        run(*[Path(p).resolve() for p in sys.argv[1:]])
