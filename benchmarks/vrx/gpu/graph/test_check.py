"""Both backends can agree on the same incorrect allocation accounting."""
from pathlib import Path
import unittest

from check import audit_rows, read
from integration import cases, window


class MemoryChecks(unittest.TestCase):
    def test_combined_audit(self) -> None:
        root = Path(__file__).resolve().parents[4] / "docs/data/fixtures"
        case = next(cases())
        with (root / "graph-window.log").open() as source:
            self.assertTrue(next(source).startswith(f"case={case.name()} "))
            next(source)  # Device
            audit = source.read()
            self.assertEqual(len(audit.splitlines()), 19)
        window(case, iter(audit.splitlines()))
        for field in ("hits=2", "retained=49224", "native_passes=2", "bytes=432", "gpu_frame=9"):
            damaged = audit.replace(field, field + "0", 1)
            self.assertNotEqual(audit, damaged)
            with self.subTest(field=field), self.assertRaises(ValueError):
                window(case, iter(damaged.splitlines()))

    def test_equal_corruption(self) -> None:
        root = Path(__file__).resolve().parents[4] / "docs/data/vrx-7f2/frames"
        audit_rows(read(root, "audit"))
        for field in ("span_capacity_B", "graph_capacity_B", "total_reserved"):
            with self.subTest(field=field):
                rows = list(read(root, "audit"))
                for row in rows:
                    if row["scene"] == "small":
                        row[field] = str(int(row[field]) * 10) if field == "total_reserved" else "0"
                with self.assertRaises(ValueError):
                    audit_rows(iter(rows))


if __name__ == "__main__":
    unittest.main()
