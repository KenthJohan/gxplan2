"""Reproduce the 9.5 archive and reject changes to workload or measurement."""
import csv
import gzip
import hashlib
from pathlib import Path
import unittest
from unittest.mock import patch

import runs
from visibility import POPULATIONS

DATA = Path(__file__).resolve().parents[4] / "docs/data/vrx-9/runs"


def camera(s: int, step: int, v: int) -> int:
    if s == 13:
        return (-12, 96, 260, 0)[(step + v) % 4]
    return (step % 4 - 1) * (9 if not v else -9)


def pixels(s: int, stale: bool = False) -> bytes:
    """Reference rasterization at sample centers. No occlusion rejection."""
    result = bytearray()
    for step in range(4):
        image = bytearray(b"\0\0\xff\xff" * 256**2)
        for v in range(2):
            base = 1000000 if v else 1

            def color(x: int, y: int, obj: int, rank: int) -> None:
                offset = 4*((255 - 128*v - y)*256+x)
                green = 1 + ((base + rank)*17 + obj) % 254
                image[offset:offset+4] = bytes((255, green, 0, 255))

            if s >= 10:
                left = camera(s, step, v)
                old = camera(s, step-1, v)
                width = (9, 150, 384, 384)[s-10]
                for i in range(9999):
                    y, x = divmod(i, 256)
                    if stale:
                        px = x + int(old/4) - old
                        if px >= 1 and y >= 1 and 126*(2*px+3) + width*(2*y+3) < 252*width:
                            continue
                    x += int(left/4)
                    if 0 <= x < 256:
                        color(x, y, i, i)
                for y in range(126):
                    for x in range(max(0, left), min(256, left+width)):
                        if 126*(2*(x-left)+1) + width*(2*y+1) < 252*width:
                            color(x, y, 9999, 9999)
                continue
            n = 1248 if s < 8 else POPULATIONS[step][v]
            shift = 8*step if s < 8 else 0
            start = 10000 - n - shift if v else shift
            rank = 0
            for i in range(10000):
                batch, lane = divmod(i, 8)
                if s in (3, 6):
                    position = lane*1250 + batch
                elif s == 4:
                    position = (batch % 2)*5000 + (lane//2)*1250 + (batch//2)*2 + lane % 2
                elif s in (8, 9):
                    position = i*37 % 10000
                else:
                    position = i
                if start <= position < start + n:
                    mesh = i if s in (7, 9) else 0 if s == 6 else batch % 125
                    color(i % 256, i // 256, i, rank + 13*mesh)
                    rank += 1
        result += image
    return bytes(result)*3


def raw(kind: str, root: Path = DATA) -> bytes:
    return gzip.decompress((root / (kind + "-data") / "samples.log.gz").read_bytes())


class Comparison(unittest.TestCase):
    def test_pixels(self) -> None:
        expected = {s: "images=" + hashlib.sha256(pixels(s)).hexdigest() for s in range(3, 14)}
        for (s, _, _), _, lines in runs.groups(raw("audit"), "audit"):
            self.assertIn(expected[s], lines)
        # Reusing just the previous coverage mask must lose newly exposed pixels.
        for s, missing in enumerate((1006, 2005, 744, 14470), 10):
            actual = pixels(s)[::4]
            previous = pixels(s, stale=True)[::4]
            self.assertEqual(sum(a != b for a, b in zip(actual, previous, strict=True)), 3*missing)

    def test_archive(self) -> None:
        self.assertEqual(runs.summarize(raw("audit"), "audit"), b"")
        adapters: set[str] = set()
        for root in (DATA, DATA / "confirm"):
            for kind in ("runs", "runs-light"):
                summary = runs.summarize(raw(kind, root), kind)
                self.assertEqual(summary, (root / (kind + "-data") / "summary.csv").read_bytes())
                adapters.update(row["device"] for row in csv.DictReader(summary.decode().splitlines()))
        self.assertEqual(len(adapters), 1)

    def test_work_and_counters(self) -> None:
        case = (5, 1, 6)
        for kind in ("runs", "runs-light"):
            chunks = raw(kind).split(b"case=")[1:]
            pair = b"".join(b"case=" + c for c in chunks if c.startswith(b"5,1,6,"))
            with patch.object(runs, "CASES", [case]):
                runs.summarize(pair, kind)
                device = next(x for x in pair.splitlines() if x.startswith(b"timestamp_device="))
                changes = [(device, b""), (device, device+b"\n"+device), (device, b"timestamp_device=other"),
                           (b"multi=1", b"multi=0"), (b"first=1", b"first=0"), (b"count=1", b"count=0"),
                           (b"vendor=", b"vendor=1 vendor="), (b"bytes=1280224", b"bytes=1280220"),
                           (b"dispatches=4", b"dispatches=2"), (b"step=100", b"step=99"),
                           (b"gpu_frame=208", b"gpu_frame=207"), (b"drained=1", b"drained=0")]
                if kind == "runs":
                    changes += [(b"native_draws=2500", b""), (b"indirect_calls=2", b"indirect_calls=1"),
                                (b"counted_calls=2", b"counted_calls=0")]
                else:
                    changes += [(b"gpu_frame=208", b"gpu_frame=208 " + k + b"=0") for k in
                                (b"counted_calls", b"native_draws", b"indirect_calls", b"sync_ns")]
                for before, after in changes:
                    with self.subTest(kind=kind, mutation=before):
                        head, tail = pair.rsplit(before, 1)
                        with self.assertRaises(ValueError):
                            runs.summarize(head + after + tail, kind)


if __name__ == "__main__":
    unittest.main()
