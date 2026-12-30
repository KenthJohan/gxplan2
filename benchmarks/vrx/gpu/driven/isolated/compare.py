"""Keep a fresh packed control within each independent experiment."""
import csv
import gzip
import io
import os
from pathlib import Path
from statistics import median
import subprocess
import sys

TRIALS = [(suite, mode, r) for suite, modes in (("binding", [0, 1, 2]), ("meshlets", [1, 3]))
          for r in range(5) for mode in (modes if r == 0 or r % 2 else modes[::-1])]


def validate(raw: bytes) -> bytes:
    rows: list[dict[str, int | float | str]] = []
    device = ""
    header, *windows = raw.decode().split("case=")
    assert not header
    for (suite, mode, r), chunk in zip(TRIALS, windows, strict=True):
        label, *lines = chunk.splitlines()
        assert label == f"{suite},{mode},{r}"
        assert not any(bad in chunk for bad in ("VUID-", "SYNC-HAZARD", "Validation Error", "ERROR / SPEC"))

        def fields(prefix: str) -> list[dict[str, int]]:
            result = []
            for line in lines:
                if line.startswith(prefix+"="):
                    parsed = {k: int(v) for k, v in (pair.split("=") for pair in line.split())}
                    assert len(parsed) == len(line.split()) and min(parsed.values()) >= 0
                    result.append(parsed)
            return result

        name, = [line[5:] for line in lines if line.startswith("name=")]
        features, = fields("vendor")
        identity = name+"/"+"/".join(str(features[k]) for k in ("vendor", "device", "driver"))
        device = device or identity
        assert device == identity and name and features["mode"] == mode
        assert features["nonuniform"] == (mode == 2) and features["mesh"] == (mode == 3)
        setup, = fields("setup")
        assert setup["triangles"] == 131072 and setup["draws"] == (64 if mode == 0 else 1)
        assert setup["retained"] == sum(x["allocation"] for x in fields("allocation"))
        if r == 0:
            assert fields("images") == [{"images": 12}]
            continue
        first, second = fields("drained")
        assert (first["drained"], second["drained"]) == (0, 1)
        samples = fields("step")
        assert [x["step"] for x in samples] == list(range(208))
        assert all(min(x[k] for k in ("record", "submit", "gpu")) > 0 and
                   x["record"]+x["submit"] <= x["wall"] for x in samples)
        row: dict[str, int | float | str] = dict(suite=suite, mode=mode, repeat=r, device=device,
            cold=samples[0]["wall"], fps=101e9/first["elapsed"], process=first["cpu"]//101)
        rss, = fields("rss")
        row.update(setup, **rss)
        for k in ("record", "submit", "wall", "gpu"):
            row[k] = median(x[k] for x in samples[6:107])
        for p in (50, 95, 99):
            row[f"latency{p}"] = sorted(x["wall"] for x in samples[107:])[p]
        rows.append(row)
    stream = io.StringIO()
    writer = csv.DictWriter(stream, list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    return stream.getvalue().encode()


if __name__ == "__main__":
    target = Path(sys.argv[1])
    if len(sys.argv) == 2:
        sys.stdout.buffer.write(validate(gzip.decompress(target.read_bytes())))
    else:
        dest = Path(sys.argv[2])
        dest.mkdir()
        log = bytearray()
        for suite, mode, r in TRIALS:
            title = f"case={suite},{mode},{r}"
            print(title, flush=True)
            result = subprocess.run([target, str(mode), str(int(r == 0))], stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, env=dict(os.environ, VK_LAYER_VALIDATE_SYNC="1"))
            if result.returncode:
                raise RuntimeError(result.stdout.decode())
            log.extend((title+"\n").encode()+result.stdout)
        archive = dest/"samples.log.gz"
        archive.write_bytes(gzip.compress(log, mtime=0))
        assert gzip.decompress(archive.read_bytes()) == log
        (dest/"summary.csv").write_bytes(validate(bytes(log)))
