"""Reject plausible alterations of a real counted, multi-state submission."""

import io
import lzma
import sys
import unittest

from check import fields
from replay import Case, SUPPORT, verify


class CaptureTest(unittest.TestCase):
    # A full set of bindings, 40 groups. Includes empty groups and a short last one.
    case = Case(7, 0, 1, 3, 1, 0)
    row: dict[str, int]
    raw: bytes

    @classmethod
    def setUpClass(cls) -> None:
        root = SUPPORT.parent / "state"
        with lzma.open(root / "nvidia.bin.xz", "rb") as data:
            for line in (root / "nvidia.log").read_text().splitlines()[11:-1]:
                row = {k: int(v, 0) for k, v in fields(line).items()}
                case = Case(*(row[key] for key in Case._fields))
                start = data.tell()
                verify(case, row, data)
                if case == cls.case:
                    size = data.tell() - start
                    data.seek(start)
                    cls.raw = data.read(size)
                    cls.row = row
                    return
            raise AssertionError("Missing state control")

    def test_bounds(self) -> None:
        for key in ("groups", "draws", "bytes", "address", "stride", "changed"):
            with self.subTest(key=key), self.assertRaises(AssertionError):
                verify(self.case, self.row | {key: self.row[key] + 1}, io.BytesIO(self.raw))

    def test_bad_field(self) -> None:
        mask = 40 * 40
        args = mask + 4 * (4 + 2 * 79 + 4 * 10000)
        flags = args + 8 + 20 * 10000
        records = flags + 8
        counts = records + 16 * 1248
        grouped = counts + 40 * 4
        tokens = grouped + 20 * 10000
        cpu = tokens + 40 * 52
        gpu = cpu + 256 * 256 * 4
        self.assertEqual(len(self.raw), gpu + 256 * 256 * 4)
        for label, offset in (
            ("CPU group 20", 20 * 40 + 36), ("ranks", mask + 16), ("counts", args),
            ("commands", args + 8 + 20 * 9999), ("overflow", flags), ("records", records + 8),
            ("per-group", counts), ("grouped", grouped + 16),
            ("generated stream", tokens), ("generated stream", tokens + 4),
            ("generated stream", tokens + 20), ("generated stream", tokens + 36),
            ("generated stream", tokens + 48), ("CPU-grouped image", cpu), ("generated image", gpu)
        ):
            damaged = bytearray(self.raw)
            damaged[offset] ^= 1
            with self.subTest(offset=offset), self.assertRaisesRegex(AssertionError, label):
                verify(self.case, self.row, io.BytesIO(damaged))

    def test_same_wrong_selection_on_both_paths(self) -> None:
        size = 256 * 256 * 4
        # The first visible object is 24. An equality-only test misses this.
        pixel = 4 * (255 * 256 + 24) + 2
        for bit in (1, 2, 4):
            damaged = bytearray(self.raw)
            damaged[pixel - size] ^= bit
            damaged[pixel - 2 * size] ^= bit
            self.assertEqual(damaged[-size:], damaged[-2 * size:-size])
            with self.subTest(bit=bit), self.assertRaisesRegex(AssertionError, "CPU-grouped image"):
                verify(self.case, self.row, io.BytesIO(damaged))


if __name__ == "__main__":
    if not __debug__:
        sys.exit("Run without -O to check assertions")
    unittest.main()
