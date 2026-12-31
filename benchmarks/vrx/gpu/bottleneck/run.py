"""Fresh processes only. Keep the same binary through both collection phases."""
import argparse
import gzip
import hashlib
import os
from pathlib import Path
import subprocess

from replay import check, label, trials, verify_audits


def collect(build: Path, dest: Path, audit: bool) -> None:
    name = "audit" if audit else "time"
    raw = dest / (name + ".log")
    archive = dest / (name + ".log.gz")
    env = os.environ.copy()
    check(not archive.exists() and not env.get("VK_INSTANCE_LAYERS"), "need fresh output and no forced layers")
    hashes = "".join(f"{hashlib.sha256((build/f).read_bytes()).hexdigest()}  {f}\n"
                     for f in ("probe", "timing.so"))
    if audit:
        dest.mkdir()
        (dest / "build.sha256").write_text(hashes)
        env["VK_LAYER_VALIDATE_SYNC"] = "1"
    else:
        check(hashes == (dest / "build.sha256").read_text(), "build changed since audit")
        verify_audits(dest)
        env.update(VK_ADD_LAYER_PATH=str(build), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
    with raw.open("xb") as log:
        for trial in trials(audit):
            print(name, label(trial), flush=True)
            result = subprocess.run([str(build / "probe"), *map(str, trial[:5]), str(int(audit))],
                                    env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            log.write(f"trial={label(trial)}\n".encode() + result.stdout)
            log.flush()
            check(result.returncode == 0 and not any(token in result.stdout for token in
                  (b"VUID-", b"Validation Error", b"SYNC-HAZARD", b"ERROR / SPEC")), str(result))
    data = raw.read_bytes()
    archive.write_bytes(gzip.compress(data, mtime=0))
    check(gzip.decompress(archive.read_bytes()) == data, str(archive))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("phase", choices=["audit", "time"])
    parser.add_argument("build", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    collect(args.build.resolve(), args.destination, args.phase == "audit")
