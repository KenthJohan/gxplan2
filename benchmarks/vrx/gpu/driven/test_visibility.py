"""Replay both archived series and reject incomparable timing records."""
import gzip
from pathlib import Path
import unittest

from visibility import summary

DATA = Path(__file__).resolve().parents[4] / "docs/data/vrx-9/visibility/final"


class Comparison(unittest.TestCase):
    def test_device(self) -> None:
        for folder, light in (("results", False), ("nocounter", True)):
            path = DATA / folder
            raw = gzip.decompress((path / "samples.log.gz").read_bytes())
            self.assertEqual(summary(raw, light), (path / "summary.csv").read_bytes())
            device = next(line for line in raw.splitlines() if line.startswith(b"timestamp_device="))
            for replacement in (b"", b"timestamp_device= ", device + b"\n" + device,
                                b"timestamp_device=different"):
                with self.subTest(folder=folder, replacement=replacement):
                    with self.assertRaisesRegex(ValueError, "device"):
                        summary(raw.replace(device, replacement, 1), light)

    def test_counters(self) -> None:
        for folder, light in (("results", False), ("nocounter", True)):
            raw = gzip.decompress((DATA / folder / "samples.log.gz").read_bytes())
            with self.assertRaises(ValueError):
                summary(raw, not light)
            if light:
                for key in (b"native_draws", b"native_instances", b"indirect_calls"):
                    with self.assertRaises(ValueError):
                        summary(raw.replace(b"gpu_frame=", key + b"=0 gpu_frame="), light)


if __name__ == "__main__":
    unittest.main()
