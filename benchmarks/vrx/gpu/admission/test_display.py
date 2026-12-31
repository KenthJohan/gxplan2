"""Check the restricted schedule, timing boundaries and marker controls without a GPU."""
from collections import Counter
import csv
from copy import deepcopy
from statistics import median
import unittest

from display import DISPLAYS, ORIGINAL, schedule
from display_report import BUDGET, gaps, observe, processes
from observations import LENGTH, verify
from replay import PERIOD


class Display(unittest.TestCase):
    def test_schedule(self) -> None:
        with (ORIGINAL/"decision.csv").open() as source:
            original = list(csv.DictReader(source))
        open_cases = {(int(r["api"]), int(r["height"]), int(r["readers"]), int(r["post"]),
                       int(r["cost"]), int(r["budget"])) for r in original if r["status"] == "uncertain"}
        self.assertEqual((len(original), len(open_cases)), (72, 4))
        for phase in ("time", "boundary"):
            sequence = list(schedule(phase))
            self.assertEqual(len(sequence), 64)
            self.assertEqual({(*r.case, r.cost, BUDGET) for d, r in sequence}, open_cases)
            for i in range(0, len(sequence), 4):
                d, a = sequence[i]
                other = DISPLAYS[1-DISPLAYS.index(d)]
                b = a._replace(layer=1-a.layer)
                self.assertEqual(sequence[i:i+4], [(d, a), (d, b), (other, a), (other, b)])
            for case in open_cases:
                first = [r for d, r in sequence[::2] if (*r.case, r.cost, BUDGET) == case]
                self.assertEqual(Counter((r.reverse, r.layer) for r in first),
                                 {(0, 0): 2, (0, 1): 2, (1, 0): 2, (1, 1): 2})
                self.assertEqual([d for d, r in sequence[::4] if (*r.case, r.cost, BUDGET) == case],
                                 ["desktop", "desktop", "private", "private"])

    def test_same_frame(self) -> None:
        # Three values show why the difference of two medians is not a gap median.
        host = [dict(start=min(i, 2)*100+max(0, i-2)*BUDGET, wall=80, submit=10,
                     prepare=5, begin=10, wait=50)
                for i in range(LENGTH)]
        stamps = [dict(gpu_ns=BUDGET-10, end_interval_ns=BUDGET) for _ in host]
        stamps[0]["end_interval_ns"] = 10**18
        for i in range(PERIOD, LENGTH):
            duration, interval = [(BUDGET, BUDGET+10), (BUDGET-10, BUDGET-10),
                                  (BUDGET-20, BUDGET+15)][i % 3]
            stamps[i] = dict(gpu_ns=duration, end_interval_ns=interval)
        result = gaps(host, stamps, PERIOD)
        self.assertEqual(result["crossings"], 15)
        self.assertEqual(result["gap"], 10)
        self.assertNotEqual(result["gap"], result["interval"]-result["gpu"])
        self.assertEqual(result["min_lead"], 2*BUDGET-220)
        self.assertGreater(result["min_slack"], 0)
        self.assertEqual(result["lag3"], 0)
        self.assertGreater(result["lag2"], 0)
        stamps[0]["end_interval_ns"] = 0
        self.assertEqual(gaps(host, stamps, PERIOD), result)

    def test_two_stamp_work(self) -> None:
        audits = verify(ORIGINAL)
        run, rows = next((r, data) for r, data in processes(ORIGINAL, "boundary") if not r.layer)
        _, summary = observe(run, rows, "boundary", audits)
        self.assertLess(summary["gpu"], BUDGET)
        self.assertGreater(summary["interval"], BUDGET)
        for key in ("pre_ns", "gpu_frame", "passes", "bytes"):
            bad = deepcopy(rows)
            bad[-1][key] = bad[-1].get(key, 0)+1
            with self.subTest(key=key), self.assertRaises(ValueError):
                observe(run, bad, "boundary", audits)
        with self.assertRaises(ValueError):
            observe(run, rows[:-1], "boundary", audits)
        with self.assertRaises(ValueError):
            observe(run, rows, "time", audits)

    def test_refusal_from_frames(self) -> None:
        # Neither of the first two readers can duplicate an optional
        # producer. Recover both prices without the plan or price helpers.
        path = ORIGINAL.parent/"display"
        with (path/"choices.csv").open() as source:
            choices = list(csv.DictReader(source))
        self.assertEqual(len(choices), 2*4*9*2)
        for display in DISPLAYS:
            measurements: dict[tuple[int, ...], tuple[float, ...]] = {}
            for run, rows in processes(path/display, "time"):
                host = [r for r in rows if "frame" in r]
                stamps = [r for r in rows if "gpu_frame" in r]
                for views in (1, 2):
                    ids = [f["frame"] for f in host if f["draws"] == views and f["requests"] == 2]
                    self.assertEqual(len(ids), 33)
                    ids = ids[-22:]
                    active = median(sum(host[i][k] for k in ("prepare", "begin", "record",
                                                               "compile", "hash", "submit")) for i in ids)
                    spacing = median(host[i]["start"]-host[i-1]["start"] for i in ids)
                    device = (median(stamps[i]["gpu_ns"] for i in ids),) if stamps else ()
                    measurements[*run.case[2:], views, run.pair, run.layer] = active, spacing, *device
            for row in choices:
                if row["display"] != display:
                    continue
                sample = row["sample"]
                for views in (1, 2):
                    key = int(row["readers"]), int(row["post"]), views
                    on = [measurements[*key, p, 1] for p in range(1, 5)]
                    both = on+[measurements[*key, p, 0] for p in range(1, 5)]
                    if sample.isdigit():
                        cpu, _, cost = on[int(sample)-1]
                    elif sample == "median":
                        cpu, _, cost = (median(axis) for axis in zip(*on, strict=True))
                    else:
                        bound = min if sample.endswith("low") else max
                        cpu = bound(r[0] for r in both)
                        cost = (bound(r[1] for r in both) if sample.startswith("cadence")
                                else bound(r[2] for r in on))
                    self.assertEqual(float(row[f"host_margin{views}"]), BUDGET-cpu)
                    self.assertEqual(float(row[f"gpu_margin{views}"]), BUDGET-cost)
                    if views == 1:
                        self.assertEqual(int(row["overrun"]), int(max(cpu, cost) > BUDGET))
                    else:
                        self.assertGreater(cost, BUDGET)
                self.assertEqual(row["views"], "1")


if __name__ == "__main__":
    unittest.main()
