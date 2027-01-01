# VRX source layout and public API

Milestone 24 closed on 2027-01-01 on `work-model`. The [layout](../data/vrx-24/layout/checks.txt)
and [private names](../data/vrx-24/names/checks.txt) preceded the public changes
above `038d028`. See the [reproduction commands](../data/vrx-24/api/checks.txt),
[Work ownership](../../vendor/vrx/WORK.md#input-and-ownership) and
[renderer migration guide](../../vendor/vrx/README.md#public-api-migration).

## Caller audit

The [package](../architecture.md#package-layout) still builds one archive.
The portable compiler and renderer supply their own facts to one Work
graph driver and one fixed-order batch scheduler. A frame retains the
plan revision and borrows its selected schedule. Frame selection and
revision ownership have separate release operations.

All three managed begin calls now open a generation and return success.
Selecting an encoder is a separate operation. Removing encoder-based
cancel and present removed the recording's pointer back to the renderer.
The compiler accepts an optional synchronous executor. The managed caller
passes it through directly. Both paths validate the same options. The
private threshold override remains in use by the six-stage fault tests.

| Existing control | Result |
|---|---|
| [Work](../data/vrx-23/state/observations.log.gz) | GCC and Clang matched 19,441 calls, including reads, exits, effects, lifetimes, diagnostics, cuts and replay. Allocation counts and requested bytes matched. |
| [Graph](../data/vrx-12.4/cpu/before-graph.txt) and [plan](../data/vrx-23/renderer/plans.txt) | Matched 955 and 39 projections, including 43 rejections. All 955 inspection allocation records matched. [Reuse](../../vendor/vrx/tests/reuse.c) checked one declaration pass per build, one projection per choice and no rebuild per reused frame. |
| [Planning](../../vendor/vrx/tests/planning.c) and [managed recording](../../vendor/vrx/tests/renderer.c) | Invalid executors failed before sealing. One worker stayed inline. A failed joined validation or instance dispatch cleared publication and rolled back to the sealed producer ranges. Public retry matched inline command and staging bytes. Stale encoders could neither add a root nor record a draw. |
| [Headless reports](../data/vrx-22/native/) and [device audits](../data/vrx-12.4/after/audit/) | Six reports matched byte for byte. The working tree and the `ea437e3` control reproduced all audit files, including 52 fresh, 52 plan and 48 chain rows, commands, tables and output hashes. |
| [Full renderer](../data/vrx-24/api/full.log.gz), [RTX](../data/vrx-24/api/placement-nvidia.log.gz) and [Radeon](../data/vrx-24/api/placement-radeon.log.gz) | Both backends passed images, readbacks, corruption and retry. Vulkan lifetime and recovery passed. Both GPUs passed all eight placements in both modes. |

Historical probes use the API of their own library. The [bottleneck build](../../benchmarks/vrx/gpu/bottleneck/build.sh)
always exports `cc82332`. The [host](../../benchmarks/vrx/gpu/driven/host.sh)
and [validation](../../benchmarks/vrx/gpu/validation/build.sh) runners compile
the sealed host probe only with historical sources. The [fresh graph arm](../../benchmarks/vrx/gpu/graph/fresh.patch)
updates the 7I application's frame boundary in a separate build directory.
The original 7I comparison still uses its own recorder and library.

## Source and linked size

All files under each VRX directory, excluding generated `bake_config.h`.
Each cell gives lines and bytes. The final column measures 24.3 alone.

| Directory | Before 24 · `7d3d8c2` | Before 24.3 · `038d028` | Final | Change in 24.3 |
|---|---:|---:|---:|---:|
| Public headers | 2,409 / 116,009 | 2,409 / 116,009 | 2,377 / 114,535 | −32 / −1,474 |
| Production sources | 13,804 / 524,805 | 13,808 / 527,069 | 13,769 / 525,931 | −39 / −1,138 |
| Tests and runners | 26,138 / 1,086,698 | 26,154 / 1,089,445 | 26,219 / 1,093,470 | +65 / +4,025 |

At GCC 15.3 `-O2` the linked renderer core grew from 135,366 B at both
controls to 135,430 B. The [Milestone 23 boundary](graph-closure.md#source-and-linked-size)
links an empty main with all renderer objects except native device backends,
GNU C11 and pthreads. Five fewer public functions did not reduce linked
text. The private recording fell from 704 to 696 B on x86-64. The command
list stayed at 344 B. Traversal complexity, scratch policy and thresholds
are unchanged. The 10k-event Work control retained 639,976 B and used
880,000 temporary B.

With the same 24.2 consumer changing only the finalizer spelling, Work
`.text` stayed at 17,830 B with GCC and 17,226 B with Clang 19 under
`-std=c11 -O2 -g`. The [installed consumer test](../../vendor/vrx/tests/work/consumer.c)
also checks every pointer and count after finalization. With those extra
checks its links were 17,958 and 17,338 B.

## Standard smoke comparison

Reused the [Milestone 23 smoke](../data/vrx-23/closure/after-smoke.log.gz)
and [original CPU baseline](../data/vrx-baseline.csv). All 32 [current CPU
rows](../data/vrx-24/api/cpu.csv) matched Milestone 23 on result, draws,
bindings, copies, transfer bytes, peak working bytes and T1/T2 sizes.
On the Ryzen 7 7800X3D the standard GCC `-O2` runner reports the middle
elapsed trial from begin through compilation after warm-up, five trials
or 101 for two inputs. The median of per-case ratios to Milestone 23 was
1.005 elapsed and 0.997 compile. Across 22 common keys the median elapsed
ratio to Milestone 1 was 0.768.

| One worker, optimized | [Milestone 1](early.md#1-establish-correctness-and-performance-baselines) | Milestone 23 | Milestone 24 |
|---|---:|---:|---:|
| Empty CPU ns | 160 | 521 | 641 |
| Sorted 100k CPU ms | 3.228 | 2.345 | 2.465 |
| Sorted 100k compile ms | 1.083 | 0.887 | 0.886 |
| Sorted 100k peak B | 15,725,164 | 20,800,372 | 20,800,372 |
| Smoke GPU µs / CPU ms including waits | 10.048 / 15.19 | 7.968 / 16.59 | 9.824 / 16.43 |

The [Bake debug smoke](../data/vrx-24/api/frames.log) matched 480,000 pixels
and returned twelve positive RTX 5080 GPU timestamps. The slowest of the
twelve paced frames rose from 18.49 to 25.21 ms including waits. The
longest GPU interval rose from 11.55 to 13.28 µs. With twelve samples
the nearest-rank P95 and P99 both equal the maximum. Milestone 1 has
no comparable tail or graph series. Replay, synchronization and scheduling
are unchanged. The [paired completed frames](graph-closure.md#paired-completed-frames)
remain the last throughput comparison.

Empty CPU and smoke GPU medians rose relative to Milestone 23.
The largest CPU ratio was 1.306 for four-worker transparent draws, where
synchronization rose from 47.2 to 61.5 µs. Single runs cannot establish
a regression or attribute these differences to the API. Milestone 1
omitted backend setup and copied 24 MB for the sorted scene against 8 MB
today. The larger peak and cost of empty frames remain. No new performance
experiment ran. The earlier [fresh resident throughput losses](graph-closure.md#limits-and-repeated-losses)
remain unresolved.
