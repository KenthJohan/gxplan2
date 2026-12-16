"""Run matched standalone and concurrent processes. Wait for checked shutdown."""

import gzip
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time


def run(directory: Path, simulation: str, renderer: list[str]) -> None:
    for label in ("alone-1", "idle-1", "busy-1", "busy-2", "idle-2", "alone-2"):
        ticks = directory / f"ticks-{label}.csv"
        task = None
        if not label.startswith("idle"):
            task = subprocess.Popen([simulation, ticks], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        try:
            if task:
                if not task.stdout or task.stdout.readline() != b"ready\n":
                    raise RuntimeError(f"Flecs failed to start during {label}")
            if label.startswith("alone"):
                time.sleep(2)
            else:
                env = os.environ.copy()
                if label.endswith("2"):
                    env["REVERSE"] = "1"
                else:
                    env.pop("REVERSE", None)
                with (directory / f"{label}.log").open("wb") as output:
                    subprocess.run(renderer, stdout=output, env=env, check=True)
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
