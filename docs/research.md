# VRX design references

These sources inform the [implementation roadmap](../TODO.md).

- **Recording and ordering** — [bgfx source](https://github.com/bkaradzic/bgfx/tree/master/src), [Bevy sorted and binned phases](https://docs.rs/bevy/latest/bevy/render/render_phase/trait.PhaseItem.html), [Filament renderer](https://github.com/google/filament/tree/main/filament/src)
- **Resource management** — [SDL GPU transfer and cycling guidance](https://wiki.libsdl.org/SDL3/CategoryGPU)
- **Scheduling and lifetimes** — [Frostbite FrameGraph, GDC 2017](https://media.gdcvault.com/gdc2017/Presentations/ODonnell_Yuriy_FrameGraph.pdf), [Unreal Engine RDG](https://dev.epicgames.com/documentation/en-us/unreal-engine/render-dependency-graph-in-unreal-engine), [Granite](https://github.com/Themaister/Granite)
- **GPU-driven rendering** — [The Forge](https://github.com/ConfettiFX/The-Forge)
