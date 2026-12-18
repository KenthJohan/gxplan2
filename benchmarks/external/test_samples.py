"""Negative controls for the archived comparison and checker."""
import gzip
import unittest
from pathlib import Path

from paired import summary as paired_summary
from samples import summary


class Comparison(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        root = Path(__file__).resolve().parents[2]
        with gzip.open(root / "docs/vrx-6i/samples.log.gz", "rt") as source:
            cls.log = source.read()

    log: str

    def test_matrix(self) -> None:
        rows = list(summary(iter(self.log.splitlines())))
        self.assertEqual(len(rows), 74)
        self.assertTrue(all(r["n"] == 101 for r in rows))

    def test_ownership(self) -> None:
        root = Path(__file__).resolve().parents[2] / "docs/vrx-6j"
        with gzip.open(root / "samples.log.gz", "rt") as source:
            data = source.read()
        rows = list(summary(iter(data.splitlines()), ownership=True))
        self.assertEqual(len(rows), 120)
        for old, new in [("steady_calls=0", "steady_calls=1"),
                         ("t1_B=800000", "t1_B=800001"),
                         ("case=0-1-0-3", "case=0-1-0-4")]:
            damaged = data.replace(old, new, 1)
            self.assertNotEqual(data, damaged)
            with self.assertRaises(ValueError):
                list(summary(iter(damaged.splitlines()), ownership=True))

    def test_paired(self) -> None:
        root = Path(__file__).resolve().parents[2] / "docs/vrx-6j/paired"
        with gzip.open(root / "samples.log.gz", "rt") as source:
            rows = list(paired_summary((line.rstrip() for line in source)))
        self.assertEqual([r["api"] for r in rows[::2]],
                         ["managed", "explicit", "explicit", "managed"])
        self.assertTrue(all(r["n"] == 750 for r in rows))

    def test_reject(self) -> None:
        for old, new in [
            ("gpu_frame=1 ", "gpu_frame=2 "),
            ("native_draws=10000 ", "native_draws=9999 "),
            ("native_instances=10000 ", "native_instances=10001 "),
            ("regions=3 ", "regions=1 "),
            ("bytes=1460000 ", "bytes=1460004 "),
            ("crc=8ed62907", "crc=00000000"),
            ("case=0-1-0-1", "case=0-1-0-0"),
            ("latency_ns=0", "latency_ns=1"),
        ]:
            with self.subTest(field=old):
                damaged = self.log.replace(old, new, 1)
                self.assertNotEqual(self.log, damaged)
                with self.assertRaises(ValueError):
                    list(summary(iter(damaged.splitlines())))


if __name__ == "__main__":
    unittest.main()
