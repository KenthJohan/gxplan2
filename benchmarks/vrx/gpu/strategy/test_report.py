"""Small mutations of archived windows and synthetic tests of the decision boundary."""
from pathlib import Path
import unittest

from cases import trials
from metrics import Stats, compare
from report import window
from scans import control, latency
from verify import frames, groups

DATA = Path(__file__).resolve().parents[4]/"docs/data/vrx-9a/strategy"


def sample(pair: int, period: int) -> Stats:
    return dict(pair=pair, host=period, interval_mean=period, interval95=period, interval99=period,
                latency50=period, latency95=period, latency99=period, fps=1e9/period,
                completed_fps=1e9/period, cpu=1, gpu=1)


class TestReader(unittest.TestCase):
    def test_orders(self) -> None:
        timed = list(trials("time"))
        orders = [[c._replace(pair=0) for c in timed if c.pair == i] for i in range(1, 5)]
        self.assertEqual(orders[0], list(trials("audit")))
        self.assertEqual(orders[0], orders[2][::-1])
        self.assertEqual(orders[1], orders[3][::-1])
        self.assertFalse(any(c.arm.startswith("counted") and not c.api for c in timed))

    def test_gate(self) -> None:
        a = [sample(i, 100) for i in range(1, 5)]
        b = [sample(i, 80) for i in range(1, 5)]
        self.assertEqual(compare({}, a, b)["delivery"], 1)
        self.assertEqual(compare({}, b, a)["delivery"], -1)
        for key in ("host", "interval_mean"):
            for value in (90, 101):  # Tie at the unchanged range, then one reversal.
                b[2][key] = value
                self.assertEqual(compare({}, a, b)["delivery"], 0)
            b[2][key] = 80
        with self.assertRaises(ValueError):
            compare({}, a, b[::-1])

    def test_slot_clock(self) -> None:
        trial, rows = next(control.groups(DATA/"dynamic"/"hierarchy", False))
        audit = control.verify_audits(DATA/"dynamic"/"hierarchy")
        with self.assertRaises(ValueError):
            control.window(trial, rows, audit[trial[:4]], {})
        self.assertEqual(len(latency(rows)), 129)
        rows[control.WARM+2]["start"] = 0
        with self.assertRaises(ValueError):
            latency(rows)

    def test_counters_and_capacity(self) -> None:
        case, lines = next((c, r) for c, r in groups(DATA/"matched", "detail")
                           if c.workload == "sparse-unique" and c.arm == "counted")
        frames(case, lines, True)
        for key in ("limit", "counted_calls", "native_draws", "commands", "slot", "dispatches", "samples"):
            with self.subTest(key=key):
                altered = [line.replace(key+"=", key+"=9", 1) for line in lines]
                self.assertNotEqual(altered, lines)
                with self.assertRaises(ValueError):
                    frames(case, altered, True)

    def test_table_window(self) -> None:
        case, lines = next((c, r) for c, r in groups(DATA/"matched", "time") if c.arm == "page64")
        stats = window(case, lines)
        for key in ("bytes", "copies", "useful", "gpu_frame", "slot", "wait", "drained"):
            with self.subTest(key=key):
                altered = [line.replace(key+"=", key+"=99", 1) for line in lines]
                with self.assertRaises(ValueError):
                    window(case, altered)
        index = [i for i, line in enumerate(lines) if line.startswith("gpu_frame=")][8]
        lines[index] = lines[index].split("end_interval_ns=")[0]+"end_interval_ns=999999999"
        self.assertEqual(window(case, lines), stats)  # First after drain is excluded.


if __name__ == "__main__":
    unittest.main()
