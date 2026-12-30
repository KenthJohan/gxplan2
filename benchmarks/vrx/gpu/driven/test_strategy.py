"""Recalculate the 9.6 work and make sure near-miss traces are rejected."""
import csv
import gzip
import hashlib
from pathlib import Path
import unittest
from unittest.mock import patch

import compete
import runs
import strategy
from isolated.compare import validate
from test_runs import pixels

ROOT = Path(__file__).resolve().parents[4] / "docs/data/vrx-9/integrated"


def raw(group: str, phase: str) -> bytes:
    return gzip.decompress((ROOT/f"{group}-{phase}"/"samples.log.gz").read_bytes())


def saved(series: str) -> bytes:
    path = ROOT/series/"summary.csv"
    return path.read_bytes() if path.exists() else gzip.decompress(path.with_suffix(".csv.gz").read_bytes())


class Experiments(unittest.TestCase):
    def test_final_compiler_parity(self) -> None:
        final = ROOT/"confirm"
        for series in ("tables", "updates"):
            self.assertEqual((ROOT/series/"audit.txt").read_bytes(), (final/series/"audit.txt").read_bytes())

        def observable(path: Path) -> list[bytes]:
            return [line for line in gzip.decompress(path.read_bytes()).splitlines()
                    if line.startswith((b"case=", b"image=", b"images=", b"audit_step="))]

        for series in ("audit", "plans-audit", "scan-audit", "density-audit", "native-scan-audit", "indirect-audit"):
            path = Path(series)/("audit.log.gz" if series == "indirect-audit" else "samples.log.gz")
            reference = observable(ROOT/path)
            self.assertTrue(any(line.startswith((b"image=", b"images=")) for line in reference))
            self.assertEqual(observable(final/path), reference)

        # Compare work, instrumentation and enabled features after replay.
        # Timing, code placement and process high-water marks may differ.
        def signatures(data: bytes) -> list[dict[str, str]]:
            keys = ("scene", "api", "strategy", "repeat", "device", "samples", "scratch", "candidates",
                    "capacity", "commands", "views", "hierarchical", "draws", "calls", "submitted",
                    "executed", "nonempty", "visible", "copies", "bytes", "tables", "t1", "t2",
                    "dispatch", "span", "pattern", "rate", "useful", "busy", "indirect_calls", "t1_B", "t2_B")
            return [{k: row[k] for k in keys if k in row} for row in csv.DictReader(data.decode().splitlines())]

        for file in sorted(final.glob("*/summary.csv*")):
            name = file.parent.name
            with self.subTest(series=name):
                self.assertEqual(signatures(saved(name)), signatures(saved("confirm/"+name)))

    def test_run_controls(self) -> None:
        original = gzip.decompress((ROOT/"audit/samples.log.gz").read_bytes())
        self.assertEqual(runs.summarize(original, "audit"), b"")
        expected = {s: "images=" + hashlib.sha256(pixels(s)).hexdigest() for s in range(3, 14)}
        for (s, _, _), _, lines in runs.groups(original, "audit"):
            self.assertIn(expected[s], lines)
        for kind in ("runs", "runs-light"):
            samples = gzip.decompress((ROOT/kind/"samples.log.gz").read_bytes())
            self.assertEqual(runs.summarize(samples, kind), saved(kind))

    def test_isolated(self) -> None:
        self.assertEqual(validate(gzip.decompress((ROOT/"grid/samples.log.gz").read_bytes())), saved("grid"))
        self.assertEqual(compete.replay(gzip.decompress((ROOT/"compete/samples.log.gz").read_bytes())),
                         saved("compete"))

    def test_plans_match_original(self) -> None:
        original = gzip.decompress((ROOT/"v-light/audit.log.gz").read_bytes())

        def hashes(log: bytes, column: int, scene: int) -> set[bytes]:
            return {line for chunk in log.split(b"case=")[1:]
                    for line in chunk.splitlines() if line.startswith(b"images=")
                    and int(chunk.splitlines()[0].split(b",")[column]) == scene}

        plans = raw("plans", "audit")
        for s in range(3):
            reference = hashes(original, 0, s)
            self.assertEqual(len(reference), 1)
            self.assertEqual(hashes(plans, 2, s), reference)

    def test_population(self) -> None:
        for per in (1, 2, 4, 8):
            shape = strategy.Shape(per_batch=per)
            self.assertEqual([strategy.occupied(shape, view) for view in range(2)], [1248//per]*2)
        self.assertEqual(strategy.occupied(strategy.Shape(262141, 1024, 32768), 1), 129)

    def test_replay(self) -> None:
        devices: set[str] = set()
        for group in ("plans", "scan", "density", "native-scan"):
            adapters: set[str] = set()
            self.assertEqual(strategy.summary(group, "audit", raw(group, "audit")), b"")
            for phase in ("detail", "light"):
                summary = strategy.summary(group, phase, raw(group, phase))
                self.assertEqual(summary, saved(f"{group}-{phase}"))
                adapters.update(row["device"] for row in csv.DictReader(summary.decode().splitlines()))
            self.assertEqual(len(adapters), 1)
            if group == "native-scan":
                self.assertTrue(devices.isdisjoint(adapters))
            else:
                devices.update(adapters)
        self.assertEqual(len(devices), 1)

    def test_invalid(self) -> None:
        for phase in ("detail", "light"):
            case = strategy.cases("scan")[-1]
            prefix = strategy.label(case, 1)[:-1].encode()
            pair = b"".join(b"case="+x for x in raw("scan", phase).split(b"case=")[1:]
                            if x.startswith(prefix))
            device = next(x for x in pair.splitlines() if x.startswith(b"timestamp_device="))
            with patch.object(strategy, "cases", return_value=[case]):
                strategy.summary("scan", phase, pair)
                mutations = [(device, b""), (device, device+b"\n"+device), (device, b"timestamp_device=other"),
                             (b"multi=1", b"multi=0"), (b"first=1", b"first=0"), (b"count=1", b"count=0"),
                             (b"hierarchical=1", b"hierarchical=0"), (b"dispatches=6", b"dispatches=4"),
                             (b"step=100", b"step=99"), (b"gpu_frame=208", b"gpu_frame=207"),
                             (b"drained=1", b"drained=0"), (b"vendor=", b"vendor=1 vendor=")]
                if phase == "detail":
                    mutations.extend([(b"native_draws=16384", b"native_draws=2"),
                                      (b"counted_calls=2", b"counted_calls=0"),
                                      (b"dispatch0_ns=", b"dispatch0_ns=999999")])
                else:
                    mutations.append((b"gpu_frame=208", b"gpu_frame=208 counted_calls=0"))
                for before, after in mutations:
                    head, tail = pair.rsplit(before, 1)
                    with self.subTest(phase=phase, field=before), self.assertRaises(ValueError):
                        strategy.summary("scan", phase, head + after + tail)


if __name__ == "__main__":
    unittest.main()
