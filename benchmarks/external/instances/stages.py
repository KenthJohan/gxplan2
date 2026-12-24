"""Time reservation and the ordered packet walk only in disposable 7H builds."""
from pathlib import Path
import sys


def insert(file: str, marker: str, code: str) -> None:
    path = Path(file)
    source = path.read_text()
    assert source.count(marker) == 1, (file, marker)
    path.write_text(source.replace(marker, code + "\n" + marker))


probes = "benchmarks/external/probes.c"
insert(probes, "\treturn error;", "    measuring->validation.allocate_ns = list->stats.allocate_ns;")
if sys.argv[1] in ("owner", "frozen"):
    instances = "vendor/vrx/src/compiler/instances.c"
    insert(instances, '#include "plan.h"', """#include <SDL3/SDL.h>
uint64_t selection_reserve, selection_walk;""")
    insert(instances, "\tif (count > plan->selection_capacity)", "    uint64_t start = SDL_GetTicksNS();")
    insert(instances, "\tif (!plan->graph)", """    uint64_t reserved = SDL_GetTicksNS();
    selection_reserve = reserved - start;""")
    insert(instances, "\t\treturn true;\n\t}\n\t/* Graph lowering", "        selection_walk = SDL_GetTicksNS() - reserved;")
    insert(probes, "\treturn error;", """    extern uint64_t selection_reserve, selection_walk;
    const vrx_upload_plan_t *p = list->ring->uploads;
    measuring->validation.reserve_ns = selection_reserve;
    measuring->validation.walk_ns = selection_walk;
    measuring->validation.selection_bytes = p->selection_count * sizeof(*p->selections);
    measuring->validation.capacity_bytes = p->selection_capacity * sizeof(*p->selections);""")
