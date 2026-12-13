# VRX triangle

Run from the repository root with `bake run apps/demo1`. Close the window to
exit. The demo requires SDL 3 GPU support and a Vulkan driver supporting
SPIR-V. For a bounded smoke test, run the built executable with `--frames 3`.

The demo draws a triangle and particle grid to an offscreen color/depth target,
then samples that target into the swapchain. It recreates targets on resize.
Run at least four frames to exercise reuse of a ring slot. To test two windows
sharing one backend and resize them independently, run the built executable
with `--frames 5 --two-windows --resize-test`.
The shader sources are in `shaders/`. After changing them, regenerate the
embedded headers from the repository root with:

```sh
glslangValidator -V --vn triangle_vert -o apps/demo1/src/triangle_vert.h apps/demo1/shaders/triangle.vert
glslangValidator -V --vn triangle_frag -o apps/demo1/src/triangle_frag.h apps/demo1/shaders/triangle.frag
glslangValidator -V --vn particles_vert -o apps/demo1/src/particles_vert.h apps/demo1/shaders/particles.vert
glslangValidator -V --vn fullscreen_vert -o apps/demo1/src/fullscreen_vert.h apps/demo1/shaders/fullscreen.vert
glslangValidator -V --vn fullscreen_frag -o apps/demo1/src/fullscreen_frag.h apps/demo1/shaders/fullscreen.frag
```
