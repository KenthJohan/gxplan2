"""Reproduce the fixed 50k asteroid placement runs, with and without live Flecs."""
import csv
import gzip
import io
import re
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import Iterator

from integrated import Checks, Trial, collect, save, NATIVE, RADEON
from native import ROCKS, BINNED, VRX, MATCHED, RTX
from samples import require

N = 1501
ROUTES = ("slices", "matrix-local", "bulk-local", "matrix-direct")


def cases() -> Iterator[tuple[str, str, int, Trial]]:
    native = Trial(ROCKS, 50000, NATIVE, BINNED)
    for inputs in ("recorded", "live"):
        yield inputs, "audit", 0, Trial(ROCKS, 50000, VRX, MATCHED)
        for route in ROUTES:
            yield inputs, "audit", 0, native._replace(variant=route)
    for repeat in (1, 2):
        for inputs in (("recorded", "live") if repeat == 1 else ("live", "recorded")):
            for route in ROUTES if repeat == 1 else ROUTES[::-1]:
                yield inputs, "time", repeat, native._replace(variant=route)


def clocks(driver: str) -> tuple[int, int, int]:
    cpus = Path("/sys/devices/system/cpu").glob("cpu*/cpufreq/scaling_cur_freq")
    peak = max(int(p.read_text()) for p in cpus) // 1000
    if driver == "nvidia":
        values = subprocess.check_output(["nvidia-smi", "-i", "0",
            "--query-gpu=clocks.current.graphics,clocks.current.memory", "--format=csv,noheader,nounits"])
        gpu, memory = map(int, values.split(b","))
    else:
        card = next(Path("/sys/class/drm").glob("card*/device/pp_dpm_sclk")).parent
        gpu = int(next(card.glob("hwmon/*/freq1_input")).read_text()) // 1000000
        memory = int(re.findall(r"(\d+)Mhz\s+\*", (card / "pp_dpm_mclk").read_text())[0])
    return peak, gpu, memory


def measure(out: Path, build: Path) -> None:
    out.mkdir()
    checks = Checks(routes=True)
    raw = io.BytesIO()
    with tempfile.TemporaryDirectory() as work, ThreadPoolExecutor(1) as pool, (out / "clocks.csv").open("x") as log:
        print("inputs,route,run,monotonic_ns,max_cpu_MHz,gpu_MHz,memory_MHz", file=log)
        for inputs, phase, run, trial in cases():
            print(inputs, phase, run, trial.name(), flush=True)
            task = pool.submit(collect, build, Path(work), phase, trial, inputs)
            if run:
                while not task.done():
                    print(inputs, trial.variant, run, time.monotonic_ns(), *clocks(out.name), sep=",", file=log)
                    time.sleep(.1)
            data = task.result()
            checks.check(phase, run, trial, data, N if run else 101)
            raw.write(f"case={inputs}-{phase}-{run}-{trial.name()}\n".encode() + data)
    save(out / "samples.log.gz", raw.getvalue())


def verify(out: Path) -> None:
    checks = Checks(routes=True)
    rows = []
    with (out / "clocks.csv").open() as source:
        samples = list(csv.DictReader(source))
    with gzip.open(out / "samples.log.gz", "rb") as stream:
        header = stream.readline()
        for inputs, phase, run, trial in cases():
            require(header == f"case={inputs}-{phase}-{run}-{trial.name()}\n".encode(), "case order")
            lines = []
            for header in stream:
                if header.startswith(b"case="):
                    break
                lines.append(header)
            row = checks.check(phase, run, trial, b"".join(lines), N if run else 101)
            if row:
                require(checks.device == {"nvidia": RTX, "radeon": RADEON}[out.name], "wrong device")
                require(any(s["inputs"] == inputs and s["route"] == trial.variant and int(s["run"]) == run
                            and int(row["window_start"]) <= int(s["monotonic_ns"]) <= int(row["window_end"])
                            and min(int(s[k]) for k in ("max_cpu_MHz", "gpu_MHz", "memory_MHz")) > 0
                            for s in samples), "missing clock sample in throughput window")
                rows.append(dict(preparation=inputs, **row))
        require(not header.startswith(b"case="), "extra cases")
    writer = csv.DictWriter(sys.stdout, list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)


if __name__ == "__main__":
    path = Path(sys.argv[1])
    if len(sys.argv) == 3:
        require(path.name in ("nvidia", "radeon"), "name the output directory after the driver")
        measure(path, Path(sys.argv[2]))
    else:
        verify(path)
