"""Instrument disposable 7H archives. All builds use the Flecs entity packer."""
from pathlib import Path
import shutil
import sys

arm = sys.argv[1]
tools = Path(__file__).resolve().parents[1]
src = Path("vendor/vrx/src")
bench = Path("benchmarks/external")
flecs = Path("benchmarks/flecs/src")
checked = arm in ("owner", "frozen")
byte = arm not in ("7g", "matrix")


def replace(file: Path, old: str, new: str) -> None:
    data = file.read_text()
    assert data.count(old) == 1, (file, old)
    file.write_text(data.replace(old, new))


if byte:
    shutil.copy(tools.parents[1] / "support/rendering/triangle_vert.h", "support/rendering/")
if arm in ("bytes", "next"):
    # Change just the unit in the archived shader interface. Preserve
    # the 64-byte layout and validation of absolute alignment in this arm.
    instances = src / "compiler/instances.c"
    header = src / "resources/upload.h"
    instances.write_text(instances.read_text().replace(" / VRX_TRANSFORM_BYTES;", ";")
                         .replace("base + local + k", "base + (local + k) * VRX_TRANSFORM_BYTES"))
    replace(header, "index > UINT32_MAX / VRX_TRANSFORM_BYTES", "index % VRX_TRANSFORM_BYTES")
    replace(header, "offset = index * VRX_TRANSFORM_BYTES", "offset = index")
    if arm == "next":
        before, after = header.read_text().split("/* Return the exact reservation")
        header.write_text(before + "typedef struct { uint32_t start, end, next; } vrx_cursor_t;\n"
                          + "/* Return the exact reservation" + after.replace("vrx_useful_range_t", "vrx_cursor_t"))
        allocator = src / "resources/frame_allocator.c"
        for file in (allocator, instances, src / "compiler/validate.c", src / "backend/validate.c"):
            file.write_text(file.read_text().replace("vrx_useful_range_t", "vrx_cursor_t"))
        replace(allocator, "lo + (hi - lo) / 2", "range->next < hi && range->next >= lo ? range->next : lo + (hi - lo) / 2")
        replace(allocator, "start + request->bytes};", "start + request->bytes, mid + 1};")

# Historical allocators do not return owner IDs. Use identical Instance
# spacing and omit just the unavailable output of the entity packer.
shutil.copy(tools.parent / "flecs/src/pack.h", flecs)
if not checked:
    replace(flecs / "Vrx.h", "Matrix             model;", "Matrix             model;\n    uint32_t instance_owner;")
    replace(flecs / "pack.h", "item->instance_owner = slice.instance_owner;", "")

file = bench / "sdl.c"
s = file.read_text()
a, b = s.index("static inline void encode("), s.index("static void render_vrx(")
s = s[:a] + s[b:]
a, b = s.index("vrx_gring_slice_t m;"), s.index("uint64_t            recorded")
s = s[:a] + '#include "producer.h"\n    ' + s[b:]
s = s.replace("static Draw               bins[MESHES];", '#include "../flecs/src/pack.h"\nstatic unsigned arrays, permuted, reference;')
s = s.replace("if (!native)\n\t\tsetup(s, false, managed);", """
    arrays = atoi(getenv("VRX_ARRAYS"));
    permuted = atoi(getenv("VRX_PERMUTED"));
    reference = atoi(getenv("VRX_REFERENCE"));
    REQUIRE(!renderer && !s->pool && !s->binned && s->count == 10000 && arrays && !(s->count % arrays));
    if (!native) setup(s, false, managed);""")
s = s.replace("s->count + 3};", "s->count + (reference ? arrays : 0) + 3};")
s = s.replace("mode = s->controls.reference ?", "mode = reference ?")
s = s.replace("o->emit  = stats.emit_ns;", """
    REQUIRE(stats.input_draws == 10000 && stats.instances == 10000);
    REQUIRE(stats.requested_copies == arrays + stats.emitted_draws + (s->resident ? 0u : 2u));
    REQUIRE(stats.emitted_copies == (reference ? stats.requested_copies : s->resident ? 1u : 3u));
    o->emit = stats.emit_ns;""")
assert "static unsigned arrays" in s and "arrays = atoi" in s
file.write_text(s)
