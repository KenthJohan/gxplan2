"""Negative controls for the archived comparison and checker."""
import gzip
import re
import unittest
from pathlib import Path

from indirect import summary as indirect_summary
from integrated import (NATIVE, RADEON, Checks, Trial, check_bindings, check_routes, placement,
                        report as integrated_report, transfers)
from native import RTX, UNIQUE, UNKNOWN, VULKAN, breakdown, placement_status, report
from paired import summary as paired_summary
from samples import summary

DATA = Path(__file__).resolve().parents[2] / "docs/data"


class Comparison(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        with gzip.open(DATA / "vrx-6i/samples.log.gz", "rt") as source:
            cls.log = source.read()

    log: str

    def test_matrix(self) -> None:
        rows = list(summary(iter(self.log.splitlines())))
        self.assertEqual(len(rows), 74)
        self.assertTrue(all(r["n"] == 101 for r in rows))

    def test_ownership(self) -> None:
        root = DATA / "vrx-6j"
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

    def test_direct_vulkan(self) -> None:
        root = DATA / "vrx-6k1"
        data = gzip.decompress((root / "samples.log.gz").read_bytes())
        self.assertEqual(report(data), (root / "summary.csv").read_text())
        for old, new in [
            (b"image=49 ", b"image=48 "),
            (b"image=100 ", b"image=99 "),
            (b"native_draws=1001 ", b"native_draws=1000 "),
            (b"addresses=10000 ", b"addresses=9999 "),
            (b"vk_vertex=10000 ", b"vk_vertex=1 "),
            (b"material_writes=1000 ", b"material_writes=10 "),
            (b"pushes=1000 ", b"pushes=0 "),
            (b"case=time-2-", b"case=time-1-"),
        ]:
            with self.subTest(field=old):
                damaged = data.replace(old, new, 1)
                self.assertNotEqual(data, damaged)
                with self.assertRaises(ValueError):
                    report(damaged)

    def test_placement(self) -> None:
        root = DATA / "vrx-6k1/placement"
        data = gzip.decompress((root / "samples.log.gz").read_bytes())
        self.assertEqual(report(data, placement=True), (root / "summary.csv").read_text())
        for api, old, new in [(1, b"src_flags=14", b"src_flags=7"),
                              (2, b"src_flags=7", b"src_flags=14"),
                              (1, b"dst_flags=1", b"dst_flags=7"),
                              (5, b"src_flags=7", b"src_flags=6")]:
            with self.subTest(api=api, field=old):
                offset = data.index(f"case=audit-0-3-{api}-1-".encode())
                damaged = data[:offset] + data[offset:].replace(old, new, 1)
                self.assertNotEqual(data, damaged)
                with self.assertRaisesRegex(ValueError, "upload placement"):
                    report(damaged, placement=True)

    def test_mixed_placement(self) -> None:
        row = dict(pairs=2, regions=3, bytes=160, src0=14, dst0=1, regions0=2,
                   bytes0=96, src1=7, dst1=1, regions1=1, bytes1=64)
        expected = {(14, 1): (2, 96), (7, 1): (1, 64)}
        self.assertEqual(placement_status(expected, breakdown(row)), "matched")
        for changed in (dict(row, bytes0=64, bytes1=96), dict(row, regions0=1, regions1=2)):
            self.assertEqual(placement_status(expected, breakdown(changed)), "changed")
        for key in ("regions0", "bytes1", "regions", "bytes"):
            with self.assertRaisesRegex(ValueError, "placement totals"):
                breakdown(dict(row, **{key: row[key] + 1}))
        with self.assertRaisesRegex(ValueError, "bucket"):
            breakdown(dict(row, src1=14))

    def test_placement_status(self) -> None:
        trial = Trial(1, 10000, 1, mode=0)
        self.assertEqual(placement(RTX, trial, {(14, 1): (3, 1460000)}), "matched")
        self.assertEqual(placement("another GPU", trial, {(14, 1): (3, 1460000)}), "unknown")
        self.assertEqual(placement(RTX, trial, {(UNKNOWN, 1): (3, 1460000)}), "unknown")
        mixed = {(14, 1): (2, 660000), (7, 1): (1, 800000)}
        self.assertEqual(placement(RTX, trial, mixed), "changed")
        self.assertEqual(placement(RTX, trial, {(14, 7): (3, 1460000)}), "changed")

    def test_validation_history(self) -> None:
        root = DATA / "vrx-7h1/history"
        data = gzip.decompress((root / "samples.log.gz").read_bytes())
        expected = gzip.decompress((root / "summary.csv.gz").read_bytes())
        self.assertEqual(integrated_report("validation", data), expected)
        # 7D has its own opcode numbering. A raw digest check cannot
        # catch the same wrong operand on both backends in that build.
        for field in (b"decoded", b"records", b"src0", b"addresses", b"vk_vertex"):
            damaged = data
            for api in (0, 6):
                marker = f"case=probe-0-{Trial(UNIQUE, 10000, api, binary='7d').name()}".encode()
                start = damaged.index(marker)
                damaged = damaged[:start] + re.sub(field + rb"=\d+", field + b"=0", damaged[start:], count=1)
            self.assertNotEqual(data, damaged)
            with self.subTest(field=field), self.assertRaises(ValueError):
                integrated_report("validation", damaged)
        for key in (b"probes_ns", b"no_registry_ns", b"full_ns", b"decode_ns", b"no_draw_ns", b"no_mask_ns"):
            damaged = re.sub(key + rb"=\d+", key + b"=0", data, count=1)
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, "probe interval"):
                integrated_report("validation", damaged)
        with self.assertRaisesRegex(ValueError, "unexpected stage"):
            integrated_report("validation", data.replace(b"validation_ns=", b"probes_ns=1 validation_ns=", 1))

    def test_validation_layout(self) -> None:
        root = DATA / "vrx-7h1/layout"
        data = gzip.decompress((root / "samples.log.gz").read_bytes())
        expected = gzip.decompress((root / "summary.csv.gz").read_bytes())
        self.assertEqual(integrated_report("layout", data), expected)
        with self.assertRaisesRegex(ValueError, "walk alignment"):
            integrated_report("layout", data.replace(b"offset=0 ", b"offset=16 ", 1))

    def test_integrated(self) -> None:
        root = DATA / "vrx-6k4/variants"
        data = gzip.decompress((root / "samples.log.gz").read_bytes())
        expected = gzip.decompress((root / "summary.csv.gz").read_bytes())
        self.assertEqual(integrated_report("variants", data), expected)
        for api in (0, 6):
            case = Trial(1, 10000, api, variant="multipass")
            block = data.split(f"case=audit-0-{case.name()}\n".encode())[1].split(b"case=")[0]
            lines = block.splitlines(keepends=True)
            self.assertEqual(sum(line.startswith(b"gpu_frame=") for line in lines), 207)
            for damaged in (lines[:-1], lines + lines[-1:], lines[:-1] + lines[-2:-1],
                            [line.replace(b"passes=2", b"passes=1") for line in lines]):
                with self.subTest(api=api), self.assertRaises(ValueError):
                    Checks().check("audit", 0, case, b"".join(damaged))
            first = Trial(1, 10000, api, binary="first", variant="first-index")
            block = data.split(f"case=audit-0-{first.name()}\n".encode())[1].split(b"case=")[0]
            for old, new in ((b"addresses=10000 ", b"addresses=9999 "),
                             (b"vk_index=1 ", b"vk_index=2 "),
                             (b"bytes0=800000 ", b"bytes0=800004 ")):
                damaged_block = block.replace(old, new, 1)
                self.assertNotEqual(damaged_block, block)
                with self.assertRaises(ValueError):
                    Checks().check("audit", 0, first, damaged_block)

    def check_plan(self, directory: str, cases: list[Trial]) -> None:
        root = DATA / directory
        with gzip.open(root / "samples.log.gz", "rb") as stream:
            probes = bytearray()
            for line in stream:
                if line.startswith(b"case=time-"):
                    break
                probes.extend(line)
        checks = Checks()
        for case in cases:
            header = f"case=probe-0-{case.name()}\n".encode()
            block = bytes(probes.split(header)[1].split(b"case=")[0])
            if case == cases[-1]:
                # The last case must agree with the earlier controls on its first appearance.
                for field in (b"digest", b"t1_B", b"t2_B"):
                    damaged = re.sub(field + rb"=(\d+)", lambda m: field + b"=" + str(int(m[1]) + 1).encode(),
                                     block, count=1)
                    self.assertNotEqual(damaged, block)
                    with self.subTest(field=field), self.assertRaisesRegex(ValueError, "plan changed|T2 mismatch"):
                        checks.check("probe", 0, case, damaged)
            checks.check("probe", 0, case, block)

    def test_backend_work(self) -> None:
        self.check_plan("vrx-6k4/core", [Trial(1, 10000, api, mode=0) for api in (0, 6)])

    def test_indirect_audit(self) -> None:
        log = gzip.decompress((DATA / "vrx-9/indirect/audit/audit.log.gz").read_bytes())
        indirect_summary(log, "audit")
        for field in (b"gpu_frame", b"indirect_calls", b"bytes", b"regions", b"native_draws"):
            damaged = re.sub(rb"\b" + field + rb"=\d+", field + b"=0", log, count=1)
            self.assertNotEqual(damaged, log)
            with self.subTest(field=field), self.assertRaises(ValueError):
                indirect_summary(damaged, "audit")
        with self.assertRaisesRegex(ValueError, "image mismatch"):
            indirect_summary(re.sub(rb"crc=\w+", b"crc=00000000", log, count=1), "audit")

    def test_indirect_measurements(self) -> None:
        log = gzip.decompress((DATA / "vrx-9/indirect/final/audit/audit.log.gz").read_bytes())
        for field, replacement in ((b"replay_ns", b""), (b"validation_ns", b"validation_ns=0 "),
                                   (b"peak_B", b""), (b"emit_ns", b"emit_ns=99999999999 "),
                                   (b"replay_ns", b"replay_ns=99999999999 "),
                                   (b"argument_ns", b"argument_ns=0 ")):
            damaged = re.sub(rb"\b" + field + rb"=\d+ ", replacement, log, count=1)
            self.assertNotEqual(damaged, log)
            with self.subTest(field=field, replacement=replacement), self.assertRaises(ValueError):
                indirect_summary(damaged, "audit")

    def test_graph_recorders(self) -> None:
        self.check_plan("vrx-85/graphs", [Trial(2, 10000, api, variant=path)
                                          for api in (0, NATIVE) for path in ("fresh", "plan")])

    def test_graph_free_history(self) -> None:
        self.check_plan("vrx-7f2/history", [Trial(0, 10000, 0, mode=0, binary=b)
                                             for b in ("compare", "6l", "6k")])

    def test_route_counts(self) -> None:
        case = Trial(3, 50000, NATIVE, 3, variant="matrix-local")
        split = {(7, 1): (1, 3200000), (14, 1): (1, 800000)}
        self.assertEqual(transfers(case), split)
        for gpu in (RTX, RADEON):
            self.assertEqual(placement(gpu, case, split), "matched")
            self.assertEqual(placement(gpu, case._replace(variant="record-local"), split), "changed")
            self.assertEqual(placement(gpu, case, {(14, 1): (1, 4000000)}), "changed")
        direct = case._replace(variant="matrix-direct")
        self.assertEqual(transfers(direct), {(14, 7): (1, 800000)})
        self.assertEqual(transfers(case._replace(variant="bulk-direct")), {})
        self.assertEqual(transfers(direct._replace(mode=0)),
                         {(14, 1): (2, 66000), (14, 7): (1, 800000)})

    def test_direct_and_host_coverage(self) -> None:
        c = Trial(0, 10000, NATIVE, variant="bulk-direct")
        f = dict(direct_B=800000, direct_regions=1, host_B=800000, host_regions=1,
                 bytes=0, staging_flags=14, storage_flags=7)
        check_routes(c, f, "probe")
        for key in f:
            with self.subTest(field=key), self.assertRaises(ValueError):
                check_routes(c, dict(f, **{key: f[key] + 1}), "probe")
        with self.assertRaises(ValueError):
            check_routes(c._replace(variant="all-direct"), f, "probe")

    def test_split_clock(self) -> None:
        c = Trial(0, 10000, NATIVE)
        f = dict(direct_B=0, direct_regions=0, host_B=0, host_regions=0,
                 bytes=800000, gpu_ns=120, pre_ns=90, render_ns=30)
        check_routes(c, f, "split")
        for change in (dict(pre_ns=91), dict(render_ns=28), dict(gpu_ns=90)):
            with self.assertRaises(ValueError):
                check_routes(c, dict(f, **change), "split")
        with self.assertRaises(ValueError):
            check_routes(c, f, "time")

    def test_push_preserves_slice_addresses(self) -> None:
        case = Trial(UNIQUE, 10000, VULKAN, variant="local-slices-push")
        frame = dict(draws=10000, vk_pipeline=1, vk_sets=40000, vk_index=10000,
                     vk_vertex=10000, addresses=10000, pushes=10000)
        check_bindings(case, frame)
        for change in (dict(pushes=9999), dict(addresses=9999), dict(vk_index=1)):
            with self.subTest(change=change), self.assertRaises(ValueError):
                check_bindings(case, dict(frame, **change))
        with self.assertRaises(ValueError):
            check_bindings(case._replace(variant="local-slices"), frame)

    def test_paired(self) -> None:
        root = DATA / "vrx-6j/paired"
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
