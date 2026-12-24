"""Compare successful T2 payloads in mode order and audit rejection records."""
import gzip
from hashlib import sha256
from pathlib import Path
import struct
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


def compare(out: Path) -> None:
    hashes = (DATA / "vrx-7h4/graph/outputs.sha256").read_text().splitlines()
    for suite, old, new in (("integration", 30, 30), ("copies", 7, 5), ("compute", 11, 11)):
        name = f"{suite}.trace"
        control = gzip.decompress((DATA / "vrx-7i/before" / (name + ".gz")).read_bytes())
        if f"{sha256(control).hexdigest()}  {name}" not in hashes:
            raise ValueError(f"Unverified control for {name}")
        data = Path(name).read_bytes()
        if streams(data, new, True) != streams(control, old, False):
            raise ValueError(f"Successful commands differ for {name}")
        (out / (name + ".gz")).write_bytes(gzip.compress(data, mtime=0))


if __name__ == "__main__":
    compare(Path(sys.argv[1]))
