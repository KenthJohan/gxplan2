"""One fixed declaration order per process. Keep both instrument orders."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import sys
from typing import Iterator, NamedTuple

ROOT = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT/"benchmarks/vrx/gpu/bottleneck"))
sys.path.insert(0, str(ROOT/"benchmarks/vrx/gpu/strategy"))
from replay import CASES, Case
from metrics import archive, check


class Run(NamedTuple):
    case: Case
    cost: int
    pair: int
    layer: int

    @property
    def reverse(self) -> int:
        return int(self.pair in (2, 3)) if self.pair else self.cost

    @property
    def tag(self) -> str:
        return ",".join(map(str, (*self.case, self.cost, self.pair, self.layer)))


def runs(audit: bool) -> Iterator[Run]:
    for pair in ((0,) if audit else (1, 2, 3, 4)):
        for case in CASES[::-1 if pair >= 3 else 1]:
            for cost in ((1, 0) if pair in (2, 3) else (0, 1)):
                for layer in ((0,) if audit else (pair % 2, 1 - pair % 2)):
                    yield Run(case, cost, pair, layer)


def collect(build: Path, dest: Path, phase: str) -> None:
    audit = phase == "audit"
    env = os.environ.copy()
    check(not env.get("VK_INSTANCE_LAYERS") and not env.get("VK_LAYER_VALIDATE_SYNC"),
          "unexpected forced layers")
    hashes = "".join(f"{hashlib.sha256((build/f).read_bytes()).hexdigest()}  {f}\n"
                     for f in ("probe", "timing.so"))
    if audit:
        dest.mkdir()
        (dest/"build.sha256").write_text(hashes)
        env["VK_LAYER_VALIDATE_SYNC"] = "1"
    else:
        check(hashes == (dest/"build.sha256").read_text(), "build changed since audit")
        check((dest/"audit.log.gz").is_file(), "missing completed audit")
    raw = dest/(phase+".log")
    with raw.open("xb") as log:
        for run in runs(audit):
            print(phase, run.tag, "reverse", run.reverse, flush=True)
            layer = dict(VK_ADD_LAYER_PATH=str(build), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
            result = subprocess.run([str(build/"probe"), *map(str, (*run.case, run.cost, int(audit), 0,
                                                                     run.reverse))],
                                    env=env | layer if run.layer else env,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            log.write(f"trial={run.tag}\n".encode() + result.stdout)
            log.flush()
            check(result.returncode == 0 and not any(token in result.stdout for token in
                  (b"VUID-", b"Validation Error", b"SYNC-HAZARD", b"ERROR / SPEC")),
                  f"{run.tag} exit {result.returncode} {result.stdout[-512:]!r}")
    archive(dest/(phase+".log.gz"), raw.read_bytes())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("phase", choices=("audit", "time"))
    parser.add_argument("build", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    collect(args.build.resolve(), args.destination, args.phase)
