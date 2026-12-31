"""Interleave the four open SDL cases on two X servers using the original binaries."""
import argparse
from contextlib import ExitStack
from datetime import datetime
import gzip
import hashlib
import os
from pathlib import Path
import subprocess
from typing import Iterator

from boundary import disputed
from collect import ROOT, Run, runs
from metrics import archive, check

ORIGINAL = ROOT/"docs/data/vrx-9a/admission"
DISPLAYS = ("desktop", "private")
PHASES = ("audit", "time", "boundary")


def schedule(phase: str) -> Iterator[tuple[str, Run]]:
    if phase == "audit":
        for run in runs(True):
            if run.case[:2] == (0, 2160):
                for display in DISPLAYS:
                    yield display, run
        return
    pairs = iter(disputed())
    for first in pairs:
        second = next(pairs)
        check(second == first._replace(layer=1-first.layer), "incomplete instrument pair")
        for display in DISPLAYS if first.pair <= 2 else DISPLAYS[::-1]:
            yield display, first
            yield display, second


def binaries(build: Path, phase: str) -> None:
    for folder in ([build, build.parent/"two-stamps"] if phase == "boundary" else [build]):
        hashes = "".join(f"{hashlib.sha256((folder/f).read_bytes()).hexdigest()}  {f}\n"
                         for f in ("probe", "timing.so"))
        print(folder.name, hashes, flush=True)
        if folder == build:
            check(hashes == (ORIGINAL/"build.sha256").read_text(), "different control")
        else:
            check("two-stamps "+hashes in (ORIGINAL/"checks/boundary.log").read_text(),
                  "different two-stamp build")


def check_audits(dest: Path) -> None:
    # Each archived declaration order has its own command identities.
    with gzip.open(ORIGINAL/"audit.log.gz", "rb") as source:
        preamble, *blocks = source.read().split(b"trial=")
    check(not preamble, "audit preamble")
    expected = b"".join(b"trial="+b for r, b in zip(runs(True), blocks, strict=True)
                        if r.case[:2] == (0, 2160))
    for display in DISPLAYS:
        with gzip.open(dest/display/"audit.log.gz", "rb") as source:
            check(source.read() == expected, "changed audit "+display)
    print("Both displays match the 8 archived audits byte for byte", flush=True)


def collect(build: Path, dest: Path, phase: str) -> None:
    audit = phase == "audit"
    binaries(build, phase)
    check(os.environ["VK_DRIVER_FILES"] == "/usr/share/vulkan/icd.d/nvidia_icd.json"
          and os.environ["SDL_VIDEO_DRIVER"] == "x11" and bool(os.environ.get("DISPLAY"))
          and not any(os.environ.get(key) for key in ("VK_INSTANCE_LAYERS", "VK_LAYER_VALIDATE_SYNC")),
          "unexpected environment")
    if audit:
        dest.mkdir()
        for display in DISPLAYS:
            (dest/display).mkdir()
    else:
        check_audits(dest)
    paths = {d: dest/d/(phase+".log") for d in DISPLAYS}
    with ExitStack() as stack:
        logs = {d: stack.enter_context(p.open("xb")) for d, p in paths.items()}
        for display, run in schedule(phase):
            probes = run.layer or phase == "boundary"
            folder = build if run.layer or not probes else build.parent/"two-stamps"
            env = os.environ.copy()
            if audit:
                env["VK_LAYER_VALIDATE_SYNC"] = "1"
            if probes:
                env.update(VK_ADD_LAYER_PATH=str(folder), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
            cmd = ["xvfb-run", "-a"] if display == "private" else []
            cmd += [str(folder/"probe"), *map(str, (*run.case, run.cost, int(audit), 0, run.reverse))]
            print(datetime.now().astimezone().isoformat(), display, run.tag, "reverse", run.reverse,
                  "stamps", 4 if run.layer else 2 if probes else 0, flush=True)
            result = subprocess.run(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            logs[display].write(f"trial={run.tag}\n".encode() + result.stdout)
            logs[display].flush()
            check(result.returncode == 0 and not any(t in result.stdout for t in
                  (b"VUID-", b"Validation Error", b"SYNC-HAZARD", b"ERROR / SPEC")),
                  f"{run.tag} exit {result.returncode} {result.stdout[-512:]!r}")
    for path in paths.values():
        archive(path.with_suffix(".log.gz"), path.read_bytes())
    if audit:
        check_audits(dest)
    print(datetime.now().astimezone().isoformat(), "completed", phase)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("phase", choices=PHASES)
    parser.add_argument("build", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    collect(args.build.resolve(), args.destination, args.phase)
