"""Both backends can agree on the same incorrect allocation accounting."""
from pathlib import Path
import unittest

from check import audit_rows, read


class MemoryChecks(unittest.TestCase):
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
