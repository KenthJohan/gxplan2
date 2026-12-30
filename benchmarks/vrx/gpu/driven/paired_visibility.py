"""Alternate two already-audited visibility builds by case and reverse both orders."""
import gzip
import os
from pathlib import Path
import subprocess
import sys
from visibility import series, summary

out = Path(sys.argv[1]).resolve()
variants = ("light", "counted")
names = ("previous", "selected")
data = {(name, v): bytearray() for v in variants for name in names}
for s, a, t, j in series():
    label = f"case={s},{a},{t},{j}"
    for v in variants if j == 1 else variants[::-1]:
        for name in names if j == 1 else names[::-1]:
            print(label, v, name, flush=True)
            build = out / (name+"-"+v)
            env = dict(os.environ, VK_ADD_LAYER_PATH=str(build), VK_INSTANCE_LAYERS="VK_LAYER_VRX_timing")
            trace = subprocess.check_output([build/"visibility", str(a), str(t), str(s)],
                                            stderr=subprocess.STDOUT, env=env)
            data[name, v] += (label+"\n").encode() + trace
for (name, v), buf in data.items():
    p = out / "paired94" / (name+"-"+v)
    p.mkdir(parents=True)
    raw = bytes(buf)
    archive = p/"samples.log.gz"
    archive.write_bytes(gzip.compress(raw, mtime=0))
    assert gzip.decompress(archive.read_bytes()) == raw
    (p/"summary.csv").write_bytes(summary(raw, v=="light"))
