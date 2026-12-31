"""Rejection checks against the first one-material probes."""
import gzip
from pathlib import Path
import re
import unittest

from grouping import Check, matrix
from native import ROCKS

DATA = Path(__file__).resolve().parents[2] / "docs/data/vrx-9b2/sweep"


class Grouping(unittest.TestCase):
    def setUp(self) -> None:
        checks = Check()
        cases = iter(matrix("sweep"))
        with gzip.open(DATA / "audit.log.gz", "rb") as source:
            header = source.readline()
            for step, run, case in cases:
                self.assertEqual(header, f"case={step}-{run}-{case.profile()}-{case.trial.name()}\n".encode())
                block = bytearray()
                for header in source:
                    if header.startswith(b"case="):
                        break
                    block.extend(header)
                data = bytes(block)
                checks.inspect(data, step, run, case)
                if case.method == "compact":
                    self.checks, self.case, self.data = checks, case, data
                    return
        self.fail("missing compact probe")

    def damage(self, field: bytes) -> None:
        data, n = re.subn(rb"\b" + field + rb"=\d+", field + b"=0", self.data, count=1)
        self.assertEqual(n, 1)
        self.assertNotEqual(data, self.data)
        with self.assertRaises(ValueError):
            self.checks.inspect(data, "probe", 0, self.case)

    def test_identity(self) -> None:
        for field in (b"selections", b"digest", b"verified", b"rejects"):
            with self.subTest(field=field):
                self.damage(field)

    def test_shape(self) -> None:
        for field in (b"t1_B", b"packets", b"draws", b"native_draws", b"native_instances", b"bytes"):
            with self.subTest(field=field):
                self.damage(field)

    def test_alignment_is_frame_local(self) -> None:
        checks = Check()
        with gzip.open(DATA / "audit.log.gz", "rb") as source:
            header = source.readline()
            for step, run, case in matrix("sweep"):
                block = bytearray()
                for header in source:
                    if header.startswith(b"case="):
                        break
                    block.extend(header)
                if case.source.scene != ROCKS:
                    continue
                checks.inspect(bytes(block), step, run, case)
                if case.method == "compact":
                    # Retain frame 1's legal size on frame 2. It passes
                    # the byte bounds but disagrees with that frame's audit.
                    sizes = checks.probes[case]
                    self.assertEqual((sizes[1][1], sizes[2][1]), (692000, 688000))
                    changed = bytes(block).replace(b"t1_B=688000", b"t1_B=692000", 1)
                    with self.assertRaisesRegex(ValueError, "changed shape .* frame 2"):
                        checks.inspect(changed, step, run, case)
                    return
        self.fail("missing asteroid probe")
