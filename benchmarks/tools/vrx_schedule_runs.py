"""Run matched standalone and concurrent processes. Wait for checked shutdown."""

import gzip
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time


def run(directory: Path, simulation: str, renderer: list[str]) -> None:
    matched = "VRX_INTEGRATED" in os.environ and renderer[-1] == "throughput"
    duration = 2.0
    labels = ("alone-1", "idle-1", "busy-1", "busy-2", "idle-2", "alone-2")
    if matched:
        labels = ("idle-1", "alone-1", "busy-1", "busy-2", "alone-2", "idle-2")
    for label in labels:
        ticks = directory / f"ticks-{label}.csv"
        task = None
        if not label.startswith("idle"):
            task = subprocess.Popen([simulation, ticks], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        try:
            if task:
                if not task.stdout or task.stdout.readline() != b"ready\n":
                    raise RuntimeError(f"Flecs failed to start during {label}")
            if label.startswith("alone"):
                time.sleep(duration)
            else:
                env = os.environ.copy()
                if label.endswith("2"):
                    env["REVERSE"] = "1"
                else:
                    env.pop("REVERSE", None)
                with (directory / f"{label}.log").open("wb") as output:
                    start = time.monotonic()
                    subprocess.run(renderer, stdout=output, env=env, check=True)
                    if matched:
                        duration = time.monotonic() - start
        finally:
            if task:
                task.communicate()
                if task.returncode:
                    raise RuntimeError(f"Flecs failed during {label}")
    for path in directory.glob("ticks-*.csv"):
        with path.open("rb") as source, gzip.open(str(path) + ".gz", "wb") as dest:
            shutil.copyfileobj(source, dest)
        path.unlink()


if __name__ == "__main__":
    run(Path(sys.argv[1]), sys.argv[2], sys.argv[3:])
