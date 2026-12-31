"""Accounting and evidence-reader fault tests. No generated prices enter the report."""
from copy import deepcopy
import unittest

from collect import ROOT
from decide import BUDGETS, Choice, Cost, Trial, marginal, price_curve, replay, select
from observations import LENGTH, samples, shapes, verify_plan, window
from replay import verify_audits

DATA = ROOT/"docs/data/vrx-9a/admission"


def fixture() -> list[Trial]:
    result = []
    for _ in range(4):
        rows: Trial = {}
        for i, cost in enumerate((3, 5, 7, 8, 10, 11), 1):
            rows[i, (i+1)//2] = dict(gpu=cost*1e6, pre=1e6, active=1e5, bare_active=1e5,
                                      cadence=cost*1e6, bare_cadence=cost*1e6)
        for i in (2, 4):
            rows[i, i//2+1] = dict(pre=1.5e6, active=1e5, bare_active=1e5)
        result.append(rows)
    return result


class Accounting(unittest.TestCase):
    def test_only_optional_repeats(self) -> None:
        totals = [Cost(n*100, n*200) for n in range(1, 7)]
        extras = {1: Cost(1, 3), 2: Cost(5, 7)}
        self.assertEqual(price_curve(6, totals, {}, True), totals)
        self.assertEqual(price_curve(2, totals, extras, False), totals)
        self.assertEqual(price_curve(2, totals, extras, True),
                         totals[:3]+[Cost(401, 803), Cost(501, 1003), Cost(606, 1210)])

    def test_priority_and_equality(self) -> None:
        budget = BUDGETS[0]
        self.assertEqual(select([Cost(budget+1, 1)], budget), Choice(1, True))
        self.assertEqual(select([Cost(1, 1), Cost(1, budget), Cost(budget+1, 1),
                                 Cost(1, 1)], budget), Choice(2, False))

    def test_resolution(self) -> None:
        rows = fixture()
        name = {"readers": 2}
        _, (low, high) = replay(dict(name), rows)
        self.assertEqual((low["independent"], low["once"], low["status"]), (3, 4, "changed"))
        self.assertEqual(high["status"], "identical")
        for field in ("bare_cadence", "gpu", "bare_active"):
            with self.subTest(field=field):
                altered = deepcopy(rows)
                altered[2][4, 2][field] = 9e6
                self.assertEqual(replay(dict(name), altered)[1][0]["status"], "uncertain")
        # Even if the four point estimates all differ, the unchanged range
        # can include zero marginal cost.
        rows[1][2, 1]["pre"] += 500_000
        rows[1][2, 2]["pre"] += 500_000
        low = replay(dict(name), rows)[1][0]
        self.assertEqual((low["differing_pairs"], low["status"]), (4, "uncertain"))

    def test_negative_does_not_buy_work(self) -> None:
        cost = marginal([dict(a=3), dict(a=1)], [dict(a=2), dict(a=3)], "a")
        self.assertEqual((cost.low, cost.high, cost.repeats), (0, 4, (0, 2)))


class Observations(unittest.TestCase):
    def test_projected_outputs(self) -> None:
        run, rows = next(samples(DATA, True))
        reference = verify_audits(ROOT/"docs/data/vrx-9a/bottleneck")[run.case]
        # Two colors and the additional independently required overflow.
        shape = shapes(run)[2]
        block = rows[2*(LENGTH+1):3*(LENGTH+1)]
        verify_plan(block, reference, shape)
        for key in ("image1", "records1", "mask1", "count1", "slot", "input", "image2", "table"):
            bad = deepcopy(block)
            bad[1][key] = bad[1].get(key, 0)+1
            with self.subTest(key=key), self.assertRaises(ValueError):
                verify_plan(bad, reference, shape)

    def test_timing(self) -> None:
        _, rows = next(samples(DATA, True))
        audit = [row for row in rows if "commands" in row]
        run, raw = next(samples(DATA, False))
        window(run, raw, audit)
        for key in ("commands", "wait", "draws", "bytes", "dispatches", "gpu_frame",
                    "pre_ns", "passes", "indirect_calls", "retained"):
            bad = [row.copy() for row in raw]
            next(row for row in bad if key in row)[key] += 100
            with self.subTest(key=key), self.assertRaises(ValueError):
                window(run, bad, audit)
        with self.assertRaises(ValueError):
            window(run, raw[:-1], audit)


if __name__ == "__main__":
    unittest.main()
