# Frame allocation and layout ownership

7H.2 on `441c529` plus this change, 2026-12-22. [Benchmark index](../benchmarks.md) · [Contract](../../vendor/vrx/README.md#frame-allocation) · [7H.1 controls](command-validation.md#matched-work)

A byte of coverage per matrix could certify a draw spanning two unrelated arrays. It also lost the application's layout identity. VRX now records one owner per instance reservation alongside the original request log. The compiler checks every packet before culling. Submission checks actual indices against the bound pipeline before unmap. Both walks cache the last exact reservation and invalidate that proof on a pipeline change.

**One large array is the favorable case.** Its ownership entry costs 16 active bytes and has good lookup locality. The tradeoffs are greater reserved capacity, slower individual small writes and expensive lookups across many separate arrays. The 64-byte matrix shader and absolute matrix indices stay fixed here. This is the matrix control for [7H.3](../../TODO.md#7h3-instance-addressing-and-independent-validation).

## Paired matrix workloads

[Raw samples](../vrx-7h2/gpu/samples.log.gz) · [Windows and percentiles](../vrx-7h2/gpu/summary.csv) · [Matched differences](../vrx-7h2/gpu/pairs.csv) · [Validator addresses and shader digests](../vrx-7h2/positions.log)

Compare pinned 7G `6372011` with this tree. Both use the same Flecs `fa6554710`, 7G measurement layers and shaders. Linux x86-64, Ryzen 7 7800X3D, RTX 5080, NVIDIA 620.73.04, SDL 3.5.0, Vulkan 1.4.357, GCC 15.3.0, GNU C11, `-O3 -DNDEBUG -DFLECS_NDEBUG -pthread`. No GPU clock lock or process affinity. One producer records 10,000 indexed packets into an explicit frame. The optimized compiler runs inline. Producer grouping is disabled in both builds so the repeated mesh tests compiler batching.

Two strict 7G SDL reference runs and 32 four-frame audits checked complete 800 × 600 images on frames 1 and 4, raw T2, decoded operands and generated records. The latter comparisons use CRC32 with collision risk. All audits matched within each scene. The native audit also checked binding counts, unique mesh addresses and transfer placement. Both scenes used 660,000 B of resident geometry. A single upload from memory flags 14 to 1 carried all 640,000 B of matrices and 160,000 B of generated records with no padding.

| Resident scene | T1 B | T2 B | Physical draws | Vertex / index binds | SDL / Vulkan descriptor binds | Requests → copies |
|---|---:|---:|---:|---:|---:|---:|
| Unique | 800,000 | 680,140 | 10,000 | 10,000 / 10,000 | 40,000 / 10,002 | 10,001 → 1 |
| Shared | 800,000 | 208 | 1 | 1 / 1 | 4 / 3 | 2 → 1 |

Each timing process used one cold frame, four warm-ups, 101 continuous frames and 101 individually drained frames. Reverse case and counter order on the second pass. Light disables the native draw counter while retaining transfer and timestamp measurements. Both real validator entry points move together to offsets 0, 16, 32 and 48 modulo 64. Diagnostic walks are disabled. The compiler clock covers packet validation after resource resolution. The submission clock surrounds the entire command validator before unmap, excluding replay. Wall time runs from the end of preparation through submission including slot waits. Process CPU divides the continuous window by 101. GPU timestamps include uploads and rendering. Completed FPS includes gaps.

Each cell gives 7G → 7H.2, the median of eight process results per build. Stage columns use continuous P50s in µs. The linked summary also reports P95, P99 and drained latency. With 101 samples P99 is the second slowest observation.

| Scene | Backend | Counter | Compiler validation | Submission validation | Wall | CPU | GPU | FPS |
|---|---|---|---:|---:|---:|---:|---:|---:|
| Unique | SDL | On | 49.33 → 55.76 | 234.24 → 230.62 | 1594 → 1621 | 1693 → 1706 | 214.74 → 214.91 | 590 → 587 |
| Unique | SDL | Light | 49.70 → 56.64 | 235.72 → 229.73 | 1590 → 1599 | 1682 → 1685 | 214.88 → 214.96 | 595 → 594 |
| Unique | Vulkan | On | 49.59 → 55.75 | 233.76 → 228.99 | 1233 → 1236 | 1324 → 1328 | 201.62 → 201.66 | 755 → 751 |
| Unique | Vulkan | Light | 49.14 → 55.59 | 232.55 → 230.96 | 1207 → 1218 | 1303 → 1304 | 200.70 → 201.15 | 766 → 765 |
| Shared | SDL | On | 27.35 → 36.62 | 10.12 → 9.02 | 230 → 231 | 310 → 313 | 40.51 → 40.56 | 3227 → 3200 |
| Shared | SDL | Light | 27.40 → 36.82 | 10.13 → 9.00 | 229 → 230 | 310 → 314 | 40.61 → 40.45 | 3233 → 3175 |
| Shared | Vulkan | On | 27.38 → 37.05 | 10.15 → 9.10 | 237 → 244 | 320 → 325 | 41.50 → 40.93 | 3127 → 3079 |
| Shared | Vulkan | Light | 27.56 → 36.69 | 10.08 → 9.03 | 237 → 231 | 319 → 314 | 42.86 → 42.32 | 3140 → 3182 |

Pair by scene, backend, order, counter and offset before taking differences. Compiler validation increased in all 64 pairs. Unique draws added a median 6.60 µs on SDL and 6.35 µs on Vulkan. Shared draws added 9.27 and 9.17 µs. Submission validation changed by −5.49 and −2.69 µs for unique draws, −1.05 and −0.97 µs for shared draws. **Submission deltas changed sign with placement.** At offsets 32 and 48, unique SDL medians moved from −15.56 to +7.15 µs and Vulkan from −10.44 to +6.45 µs. The shared case slowed at offset 16 on both. Entry alignment leaves internal branch placement and other functions uncontrolled. These numbers cannot isolate the cost of one comparison.

## Allocation and lookup

[Raw CPU samples](../vrx-7h2/cpu/) · [Percentiles](../vrx-7h2/cpu/summary.csv) · [Isolated probe](../../benchmarks/vrx/cpu/vrx_allocation.c)

GCC `-O2 -pthread`, assertions enabled, CPUs 0–7. Run 7G then 7H.2, then the reverse order, one warm-up and 101 samples per configuration. Report the median of the two process percentiles. Slot 1 has a nonzero base. Allocate 10k matrices in equal arrays. The reservation timer includes checking the returned request, offset and size. Reset, allocation and the two 10k-index lookup walks use separate clocks. No payload fill, recording or replay. The walks start with an empty cache and verify every hit. The permutation visits `(7919 * i) % 10000`. Times below are µs per complete operation, 7G → 7H.2. Very short intervals approach the clock floor.

| Arrays | Active ownership B | Allocate | Sequential lookup | Permuted lookup |
|---:|---:|---:|---:|---:|
| 1 | 12,500 → 16 | 0.090 → 0.030 | 3.79 → 6.00 | 3.66 → 6.01 |
| 100 | 12,500 → 1,600 | 0.772 → 0.737 | 3.80 → 8.59 | 3.66 → 71.75 |
| 10,000 | 12,500 → 160,000 | 70.85 → 72.02 | 3.85 → 305.93 | 3.66 → 730.14 |

Reset fell from 110 to 30 ns with the bitmap clear removed. Each request still costs 16 B. Fixed plan storage including the former transform registry changed from 320 to 312 B. A typed entry costs 16 B for the request index and layout triple. The allocator preallocates one entry per possible instance request, bounded by the request budget and the staging and storage capacities in four-byte words. The 800,000 B storage and 10,003 request limits reserve **160,048 B versus 12,500 B** even for a single array. Compiler peak counts live entries. For unique / shared draws it fell from 2,972,768 / 1,932,872 B to 2,960,284 / 1,920,388 B. This excludes unused reserved capacity. A miss does a binary search through owners and original requests. The integrated cases use a single array and give no assurance about scattered per-entity allocations.

## Small writes and persistent workers

Keep [slot-resolved bases](placement.md#cpu-regression-investigation) and the [specialized single-write path](compiler-integration.md#recording-regression) in both builds. For 8,192 five-byte writes the producer supplies 40,960 B and transfers 65,536 B. The worker probe verifies every byte, including zero tails, and one merged copy. Each reservation interval is the slowest worker's elapsed time or the caller's single bulk claim. It excludes payload fill, worker startup, compilation and replay. Producer time includes frame begin, reservation, fill and synchronization. Compiler timers are off in this probe. Retry counts record failed lock exchanges.

| Workers | Writes per claim | Reserve µs | Producer µs | Retries |
|---:|---:|---:|---:|---:|
| 1 | 1 | 58.17 → 72.44 | 114.34 → 129.00 | 0 → 0 |
| 1 | 128 | 14.78 → 12.77 | 67.79 → 67.37 | 0 → 0 |
| 1 | 8,192 | 7.34 → 10.42 | 60.39 → 64.76 | 0 → 0 |
| 8 | 1 | 759.63 → 874.91 | 780.67 → 910.20 | 56,305 → 70,878 |
| 8 | 128 | 3.93 → 4.13 | 30.61 → 32.00 | 15 → 15 |
| 8 | 8,192 | 10.03 → 11.51 | 35.73 → 36.78 | 0 → 0 |

For eight-byte writes on one worker, singles rose from 45.23 to 59.21 µs. The [series](../vrx-7h2/cpu/summary.csv) includes two and four workers. Bulk retains one request per independent write. It helps when producers know their demand up front.

The persistent recording suite enables compiler timers. The recording clock includes filling the spans. Optimized five-byte recording rose from 42.34 to 57.15 µs, while copy generation changed from 11.73 to 11.87 µs. Fragmented recording rose from 46.62 to 62.66 µs and interleaved from 45.23 to 62.26 µs. Their copy stages stayed within 0.4 µs. The four-worker transparent reference took 0.71 → 0.66 µs recording, 7.59 → 6.73 µs synchronization and 12.38 → 10.76 µs total through compile. Pool startup was separate at 101.65 → 97.71 µs. The single-write regression remains open.

The initial [by-value build](../vrx-7h2/trials/cpu/) passed a 20 B descriptor. Single-worker reservation took 124.41 µs for 8,192 five-byte writes. Single-process trials with [separate arguments](../vrx-7h2/trials/fields/) and a [read-only pointer](../vrx-7h2/trials/pointer/) took 118.24 and 73.53 µs respectively. Retain the pointer and the paired measurements above. The trials also retain the [preliminary GPU samples](../vrx-7h2/trials/gpu/) and [positions](../vrx-7h2/trials/positions.log). These exploratory builds differ in code placement. They cannot establish a portable calling convention advantage.

## Correctness and shared checks

[Graph audit](../vrx-7h2/graph/audit.csv) · [Output hashes](../vrx-7h2/graph/outputs.sha256) · [Tests](../vrx-7h2/tests.log) · [RTX](../vrx-7h2/placement.log) · [Radeon](../vrx-7h2/radeon.log) · [Build and run status](../vrx-7h2/verify.log)

All 13 scenes on SDL GPU and Vulkan in both modes matched the [frozen control](command-validation.md#frozen-graph-control). The 52 audits verify public order, dependency pairs, T2, generated bytes, images, produced data, physical uploads and retirement through slot reuse. The three portable traces also matched, including rejection text. The count-mismatch fixture now declares a valid two-record range so it still isolates disagreement with the packet. [Logical tests](../../vendor/vrx/tests/logical.c) separately reject a count exceeding the slice and check exact read lengths.

[Allocation tests](../../vendor/vrx/tests/stream.c) cover failed claims without consumption, concurrent publication, bulk boundaries, mismatched IDs, strides and alignments, ordinary storage, culled packets, pipeline changes and corrupted references before unmap. Copy and compute results retain their selected versions on both backends. Both devices passed all eight native placement combinations in both modes. The 75-case Flecs check and all three examples passed. The [two-view test](../../vendor/vrx/tests/integration.c) still accepts another valid index in the same reservation. Independent selection checks belong to 7H.3.

[Before](../vrx-7h2/before.csv) · [After](../vrx-7h2/after.csv) · [Repeat](../vrx-7h2/repeat.csv) · [7H.1](../vrx-7h1/repeat.csv) · [M1](../vrx-baseline.csv)

All 32 CPU cases preserved work, T1, T2 and upload counts and bytes. Median per-case elapsed ratios were 0.994 / 1.010 versus the fresh control, 1.019 / 1.021 versus 7H.1 and 0.652 / 0.665 across 22 common M1 cases. M1 differs in setup and upload accounting. These SDL doubles time begin through compile. On repeat, 100k unique optimized inputs took 13.78 ns to record and 27.63 ns to compile per input. Identical inputs improved from 1.395 to 0.464 ms recording with four workers, a 3.00× speedup.

[First](../vrx-7h2/after.log) and [repeat](../vrx-7h2/repeat.log) matched 480,000 pixels. Twelve timestamped demo frames per run transferred 148 B in three regions. GPU medians were 9.344 / 9.504 µs versus [8.768 / 9.088 at 7H.1](command-validation.md) and [10.048 at M1](early.md#1-establish-correctness-and-performance-baselines). Paced CPU medians were 16.29 / 14.75 ms. These short windows include presentation waits on the CPU.

The stream, upload, coalescing and integration suites also passed GCC AddressSanitizer, LeakSanitizer and UndefinedBehaviorSanitizer on the host. Format, shell syntax, Doxygen, Clang syntax, strict mypy and 17 external sample checks passed. All 11 architecture diagrams rendered locally.

## Reproduction

Run at this revision from the root with the archived 7G tree in Git, Flecs at `../flecs`, GNU binutils on x86-64, GNU patch, glslc, glslangValidator, SDL3 and Vulkan. Use fresh directories. The build reuses one compiler and one submission validator object per revision and checks their linked addresses. The initial by-value trial used the same array fields passed as a struct. The separate-argument trial passed kind, count and the layout triple by value. For those exploratory CPU runs the workload, flags and affinity were identical to the final runs.

```sh
out=$(mktemp -d)
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
bash benchmarks/external/history.sh "$out/build" allocation > "$out/build.log"
python3 -B benchmarks/external/integrated.py allocation "$out/gpu" "$out/build"
python3 -B benchmarks/external/validation.py --allocation "$out/gpu/summary.csv" > "$out/gpu/pairs.csv"
bash benchmarks/vrx/cpu/allocation.sh "$out/cpu"
python3 -B benchmarks/vrx/cpu/allocation.py "$out/cpu" > "$out/cpu/summary.csv"
bash benchmarks/vrx/gpu/graph/current.sh "$out/graph"
bake rebuild
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash examples/smoke.sh
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json bash vendor/vrx/tests/run.sh --placement
bash benchmarks/run.sh --gpu > "$out/after.out"
bash benchmarks/run.sh --gpu > "$out/repeat.out"
```

Omit the build argument to the integrated runner to recheck an existing sample archive and print its summary. The [CPU script](../../benchmarks/vrx/cpu/allocation.sh) uses `CPUS=0-7` by default. Keep the paired builds on the same cores. For later comparisons, preserve this revision's working tree as the typed matrix arm.
