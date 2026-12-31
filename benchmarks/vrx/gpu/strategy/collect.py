"""Collect one complete series. Keep progress, audits and timings separate."""
import argparse
import gzip
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

from cases import Case, TABLES, VIEWS, WARM, trials
from metrics import check
from verify import audit, verify_detail


def command(c: Case, phase: str, build: Path, image: Path) -> list[str]:
    if c.table:
        args = [str(build/"driven"), str(c.api), str(c.strategy), "100000",
                str(0 if phase == "audit" else c.n), str(image)]
        if c.workload != "static":
            pattern, rate, _ = TABLES[c.workload]
            args.extend((str(pattern), str(rate)))
            if phase == "audit":
                args.append(str(WARM+2*c.n))
        return args
    args = [str(build/"visibility"), "--series", str(9 if phase == "detail" else c.n),
            str(c.hierarchy), str(c.api), str(c.strategy), str(VIEWS[c.workload][0])]
    return args + ([str(image)] if phase == "audit" else [])


def collect(phase: str, root: Path, dest: Path) -> None:
    binaries = ("table/driven", "light/visibility", "detail/visibility",
                "table/timing.so", "light/timing.so", "detail/timing.so")
    hashes = "".join(f"{hashlib.sha256((root/name).read_bytes()).hexdigest()}  {name}\n"
                     for name in binaries)
    check(not os.environ.get("VK_INSTANCE_LAYERS"), "clear forced layers")
    if phase == "audit":
        dest.mkdir()
        (dest/"build.sha256").write_text(hashes)
    else:
        check(hashes == (dest/"build.sha256").read_text(), "build changed since audit")
        audit(dest)
        if phase == "time":
            verify_detail(dest)
    raw = dest/(phase+".log")
    with tempfile.TemporaryDirectory() as tmp, raw.open("xb") as log:
        image = Path(tmp)/"pixels"
        for c in trials(phase):
            print(phase, c.label, flush=True)
            build = root/("table" if c.table else "detail" if phase == "detail" else "light")
            env = os.environ.copy()
            if phase == "audit":
                env["VK_LAYER_VALIDATE_SYNC"] = "1"
            else:
                env.update(VK_ADD_LAYER_PATH=str(build), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
            result = subprocess.run(command(c, phase, build, image), env=env, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT)
            log.write(f"case={c.label}\n".encode()+result.stdout)
            log.flush()
            check(result.returncode == 0 and not any(x in result.stdout for x in
                  (b"VUID-", b"SYNC-HAZARD", b"Validation Error", b"ERROR / SPEC")), str(result.args))
            if phase == "audit":
                digest = hashlib.sha256()
                with image.open("rb") as pixels:
                    for data in iter(lambda: pixels.read(1048576), b""):
                        digest.update(data)
                        if pixels.tell() == 6*1048576 and c.table:
                            log.write(f"first={digest.hexdigest()}\n".encode())
                log.write(f"images={digest.hexdigest()} bytes={image.stat().st_size}\n".encode())
                image.unlink()
    # Keep an interruption visible as a partial raw log. Compress after all trials.
    packed = dest/(phase+".log.gz")
    with raw.open("rb") as source, packed.open("xb") as output:
        with gzip.GzipFile(filename="", mode="wb", fileobj=output, mtime=0) as archive:
            for block in iter(lambda: source.read(1048576), b""):
                archive.write(block)
    with raw.open("rb") as source, gzip.open(packed) as restored:
        for block in iter(lambda: source.read(1048576), b""):
            check(restored.read(len(block)) == block, "archive mismatch")
        check(not restored.read(1), "trailing archive data")
    if phase == "audit":
        audit(dest)
    if phase == "detail":
        verify_detail(dest)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("phase", choices=["audit", "detail", "time"])
    parser.add_argument("build", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    collect(args.phase, args.build.resolve(), args.destination)
