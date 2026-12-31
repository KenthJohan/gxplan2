"""Compare successful T2 payloads in mode order and audit rejection records."""
import gzip
from hashlib import sha256
from pathlib import Path
import struct
import subprocess
import sys

DATA = Path(__file__).resolve().parents[4] / "docs/data"
HEADER = struct.Struct("<BBQ")


def streams(data: bytes, failures: int, current: bool) -> list[tuple[int, bytes]]:
    result = []
    pos = 0
    while pos < len(data):
        mode, ok, size = HEADER.unpack_from(data, pos)
        pos += HEADER.size
        end = pos + size
        if mode > 1 or ok > 1 or end > len(data):
            raise ValueError(f"Malformed trace at {pos}")
        if ok:
            result.append((mode, data[pos:end]))
        else:
            failures -= 1
            message = data[pos:end].decode()
            if current and "#" not in message and "version " not in message:
                raise ValueError(f"Missing work or version ID at {pos}")
        pos = end
    if failures:
        raise ValueError("Unexpected number of rejected compiles")
    return result


def historical(commands: bytes) -> bytes:
    return subprocess.run(["./historical"], input=commands, capture_output=True, check=True).stdout


def check_gpu(api: str) -> None:
    # The 7F.2 and 7H.1 digests cover order, dependencies, commands and
    # matrix records together. Keep the actual .bin and .t2 untouched.
    for mode in (0, 1):
        root = Path(f"{api}-{mode}")
        old = Path("history") / root
        old.mkdir(parents=True)
        for path in root.glob("*.bin"):
            commands = path.with_suffix(".t2").read_bytes()
            payload = path.read_bytes()
            end = len(payload) - path.with_suffix(".records").stat().st_size
            start = end - len(commands)
            if start < 0 or payload[start:end] != commands:
                raise ValueError(f"Bad command extent in {path}")
            (old / path.name).write_bytes(payload[:start] + historical(commands) + payload[end:])
            image = path.with_suffix("")
            (old / image.name).symlink_to(image.resolve(strict=True))


def compare(out: Path) -> None:
    hashes = (DATA / "vrx-7h4/graph/outputs.sha256").read_text().splitlines()
    for suite, old, new in (("integration", 30, 30), ("copies", 7, 5), ("compute", 11, 11)):
        name = f"{suite}.trace"
        control = gzip.decompress((DATA / "vrx-7i/before" / (name + ".gz")).read_bytes())
        if f"{sha256(control).hexdigest()}  {name}" not in hashes:
            raise ValueError(f"Unverified control for {name}")
        data = Path(name).read_bytes()
        actual = [(mode, historical(commands)) for mode, commands in streams(data, new, True)]
        if actual != streams(control, old, False):
            raise ValueError(f"Successful commands differ for {name}")
        (out / (name + ".gz")).write_bytes(gzip.compress(data, mtime=0))
    data = Path("indirect.trace").read_bytes()
    if len(streams(data, 40, True)) != 9:
        raise ValueError("Unexpected successful indirect integration compile count")
    (out / "indirect.trace.gz").write_bytes(gzip.compress(data, mtime=0))


if __name__ == "__main__":
    if sys.argv[1] == "--gpu":
        check_gpu(sys.argv[2])
    else:
        compare(Path(sys.argv[1]))
