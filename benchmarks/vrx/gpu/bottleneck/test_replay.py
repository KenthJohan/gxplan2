"""Check the evidence reader and its gate with the archived CPU/GPU observations."""
import gzip
from pathlib import Path
import tempfile
import unittest

from replay import METRICS, WARM, Stats, analyze, evaluate, groups, verify_audits, window


DATA = Path(__file__).resolve().parents[4] / "docs/data/vrx-9a/bottleneck"


class ReaderTests(unittest.TestCase):
    def test_archive(self) -> None:
        windows, decision, ok = analyze(DATA)
        self.assertEqual(windows, (DATA/"windows.csv").read_bytes())
        self.assertEqual(decision, (DATA/"decision.csv").read_bytes())
        self.assertTrue(ok)

    def test_bad_output(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            dest = Path(directory)
            raw = gzip.decompress((DATA/"audit.log.gz").read_bytes())
            for key in (b"image5", b"slot", b"count1", b"records2", b"maps", b"table"):
                with self.subTest(key=key):
                    altered = raw.replace(key+b"=", key+b"=9", 1)
                    self.assertNotEqual(altered, raw)
                    (dest/"audit.log.gz").write_bytes(gzip.compress(altered))
                    with self.assertRaises(ValueError):
                        verify_audits(dest)

    def test_bad_frames(self) -> None:
        audit = verify_audits(DATA)
        trial, rows = next(groups(DATA, False))
        expected = audit[trial[:4]]
        window(trial, rows, expected, {})
        with self.assertRaises(ValueError):
            window(trial, rows[:-1], expected, {})
        for key in ("commands", "input", "step", "slot", "live", "requests", "wait",
                    "gpu_frame", "gpu_ns", "passes", "indirect_calls", "dispatches", "bytes"):
            with self.subTest(key=key):
                altered = [row.copy() for row in rows]
                next(row for row in altered[1+WARM:] if key in row)[key] += 5
                with self.assertRaises(ValueError):
                    window(trial, altered, expected, {})

    def test_noise_and_order(self) -> None:
        case = (0, 1440, 2, 0)
        rows: list[Stats] = []
        for pair in range(1, 5):
            for cost in (0, 1):
                row: Stats = dict(pair=pair, cost=cost, prepare=2)
                row.update(dict.fromkeys(METRICS, 10.0+10*cost))
                rows.append(row)
        self.assertEqual(evaluate(case, rows)["gpu_bound"], 1)
        for field in METRICS:
            # The smallest effect equals the unchanged B range. A large
            # median, a tie with noise, or one reversed pair must fail.
            for value in (15, 9):
                rows[-1][field] = value
                self.assertEqual(evaluate(case, rows)["gpu_bound"], 0)
            rows[-1][field] = 20

    def test_device_only(self) -> None:
        rows: list[Stats] = [dict(pair=p, cost=c, gpu=1+c, interval=10, interval_mean=10,
                                 host=10, prepare=9) for p in range(1, 5) for c in (0, 1)]
        verdict = evaluate((1, 360, 2, 1), rows)
        self.assertEqual((verdict["gpu_bound"], verdict["cpu_bound"]), (0, 1))
        rows[0]["prepare"] = 1
        self.assertEqual(evaluate((1, 360, 2, 1), rows)["cpu_bound"], 0)


if __name__ == "__main__":
    unittest.main()
