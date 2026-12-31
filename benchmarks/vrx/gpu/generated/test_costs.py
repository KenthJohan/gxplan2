"""Check the stop rule and the relationship between requests and fences."""

import unittest
from results import FRAMES, ORDER, decide, durations


class CostsTest(unittest.TestCase):
    def test_orders(self) -> None:
        for d, result in [(105, "gain"), (90, "loss"), (100, "open")]:
            rates = [d if p == "D" else 100 for p in ORDER]
            matched, controls, actual = decide(ORDER, rates)
            self.assertEqual(len(set(matched)), 1)
            self.assertEqual(controls, [0] * 4)
            self.assertEqual(actual, result)

    def test_conflict_and_largest_control(self) -> None:
        rates = [101 if p == "D" else 100 for p in ORDER]
        for index in (6, 8, 14, 2, 4, 10, 12):
            with self.subTest(index=index):
                altered = rates.copy()
                altered[index] = 100 if ORDER[index] == "D" else 101
                self.assertEqual(decide(ORDER, altered)[2], "open")
        rates[1] = 99
        self.assertEqual(decide(ORDER, rates)[2], "open")
        for order in (ORDER[:-2], ORDER + "GD", "DG" + ORDER[2:]):
            with self.assertRaises(AssertionError):
                decide(order, rates)

    def test_retirement(self) -> None:
        data = []
        for i in range(FRAMES):
            ticks = ["250", "254", "0", "2"] if i % 8 == (i // 8) % 2 else [""] * 4
            data.append(["1", str(i)] + [str(i * 10 + k) for k in (0, 1, 2, 3, 14, 16)] + ticks)
        elapsed = FRAMES * 10 + 6
        stats = durations(iter(data), 1, elapsed, 8, 1, True)
        self.assertEqual(stats["latency99_us"], .016)
        self.assertEqual(stats["gpu50_us"], .008)
        for column, value in [(0, "2"), (1, "1"), (6, "4"), (7, "30"), (11, "")]:
            altered = data[0].copy()
            altered[column] = value
            with self.subTest(column=column), self.assertRaises((AssertionError, ValueError)):
                durations(iter([altered] + data[1:]), 1, elapsed, 8, 1, True)
