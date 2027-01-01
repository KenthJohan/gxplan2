# Frame allocation and layout ownership

7H.2 on `441c529` plus this change, 2026-12-22. [Benchmark index](../benchmarks.md) · [Contract](../../vendor/vrx/README.md#frame-allocation) · [7H.1 controls](command-validation.md#matched-work)

A byte of coverage per matrix could certify a draw spanning two unrelated arrays. It also lost the application's layout identity. VRX now records one owner per instance reservation alongside the original request log. The compiler checks every packet before culling. Submission checks actual indices against the bound pipeline before unmap. Both walks cache the last exact reservation and invalidate that proof on a pipeline change.

**One large array is the favorable case.** Its ownership entry costs 16 active bytes and has good lookup locality. The tradeoffs are greater reserved capacity, slower individual small writes and [expensive lookups across many separate arrays](#reservation-count-and-frame-cost). The 64-byte matrix shader and absolute matrix indices stay fixed here. This is the matrix control for [7H.3](../../TODO-DONE.md#7h3-instance-addressing-and-independent-validation).

## Paired matrix workloads

[Raw samples](../data/vrx-7h2/gpu/samples.log.gz) · [Windows and percentiles](../data/vrx-7h2/gpu/summary.csv) · [Matched differences](../data/vrx-7h2/gpu/pairs.csv) · [Validator addresses and shader digests](../data/vrx-7h2/positions.log)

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

[Raw CPU samples](../data/vrx-7h2/cpu/) · [Percentiles](../data/vrx-7h2/cpu/summary.csv) · [Isolated probe](https://github.com/KenthJohan/gxplan2/blob/561ae26189cf616be5abe22beab915294a66bbd4/benchmarks/vrx/cpu/vrx_allocation.c)

GCC `-O2 -pthread`, assertions enabled, CPUs 0–7. Run 7G then 7H.2, then the reverse order, one warm-up and 101 samples per configuration. Report the median of the two process percentiles. Slot 1 has a nonzero base. Allocate 10k matrices in equal arrays. The reservation timer includes checking the returned request, offset and size. Reset, allocation and the two 10k-index lookup walks use separate clocks. No payload fill, recording or replay. The walks start with an empty cache and verify every hit. The permutation visits `(7919 * i) % 10000`. Times below are µs per complete operation, 7G → 7H.2. Very short intervals approach the clock floor.

| Arrays | Active ownership B | Allocate | Sequential lookup | Permuted lookup |
|---:|---:|---:|---:|---:|
| 1 | 12,500 → 16 | 0.090 → 0.030 | 3.79 → 6.00 | 3.66 → 6.01 |
| 100 | 12,500 → 1,600 | 0.772 → 0.737 | 3.80 → 8.59 | 3.66 → 71.75 |
| 10,000 | 12,500 → 160,000 | 70.85 → 72.02 | 3.85 → 305.93 | 3.66 → 730.14 |

Reset fell from 110 to 30 ns with the bitmap clear removed. Each request still costs 16 B. Fixed plan storage including the former transform registry changed from 320 to 312 B. A typed entry costs 16 B for the request index and layout triple. The allocator preallocates one entry per possible instance request, bounded by the request budget and the staging and storage capacities in four-byte words. The 800,000 B storage and 10,003 request limits reserve **160,048 B versus 12,500 B** even for a single array. Compiler peak counts live entries. For unique / shared draws it fell from 2,972,768 / 1,932,872 B to 2,960,284 / 1,920,388 B. This excludes unused reserved capacity. A miss does a binary search through owners and original requests. The integrated cases use a single array and give no assurance about scattered per-entity allocations.

## Reservation count and frame cost

[Paired results](../data/vrx-7h2/review/results.csv) · [One-array repeat](../data/vrx-7h2/review/gpu.log.gz) · [Reservation sweep](../data/vrx-7h2/review/fragment.log.gz) · [Next-owner experiment](../data/vrx-7h2/review/cursor-runs.log.gz) · [Validator addresses and shader digests](../data/vrx-7h2/review/positions.log) · [Reproduction](#reproducing-the-review)

The independent review of `561ae26` on 2026-12-22 used the [same machine, build flags and timing protocol](#paired-matrix-workloads). With one array, compiler validation again slowed in all 64 pairs. Completed FPS for the shared mesh fell by a median 4.18% on SDL and 2.28% on Vulkan. Unique meshes changed by less than 0.01% on SDL and −0.42% on Vulkan. The old `vrx_transforms_alloc` already made a single ring claim. Removing the bitmap saved about 0.14 µs across reset and one reservation in the [CPU control](#allocation-and-lookup). Each frame still validates 10k packets.

The next comparison split the same 10k matrices into 1, 100 or 10k consecutive reservations in the shared-mesh harness. Both libraries were unchanged. The number of original requests was the array count plus one generated table. Every optimized frame still produced one draw, 208 B of T2 and one 800,000 B upload. Four-frame audits checked images, T2, decoded operands, generated records, bindings and placement. The table gives medians of 16 process results per arm at 10k reservations. Stage times are continuous P50s in µs.

| Backend and comparison | Compiler validation | Submission validation | Wall | GPU | Completed FPS | Paired FPS change |
|---|---:|---:|---:|---:|---:|---:|
| SDL, 7G → 7H.2 | 27 → 334 | 18 → 318 | 343 → 954 | 40.69 → 40.64 | 2,366 → 966 | −59.17% |
| Vulkan, 7G → 7H.2 | 27 → 334 | 18 → 318 | 345 → 947 | 40.90 → 40.86 | 2,346 → 966 | −59.38% |
| SDL, 7H.2 → next owner first | 333 → 67 | 318 → 45 | 955 → 412 | 40.56 → 40.61 | 964 → 2,037 | +111.51% |
| Vulkan, 7H.2 → next owner first | 334 → 67 | 318 → 45 | 955 → 412 | 40.88 → 40.99 | 963 → 2,045 | +111.17% |

Pair within each experiment by backend, array count, counter, order and entry offset before taking median differences and percentages. All 32 pairs at 10k arrays slowed against 7G. Packing added only 3–4 µs. Compiler and submission validation added about 306 and 300 µs respectively. At 1 and 100 arrays, typed compiler validation took about 37 and 39 µs and submission validation took 9 and 10 µs.

The [packet](../../vendor/vrx/src/rendering/recording/packet.h) carries the instance offset and size. Both validation walks must [find the owning request](../../vendor/vrx/src/rendering/resources/frame_allocator.c) again when the last array no longer covers the offset. A separate experimental build probed the next owner first on each miss, retaining binary search and all layout and range checks. All 32 ordered pairs at 10k arrays improved. One-array FPS changed by +0.25% on SDL and −0.51% on Vulkan.

In the [CPU lookup runs](../data/vrx-7h2/review/lookup.csv), 10k sequential checks across 10k owners fell from 307 to 31 µs, but permuted checks still took 493 µs versus 732 µs before. The probe used the [same permutation](#allocation-and-lookup), CPU 2 and 101 samples per process. Runs 1 and 4 used 7H.2 and runs 2 and 3 probed the next owner first. Full-frame results cover one ordered producer on RTX. Shuffled and worker-local frames remain unmeasured. The experimental lookup is unshipped.

The [corruption probe](../data/vrx-7h2/review/substitution.log) also changed a generated index to a valid record in a **different reservation with the same layout**. Both backend validators accepted it in both modes. Eligibility alone cannot establish the intended selection. This extends the [same-array case](../../vendor/vrx/tests/integration.c).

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

For eight-byte writes on one worker, singles rose from 45.23 to 59.21 µs. The [series](../data/vrx-7h2/cpu/summary.csv) includes two and four workers. Bulk retains one request per independent write. It helps when producers know their demand up front.

The persistent recording suite enables compiler timers. The recording clock includes filling the spans. Optimized five-byte recording rose from 42.34 to 57.15 µs, while copy generation changed from 11.73 to 11.87 µs. Fragmented recording rose from 46.62 to 62.66 µs and interleaved from 45.23 to 62.26 µs. Their copy stages stayed within 0.4 µs. The four-worker transparent reference took 0.71 → 0.66 µs recording, 7.59 → 6.73 µs synchronization and 12.38 → 10.76 µs total through compile. Pool startup was separate at 101.65 → 97.71 µs. The single-write regression remains open.

The initial [by-value build](../data/vrx-7h2/trials/cpu/) passed a 20 B descriptor. Single-worker reservation took 124.41 µs for 8,192 five-byte writes. Single-process trials with [separate arguments](../data/vrx-7h2/trials/fields/) and a [read-only pointer](../data/vrx-7h2/trials/pointer/) took 118.24 and 73.53 µs respectively. Retain the pointer and the paired measurements above. The trials also retain the [preliminary GPU samples](../data/vrx-7h2/trials/gpu/) and [positions](../data/vrx-7h2/trials/positions.log). These exploratory builds differ in code placement. They cannot establish a portable calling convention advantage.

### Ordinary write descriptors

The [review samples](../data/vrx-7h2/review/writes.csv.gz) and [process medians](../data/vrx-7h2/review/writes.txt) compare fresh and reused descriptors for one worker using the reservation clock above. At `-O2` on CPUs 2 and 3, four processes per arm alternated build order with 101 samples each. Each cell gives median reservation time in µs for 8,192 individual writes.

| Staging | Bytes per write | 7G | 7H.2 fresh | 7H.2 reused |
|---|---:|---:|---:|---:|
| Shared (origin 0) | 5 | 57.78 | 74.53 | 72.47 |
| Mirrored (origin 512) | 5 | 57.01 | 73.21 | 70.56 |
| Shared (origin 0) | 8 | 45.11 | 63.00 | 60.26 |
| Mirrored (origin 512) | 8 | 43.52 | 60.43 | 57.25 |

There were no retries, instance lookups or changes to the single physical copy. Descriptor reuse recovered only part of the gap. The cost of the other checks and code placement remains unresolved.

## Correctness and shared checks

[Graph audit](../data/vrx-7h2/graph/audit.csv) · [Output hashes](../data/vrx-7h2/graph/outputs.sha256) · [Tests](../data/vrx-7h2/tests.log) · [RTX](../data/vrx-7h2/placement.log) · [Radeon](../data/vrx-7h2/radeon.log) · [Build and run status](../data/vrx-7h2/verify.log)

All 13 scenes on SDL GPU and Vulkan in both modes matched the [frozen control](command-validation.md#frozen-graph-control). The 52 audits verify public order, dependency pairs, T2, generated bytes, images, produced data, physical uploads and retirement through slot reuse. The three portable traces also matched, including rejection text. The count-mismatch fixture now declares a valid two-record range so it still isolates disagreement with the packet. [Logical tests](../../vendor/vrx/tests/logical.c) separately reject a count exceeding the slice and check exact read lengths.

[Allocation tests](../../vendor/vrx/tests/stream.c) cover failed claims without consumption, concurrent publication, bulk boundaries, mismatched IDs, strides and alignments, ordinary storage, culled packets, pipeline changes and corrupted references before unmap. Copy and compute results retain their selected versions on both backends. Both devices passed all eight native placement combinations in both modes. The 75-case Flecs check and all three examples passed. The [two-view test](../../vendor/vrx/tests/integration.c) still accepts another valid index in the same reservation. Independent selection checks belong to 7H.3.

[Before](../data/vrx-7h2/before.csv) · [After](../data/vrx-7h2/after.csv) · [Repeat](../data/vrx-7h2/repeat.csv) · [7H.1](../data/vrx-7h1/repeat.csv) · [M1](../data/vrx-baseline.csv)

All 32 CPU cases preserved work, T1, T2 and upload counts and bytes. Median per-case elapsed ratios were 0.994 / 1.010 versus the fresh control, 1.019 / 1.021 versus 7H.1 and 0.652 / 0.665 across 22 common M1 cases. M1 differs in setup and upload accounting. These SDL doubles time begin through compile. On repeat, 100k unique optimized inputs took 13.78 ns to record and 27.63 ns to compile per input. Identical inputs improved from 1.395 to 0.464 ms recording with four workers, a 3.00× speedup.

[First](../data/vrx-7h2/after.log) and [repeat](../data/vrx-7h2/repeat.log) matched 480,000 pixels. Twelve timestamped demo frames per run transferred 148 B in three regions. GPU medians were 9.344 / 9.504 µs versus [8.768 / 9.088 at 7H.1](command-validation.md) and [10.048 at M1](early.md#1-establish-correctness-and-performance-baselines). Paced CPU medians were 16.29 / 14.75 ms. These short windows include presentation waits on the CPU.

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

Omit the build argument to the integrated runner to recheck an existing sample archive and print its summary. The [CPU script](../../benchmarks/vrx/cpu/allocation.sh) uses `CPUS=0-7` by default. Keep the paired builds on the same cores. The script extracts the typed matrix probe from `561ae26` for both builds. Use the [current owner probe](../../benchmarks/README.md#instance-allocation) for new lookup comparisons.

### Reproducing the review

The [archived experiment](../data/vrx-7h2/review/reproduce.patch) applies only to a temporary copy of `561ae26`. From the repository root, recheck all four GPU series without running a GPU. The summary uses µs except for FPS, percentages and counts. The CPU tables preserve the source filename in `run_file`.

```sh
review=$(realpath docs/data/vrx-7h2/review)
tree=$(mktemp -d)
git archive 561ae26 benchmarks vendor/vrx support/rendering docs/vrx-7h2/gpu | tar -xf - -C "$tree"
patch -s -F0 -p1 -d "$tree" < "$review/reproduce.patch"
(cd "$tree" && python3 -B benchmarks/external/review/review.py "$review") | cmp - "$review/results.csv"
```

For fresh runs use the [dependencies above](#reproduction), Flecs `fa6554710` and a GPU session. The runner prints its new output directory. Keep both revisions available in the local Git history.

```sh
repo=$(git rev-parse --absolute-git-dir)
flecs=$(realpath ../flecs)
(cd "$tree" && GIT_DIR="$repo" FLECS_DIR="$flecs" VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json bash benchmarks/external/review/review.sh)
```
