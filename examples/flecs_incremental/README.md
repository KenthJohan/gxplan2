# Two revisions of a Flecs scene

The left robot shows the previous published revision. The right robot
shows the current one. Both use the same camera and palette.

![The eye material changes from gold on the left to mint on the right.](../../docs/data/vrx-flecs-incremental/robots.png)

Run from the repository root with Flecs available to Bake, SDL3 and Vulkan.

```sh
bake rebuild examples/flecs_incremental
bake run examples/flecs_incremental
bake run examples/flecs_incremental -- --full --vulkan --frames 12
```

| Control | Effect |
|---|---|
| Space | Pause or resume automatic edits |
| Right | Pause and step through one edit |
| F | Switch between incremental extraction and a full rebuild on the next edit |
| Esc | Quit |
| `--full` | Start with full rebuilds |
| `--vulkan` | Use native Vulkan instead of SDL GPU |
| `--frames N` | Advance one step per frame and exit after N frames |

## What to watch

The example advances every 2.4 seconds. The title shows both revision
numbers, the last action and the antenna's handle generation. Zero marks
a vacant slot. **Next** shows which mode will process the next edit.

Slot numbers start at zero, with eleven tiles per row. **CPU writes**
lists the inclusive slot ranges from
[`vrx_elements_changed`](../../vendor/vrx/include/vrx/vrx_elements.h) for
the current publication. **Upload** shows the compiled transfer bytes for
this frame, including matrices and generated instance indices for both views.

1. Change the eye material. Incremental extraction writes four runs
   (`47-48 50-51 58-59 61-62`). A full rebuild writes `0-98`.
2. Add a tag to the antenna at slot 5. Flecs moves it to another table.
   The tag rotates the tile. The handle stays the same and incremental
   extraction writes no descriptions. Both views together still upload
   198 matrices and instance indices, or 15,840 bytes.
3. Delete the antenna. The left robot still has its original antenna.
4. Insert a new antenna at slot 5. Its generation differs from the old one.
5. Try another replacement and cancel it. Both revision numbers, the
   published writes and the antenna handle stay as they were.

## How Flecs draws both views

[Main](src/main.c) creates the world, imports both modules and calls
`ecs_progress` once per frame. The [Tiles module](src/Tiles.h) defines
the grid position (`Tile`), `Color` and the `Tilted` tag without any
renderer dependency. The script selects the eyes by tag and the antenna
by name.

The [Vrx module](src/Vrx.c) uses Flecs's `With` relationship to attach
a `VrxElement` handle when an entity gains `Tile`. The `VrxRender`
singleton owns the published tables, palette and frame encoder.

The script makes changes between `begin_edit` and `publish_edit`.
Incremental edits observe color changes. Full rebuilds visit every live
tile. Both paths remove deleted occupants and preserve surviving handles.
Before changing the world, the module saves the handles, positions and
tilts for the left view. It keeps no array of entity IDs. Cancelling a
proposed replacement discards a private edit without changing either
view or any entity.

| Flecs system | Inputs | Draws |
|---|---|---|
| `DrawPrevious` in `EcsPreStore` | Saved handles and poses | Left robot, including any tile deleted since publication |
| `DrawTiles` in `EcsOnStore` | Live tile entities, their handles and optional `Tilted` tag | Right robot |

Both systems resolve colors from their own published table. The shared
indexed shader reads vertex colors, so each palette entry pairs a managed
material with a resident, precolored tile. All entries stay available to
both views. Every frame repacks both views, even while paused. The
[element contract](../../vendor/vrx/README.md#persistent-render-descriptions)
describes the separate CPU and GPU lifetimes.
