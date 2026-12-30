"""Generate two host-only probes from the measured GCC 15.3 validator.

At .L171, r9 holds the first record until copied to rbx. The only call
inside the loop can overwrite r9. At .L163 it is reloaded from r13.
Both probes load the logical layout flag on entry and after a cache miss.
Only the three-byte compare differs. Never link either probe into VRX.
"""
import hashlib
from pathlib import Path
import sys

root = Path(sys.argv[1])
assembly = (root/"3.s").read_bytes()
if hashlib.sha256(assembly).hexdigest() != "13f668c4296dfe83223bbbec2f90705ff48349bf2ea97090c0798cedf1f15a8c":
    raise ValueError("unreviewed compiler output for the operand comparison")
start, loop = assembly.decode().split(".L171:\n")
loop, end = loop.split(".L173:\n")
for statement in ("movq\t%r9, %rbx", "call\tvrx_resolve_owner"):
    loop = loop.replace(statement, statement+"\n\tmovzbl\t(%rsp), %r9d")
for name, source in [("stack", "(%rsp)"), ("register", "%r9b")]:
    body = loop.replace("cmpb\t(%rsp), %al", f"cmpb\t{source}, %al")
    (root/(name+".s")).write_text(start+".L171:\n"+body+".L173:\n"+end)
