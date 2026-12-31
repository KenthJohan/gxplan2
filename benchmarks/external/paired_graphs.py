"""Run the disabled recording controls back to back in both build orders."""
import argparse
from pathlib import Path
from tempfile import TemporaryDirectory
from typing import Iterator

from integrated import Checks, Trial, collect, matrix, report, save
from native import MATCHED, VRX
from samples import require


def trials(recheck: Path | None, group: str = "graphs") -> Iterator[tuple[str, int, Trial]]:
    if recheck is None:
        yield from matrix(group)
        return
    names = set(recheck.read_text().splitlines())
    cases = [c for phase, run, c in matrix(group) if run == 1 and c.name() in names]
    require(len(cases) == len(names) > 0, "unknown or empty recheck list")
    # Keep the strict image reference and the idle probe for each trial.
    # The simulation competes only during timed frames.
    probes = {c._replace(busy=0) for c in cases} | {Trial(c.scene, c.inputs, VRX, MATCHED) for c in cases}
    for phase, run, c in matrix(group):
        if phase == "probe" and c in probes:
            yield phase, run, c
    for run in range(1, 5):
        for case in cases if run % 2 else cases[::-1]:
            yield "time", run, case


def run(out: Path, before: Path, after: Path, recheck: Path | None, group: str) -> None:
    out.mkdir()
    builds = (("before", before.resolve()), ("after", after.resolve()))
    samples = {name: bytearray() for name, _ in builds}
    # Share the image, command digest and physical size checks across builds.
    checks = Checks()
    with TemporaryDirectory() as work:
        for phase, repeat, case in trials(recheck, group):
            key = f"{phase}-{repeat}-{case.name()}"
            print(key, flush=True)
            for name, build in (builds[::-1] if repeat and repeat % 2 == 0 else builds):
                data = collect(build, Path(work), phase, case)
                checks.check(phase, repeat, case, data)
                samples[name].extend(f"case={key}\n".encode() + data)

    # Replay each build independently with its own audited placement.
    for name, log in samples.items():
        dest = out / name
        dest.mkdir()
        data = bytes(log)
        save(dest / "samples.log.gz", data)
        summary = report(group, data, trials(recheck, group))
        if len(summary) >= 100 * 1024:
            save(dest / "summary.csv.gz", summary)
        else:
            (dest / "summary.csv").write_bytes(summary)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("--group", choices=("graphs", "threads", "core", "scale"), default="graphs")
    parser.add_argument("--recheck", type=Path, help="repeat listed trial names in four alternating orders")
    args = parser.parse_args()
    run(args.out, args.before, args.after, args.recheck, args.group)
