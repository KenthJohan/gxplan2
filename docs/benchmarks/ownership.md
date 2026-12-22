# Renderer ownership and public API ergonomics

**6J · 2026-12-18 · `01241dd` plus this change.** The [renderer](../../vendor/vrx/README.md#managed-renderer) owns recording and execution storage. Passing an existing claimed SDL device keeps device ownership in the application. Shader creation, vertex layout, pass ordering, events and ECS updates stay with the caller.

[Reproduction](../../benchmarks/external/README.md#renderer-ownership) · [First series](../data/vrx-6j/samples.log.gz) · [First summary](../data/vrx-6j/summary.csv) · [Repeat](../data/vrx-6j/repeat/samples.log.gz) · [Repeat summary](../data/vrx-6j/repeat/summary.csv)

## Controls

Linux x86-64, Ryzen 7 7800X3D, RTX 5080, NVIDIA 620.73.04, SDL 3.5.0 Vulkan, GCC 15.3.0 `-O3`, one producer, inline optimized compilation and three slots. Each process creates its own device, hidden window and 800 × 600 offscreen target. The two renderer paths borrow that device and target. The application owns the texture and sampler objects. The [6I input generator](../../benchmarks/external/main.c) runs before the renderer clock. All configurations use one worker with capacity for N packets and N indexed payloads, N + 3 requests, 80N storage bytes rounded up to 256 and staging equal to the sum of the GPU budgets. Vertex and index partitions round the dynamic mesh sizes up to 256 bytes or take 256 bytes each when resident.

- **Low-level** uses the [6I](external.md#equal-physical-work) list, backend tables and imported resident geometry.
- **Explicit** uses renderer ownership with separate compile and submit calls.
- **Managed** uses the same renderer with a single end call. Both create persistent buffers with initial data in the resident series.

Each series alternates forward and reverse order twice per scene and residency. Setup spans renderer initialization through device idle. Five warm-up frames precede 101 continuous and 101 individually drained observations. Renderer wall time includes slot waits, packing, recording, compilation, validation, replay and submission. Aggregate CPU uses the process clock over the same work. Vulkan timestamps cover copies and rendering. Completed FPS uses the 101 continuous GPU end intervals including intervening preparation. Serialized latency ends after idle. The raw samples retain all stages. Readbacks after frames 1, 106 and 207 are outside these intervals. Every image is checked at visible sample points and compared byte for byte with the strict low-level reference for that series.

## Execution


The table uses the **repeat** after adding encoder rejection diagnostics. Each entry is the median of four run statistics. Paired columns give explicit / managed in µs except FPS. Wall Δ compares managed with explicit, followed by the explicit range divided by its median. P95 and P99 are nearest ranks within each run. These are short-run checks for repeatable changes, without a statistical equivalence bound.

| Workload | Low-level wall | Wall P50 | Wall Δ / spread | Wall P95 | Wall P99 | Process CPU P50 | GPU P50 | Completed FPS |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| matched repeated | 1040.1 | 1044.1 / 1043.3 | -0.1% / 2.2% | 1142.8 / 1174.0 | 1213.7 / 1277.4 | 1045.5 / 1044.8 | 184.4 / 184.6 | 870 / 868 |
| matched unique | 1720.1 | 1712.4 / 1714.8 | +0.1% / 2.8% | 1786.3 / 1868.7 | 1989.6 / 2013.2 | 1716.4 / 1717.8 | 250.2 / 250.1 | 548 / 546 |
| matched materials | 1895.6 | 1903.3 / 1898.9 | -0.2% / 3.1% | 1976.2 / 2010.8 | 2036.2 / 2055.9 | 1906.1 / 1901.5 | 185.3 / 184.7 | 498 / 496 |
| matched asteroids | 5396.2 | 5318.2 / 5326.8 | +0.2% / 2.8% | 5544.4 / 5770.7 | 5867.8 / 5989.3 | 5322.5 / 5327.9 | 756.4 / 757.4 | 148 / 146 |
| matched ui | 1468.2 | 1468.6 / 1460.9 | -0.5% / 2.7% | 1717.3 / 1589.5 | 2007.4 / 1900.3 | 1470.3 / 1463.0 | 156.4 / 156.6 | 544 / 550 |
| resident repeated | 67.3 | 69.7 / 70.2 | +0.7% / 6.9% | 79.1 / 92.0 | 138.7 / 137.5 | 70.5 / 71.0 | 41.0 / 40.8 | 6665 / 6886 |
| resident unique | 1624.3 | 1623.7 / 1617.1 | -0.4% / 2.0% | 1845.9 / 1771.8 | 2216.4 / 2191.7 | 1626.9 / 1619.1 | 214.9 / 215.0 | 570 / 580 |
| resident materials | 340.7 | 342.6 / 343.5 | +0.3% / 1.0% | 367.6 / 411.7 | 408.0 / 509.1 | 343.5 / 344.5 | 42.4 / 42.6 | 2358 / 2322 |
| resident asteroids | 486.2 | 518.2 / 478.6 | -7.6% / 10.4% | 609.3 / 570.2 | 729.2 / 604.5 | 521.9 / 479.4 | 181.0 / 180.4 | 519 / 538 |
| resident ui | 1454.7 | 1434.8 / 1433.3 | -0.1% / 2.5% | 1665.3 / 1563.4 | 1878.8 / 1791.0 | 1436.8 / 1435.3 | 153.7 / 154.0 | 558 / 560 |

Every managed wall median difference fit the explicit repeat spread in both series. The first matched unique wall P99 rose 8.6% against a 4.1% explicit spread. The repeat showed +1.2% against 21.7%. Resident material P95 instead rose 12.0% against 2.5% in the repeat, and throughput fell 1.5% against 0.7%. The first series showed −0.1% and +0.6% respectively.

### Checking tails

In a [six-order rotation](../data/vrx-6j/rotation/samples.log.gz) each API took each position twice. The [rotation summary](../data/vrx-6j/rotation/summary.csv) puts matched unique P99 at 1,839 / 1,898 µs (+3.2% vs 9.8% control spread). Resident materials reached 369.6 / 369.8 µs at P95 and 2,348 / 2,344 FPS. P99 remained higher at 392 / 453 µs (+15.6% vs 17.4% spread). Some variation was already present before the calls diverged.

The [paired test](../data/vrx-6j/paired/samples.log.gz) kept the renderer, producer and resident materials fixed, switching end calls every frame and reversing starting parity twice. Four processes each supplied 750 continuous and 750 drained observations per path after warm-up. The [run summaries](../data/vrx-6j/paired/summary.csv) give wall P50 / P95 / P99 of 339.8 / 370.9 / 405.8 µs with explicit calls and 340.1 / 365.7 / 407.6 µs with managed end. The compile-through-submit interval itself had P99 of 239.4 vs 233.1 µs. Drained latency P99 was 722 vs 780 µs, changing direction with starting parity. These checks do not reproduce a steady-state regression attributable to frame management. They give no guarantee about individual stalls, other hardware or multithreaded production.

Across the four series, 79,609 timestamped frames matched expected native draws, instances, regions and bytes. All 951 readbacks passed. Resident paths used one copy, matched paths three. The 50k asteroid workload retained the 1,000 / 1,001 draw variation in the resident path. Readbacks sample three frames per process, so the separate [6I wraparound check](vulkan.md#draw-order-and-wraparound) remains useful.

## Setup and storage

Median setup across the repeat's 40 processes per API was 263.6 / 264.8 / 264.5 ms for low-level / explicit / managed. This measurement includes device and window creation as well as shader and texture preparation. The low-level resident control batches its geometry into one copy submission. Renderer setup waits for two separate uploads. Static data is ready before the first draw. These totals cannot isolate per-copy synchronization cost.

The [allocation counters](../../benchmarks/external/main.c) recorded 13 / 527 / 527 setup heap calls for matched runs and two more each for resident buffers. The renderer adds its owner, one pipeline registration and 256 material registrations with copied sampler arrays. Warm-up used 9–35 calls. After warm-up every renderer path recorded zero. These counters cover direct executable calls, excluding SDL and the driver. Post-idle median process RSS was 168.6 / 168.8 / 168.9 MB. Per-scene live Vulkan allocation sizes agreed across paths (105.0–114.8 MB). These include pooled and host-visible memory and overlap RSS. Occupied T1, T2 and peak working bytes agreed at each frame ordinal. Median peak work ranged from 0.81 to 12.67 MB.

Moving meshes into persistent buffers removed two frame transfers. The 10k grids dropped from 1.46 MB to 0.80 MB, asteroids from 4.066 MB to 4.0 MB and UI from 800,068 B to 800,000 B. Resident unique meshes retained all 10k draws, with managed GPU time falling from 250 to 215 µs. This matches the direction of the [100k residency control](staging.md#resident-geometry-and-dynamic-updates) at one tenth its grid size. Other resident scenes can also change grouping, so their total savings include changes in draw count.

## Shared checks

All nine [library suites](../../vendor/vrx/README.md#tests) passed with warnings as errors. The [renderer suite](../../vendor/vrx/tests/renderer.c) also passed address, undefined behavior and leak sanitizers. Checks included stale bindings, release while recording, reuse across outstanding fences, borrowed buffers and sampler lifetimes, failed setup and submission, teardown retry, encoder expiry, budget errors, reference mode and executor dispatch. Bake library and recursive rebuilds, both example rebuilds and the Flecs benchmark rebuild passed. Installed public headers matched their sources and both examples compiled against them with Clang 19. Formatting, shell syntax, strict mypy 2.5.0 by benchmark directory, Doxygen and nine Mermaid renders passed. The low-level GPU smoke test matched 480,000 pixels and recorded 12 timestamped frames.

The [triangle](../data/vrx-6j/triangle.log) and [Flecs](../data/vrx-6j/flecs_instancing.log) each recorded one copy per frame for 12 frames, 80 and 960 bytes respectively. To reproduce, compile the Vulkan timing layer with GNU C11, `-O2 -fPIC -shared` and no benchmark defines, as in [the GPU runner](../../benchmarks/run.sh). Put `timing.so` and [the manifest](../../benchmarks/support/gpu/vrx_timing.json) together, export that directory as `VK_ADD_LAYER_PATH` and set `VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing`. Run each example with `bake run examples/triangle -- --frames 12` or `bake run examples/flecs_instancing -- --frames 12`.

The [standard CPU comparison](../benchmarks.md#sources-and-measurement-boundaries) uses GCC `-O2` and SDL doubles through compile, separate from the real-device series. All 32 [before](../data/vrx-6j/before.csv), [after](../data/vrx-6j/after.csv) and [6I](../data/vrx-6i/after.csv) rows agreed on draws, instances, copies, transfer, peak and T2 bytes. Median row CPU change was −1.1% vs before and −0.4% vs 6I. All 22 shared [M1](../data/vrx-baseline.csv) rows retained draws and instances. The 20 nonempty rows transferred one third the bytes. Optimized single-worker identical took 2.08 ms vs 2.15 ms in 6I and 3.24 ms in M1. Empty took 531 ns vs 641 and 160 ns. M1 omitted backend begin and had fewer validation and ownership responsibilities.

The optimized 16 MiB upload-only row rose from 167 to 185 µs vs 137 µs in 6I. Recording consumed 183 µs in the slower run. This row exercises the existing allocator with no draws or managed calls. Two fresh `bash benchmarks/run.sh` repeats measured [165 µs](../data/vrx-6j/standard-1.csv) and [147 µs](../data/vrx-6j/standard-2.csv). The spread limits comparisons of memory write time across sessions.
