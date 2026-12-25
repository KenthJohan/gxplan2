"""Build the two isolated 8B controls from the actual old and new implementations."""
from pathlib import Path
import subprocess
import sys

PATH = Path("vendor/vrx/src/compiler")
OLD = "5a119db"


def section(src: str, start: str, end: str) -> str:
    return src[src.index(start):src.index(end, src.index(start))]


def replace(src: str, key: str, value: str) -> str:
    if src.count(key) != 1:
        raise ValueError(key)
    return src.replace(key, value)


def generate(out: Path, variant: str) -> None:
    plan = (PATH / "execution.c").read_text()
    frame = (PATH / "instantiate.c").read_text()
    old = subprocess.check_output(["git", "show", f"{OLD}:{PATH}/instantiate.c"], text=True)
    setup = []
    if variant in ("old", "reads"):
        frame = replace(frame, section(frame, "static bool sharing", "/* Resolve a declaration"),
                        section(old, "static bool sharing", "/* Resolve a declaration"))
        frame = replace(frame, section(frame, "if (!aliases", "/* Only one group"), "")
        plan = replace(plan, section(plan, "static int by_key", "static bool index_reads"), "")
    else:
        setup.append("!binding_classes(p)")
    if variant in ("old", "slots", "pairs"):
        frame = replace(frame, section(frame, "static bool permitted", "bool vrx_instantiate"),
                        section(old, "static bool permitted", "bool vrx_instantiate"))
        frame = replace(frame, "render(p->reads + i, group.work->accesses, ", "render(")
        plan = replace(plan, section(plan, "static bool index_reads", "static bool compile("), "")
    else:
        setup.append("!index_reads(p)")
    plan = replace(plan, "!binding_classes(p) || !index_reads(p)", " || ".join(setup) or "false")
    if variant == "pairs":
        # Identical representative checks and backing sort. Visit every
        # earlier interval of the same backing, including disjoint buffers.
        frame = replace(frame, section(frame, "} else if (a.kind == VRX_BUFFER_RANGE)", "} else {\n\t\t\tfor"), "")
    (out / "execution.c").write_text(plan)
    (out / "instantiate.c").write_text(frame)
    # Diagnostic build only. Include sorting and key comparisons in the
    # sharing interval. Never print or count inside throughput builds.
    frame = """#include <SDL3/SDL_timer.h>
#include <stdio.h>
static unsigned pairs, comparisons, checks, ranges, same, lengths;
""" + frame
    frame = replace(frame, "const vrx_joined_t         *s = r->joined;", """const vrx_joined_t *s = r->joined;
    pairs = comparisons = checks = ranges = same = lengths = 0;
    Uint64 begin = SDL_GetTicksNS(), permissions = 0;""")
    frame = replace(frame, "/* Only one group", "Uint64 sharing_ns = SDL_GetTicksNS() - begin;\n\t/* Only one group")
    frame = replace(frame, "if (!render(", "Uint64 start = SDL_GetTicksNS();\n\t\t\tif (!render(")
    frame = replace(frame, "s->renders + i))\n\t\t\t\treturn false;",
                    "s->renders + i))\n\t\t\t\treturn false;\n\t\t\tpermissions += SDL_GetTicksNS() - start;")
    frame = frame[:frame.rindex("return true;")] + """
    printf("sharing=%llu permissions=%llu pairs=%u sort=%u checks=%u ranges=%u slot=%u length=%u\\n",
       (unsigned long long)sharing_ns, (unsigned long long)permissions, pairs, comparisons, checks, ranges, same, lengths);
    return true;
}
"""
    frame = frame.replace("if (a.kind != b.kind)", "++comparisons; if (a.kind != b.kind)")
    frame = frame.replace("if (c.slot != i) {", "if (c.slot != i) { ++same;")
    frame = frame.replace("if (c.length != i &&", "lengths += c.length != i; if (c.length != i &&")
    frame = frame.replace("for (uint32_t j = 0; j < i; ++j) {", "for (uint32_t j = 0; j < i; ++j) { ++pairs;")
    frame = frame.replace("if (decl[i].slot !=", "if ((++pairs, decl[i].slot) !=")
    frame = frame.replace("if (a.buffer.byte_offset < end", "++pairs; if (a.buffer.byte_offset < end")
    frame = replace(frame, "const vrx_access_t *a = w->accesses", "++checks; const vrx_access_t *a = w->accesses")
    frame = replace(frame, "vrx_region_resolve(a->range, &range)", "(++ranges, vrx_region_resolve(a->range, &range))")
    (out / "diagnostic.c").write_text(frame)


if __name__ == "__main__":
    generate(Path(sys.argv[1]), sys.argv[2])
