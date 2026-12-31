"""Fresh processes only. Keep the same binary through both collection phases."""
import argparse
from contextlib import ExitStack
import gzip
import hashlib
import os
from pathlib import Path
import subprocess

from replay import check, label, trials, verify_audits


def collect(build: Path, dest: Path, audit: bool, scans: bool = False) -> None:
    name = "audit" if audit else "time"
    paths = [dest/"preceding", dest/"hierarchy"] if scans else [dest]
    env = os.environ.copy()
    check(not env.get("VK_INSTANCE_LAYERS"), "need fresh output and no forced layers")
    hashes = "".join(f"{hashlib.sha256((build/f).read_bytes()).hexdigest()}  {f}\n"
                     for f in ("probe", "timing.so"))
    if audit:
        if scans:
            dest.mkdir()
        for path in paths:
            path.mkdir()
        (dest / "build.sha256").write_text(hashes)
        env["VK_LAYER_VALIDATE_SYNC"] = "1"
    else:
        check(hashes == (dest / "build.sha256").read_text(), "build changed since audit")
        for path in paths:
            verify_audits(path)
        env.update(VK_ADD_LAYER_PATH=str(build), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
    with ExitStack() as stack:
        logs = [stack.enter_context((path/(name+".log")).open("xb")) for path in paths]
        for trial in trials(audit):
            # Keep each scan's 9A.1 cost order, reverse scan order independently.
            order = list(range(len(logs)))
            if trial[-1] in (2, 4):
                order.reverse()
            for scan in order:
                print(name, label(trial), paths[scan].name, flush=True)
                result = subprocess.run([str(build / "probe"), *map(str, trial[:5]), str(int(audit)), str(scan)],
                                        env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                logs[scan].write(f"trial={label(trial)}\n".encode() + result.stdout)
                logs[scan].flush()
                check(result.returncode == 0 and not any(token in result.stdout for token in
                      (b"VUID-", b"Validation Error", b"SYNC-HAZARD", b"ERROR / SPEC")), str(result))
    for path in paths:
        data = (path/(name+".log")).read_bytes()
        archive = path/(name+".log.gz")
        with archive.open("xb") as output:
            output.write(gzip.compress(data, mtime=0))
        check(gzip.decompress(archive.read_bytes()) == data, str(archive))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("phase", choices=["audit", "time"])
    parser.add_argument("build", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--scans", action="store_true")
    args = parser.parse_args()
    collect(args.build.resolve(), args.destination, args.phase == "audit", args.scans)
