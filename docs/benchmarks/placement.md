# 6L. GPU execution efficiency and upload placement

2026-12-19, `edb9e76` plus this change. [Reproduction and field definitions](../../benchmarks/external/README.md#gpu-intervals-and-upload-placement) · [Native contract](../../vendor/vrx/README.md#native-vulkan) · [Range and lifetime diagram](../architecture.md#current-upload-path)

**Keep generated records cached and validate their stored values at submission.** The [single-index ownership check](#probe-cost-and-validation) reduced validation time in all 40 paired whole-clock comparisons. The public placement policy stays unchanged. For 50k asteroids in fixed bins, [writing matrices directly](#placement-decisions) reduced GPU time from 178 to 66 µs on RTX and 376 to 266 µs on Radeon with the final allocator. Completed throughput rose from 577 to 597 and 563 to 606 FPS respectively. The [Radeon matched asteroid timings](#shader-binding-and-synchronization-controls) depend strongly on instrumentation.

## Method and coverage

Ryzen 7 7800X3D, Linux 7.3.0-15-generic x86-64, RTX 5080 with NVIDIA 620.73.04 and integrated Radeon RAPHAEL_MENDOCINO with Mesa RADV 26.2.4. One forced ICD per process. Vulkan 1.4.357 and 1.4.354 respectively, SDL 3.5.0. GCC 15.3, GNU C11, `-O3 -DNDEBUG -DFLECS_NDEBUG -pthread`, release64 bgfx, assertions enabled in the layer. The [pinned revisions](../../benchmarks/external/README.md#reproduction) and [seven shader header hashes](../data/vrx-6k1/shaders.sha256) matched. The comparison builds reused the unchanged Flecs object. No fixed clocks or thread pinning.

One rendering thread, one queue, three independently fenced slots, 800 × 600 offscreen, no presentation. One cold and four warm-up frames, 101 continuous frames, then 101 individually drained frames in each fresh timing process. The second order reverses both the case sequence and instrumentation order. Separate probes compare full images to strict VRX SDL, check expected colors, native work, placement buckets, T2 sizes and CRCs. Four frames cover the first reuse. Separate synchronization validation covers the reference and native controls. The 6K wraparound audit remains [available](backends.md#method-and-coverage). All placement variants were available on both devices.

Each device ran an initial fixed-bin control, 213 unchanged core processes, 911 placement processes (153 probes, 128 validation and 630 timing) and a 274-process confirmation after the [allocator change](#cpu-regression-investigation). Radeon also ran 82 matched asteroid checks and timings in isolation. The main sweep below measures the [per-request implementation](../data/vrx-6l/allocator/per-request.patch) unless labeled otherwise. The [decisions](#placement-decisions) compare it with the final code.

Preparation includes scene generation or Flecs update, extraction and projection. Renderer wall starts after preparation and ends at submission. Validation and replay are inside submission. Instance generation is inside compile. Bulk copies are inside native replay or direct packing. CPU per frame is continuous process CPU through final drain divided by 101. Completed FPS uses the 101 GPU completion intervals, including gaps. Drained latency runs from renderer entry through device idle. The split layer adds a timestamp before rendering. The first interval includes upload commands, synchronization and any leading transition. With direct writes it may contain no copy. The second includes rendering and final transitions. CPU stores precede these intervals. Separate medians need not sum. Tables use the median of two run medians in µs unless specified. Each run retains nearest-rank P50/P95/P99. P99 is the second slowest observation and sensitive to interference.

| Device | Initial fixed bins | Unchanged core | Fixed bins | Other resident | Matched |
|---|---|---|---|---|---|
| RTX | [Log](../data/vrx-6l/nvidia/initial.log) | [Raw](../data/vrx-6l/nvidia/core/samples.log.gz) · [CSV](../data/vrx-6l/nvidia/core/summary.csv) | [Raw](../data/vrx-6l/nvidia/fixed/samples.log.gz) · [CSV](../data/vrx-6l/nvidia/fixed/summary.csv) | [Raw](../data/vrx-6l/nvidia/resident/samples.log.gz) · [CSV](../data/vrx-6l/nvidia/resident/summary.csv.gz) | [Raw](../data/vrx-6l/nvidia/dynamic/samples.log.gz) · [CSV](../data/vrx-6l/nvidia/dynamic/summary.csv.gz) |
| Radeon | [Log](../data/vrx-6l/radeon/initial.log) | [Raw](../data/vrx-6l/radeon/core/samples.log.gz) · [CSV](../data/vrx-6l/radeon/core/summary.csv) | [Raw](../data/vrx-6l/radeon/fixed/samples.log.gz) · [CSV](../data/vrx-6l/radeon/fixed/summary.csv) | [Raw](../data/vrx-6l/radeon/resident/samples.log.gz) · [CSV](../data/vrx-6l/radeon/resident/summary.csv.gz) | [Raw](../data/vrx-6l/radeon/dynamic/samples.log.gz) · [CSV](../data/vrx-6l/radeon/dynamic/summary.csv.gz) |

## Unchanged controls

The first 207 native VRX frames per device held 50,000 instances, 1,000 draws and 4,000,000 bytes constant. The unchanged five-path core followed. All 142 timed rows per device agreed with [6K.4](../data/vrx-6k4/core/summary.csv) on draw medians, audited binding counts, regions, bytes, memory flag pairs, T1, T2 and compiler peak. Across RTX rows the median paired change was −0.6% renderer wall, 0.0% GPU and +0.3% FPS. The Radeon measurements establish a separate device baseline.

The table gives whole-command GPU medians on RTX / Radeon. Matched scenes keep one draw per instance and three transfers. Resident scenes reuse geometry and permit grouping while preserving strict UI order. In this original control, VRX asteroid draws alternate between 1,000 and 1,001 with wraparound. The placement comparisons below fix that count.

| Scene | Direct SDL | VRX SDL | Direct Vulkan | VRX Vulkan | bgfx |
|---|---:|---:|---:|---:|---:|
| Matched repeated | 191 / 373 | 184 / 372 | 192 / 377 | 166 / 354 | 146 / 384 |
| Matched unique | 251 / 1016 | 250 / 1003 | 254 / 1000 | 229 / 994 | 192 / 1000 |
| Matched materials | 192 / 442 | 190 / 588 | 192 / 497 | 175 / 411 | 146 / 670 |
| Matched asteroids | 767 / 1862 | 756 / 1762 | 765 / 1493 | 675 / 1448 | 624 / 1943 |
| Matched UI | 156 / 322 | 156 / 325 | 156 / 315 | 149 / 314 | 146 / 656 |
| Resident repeated | 41 / 85 | 41 / 84 | 41 / 84 | 45 / 86 | 26 / 84 |
| Resident unique | 215 / 974 | 215 / 968 | 216 / 961 | 201 / 966 | 190 / 984 |
| Resident materials | 42 / 219 | 42 / 207 | 43 / 210 | 42 / 210 | 27 / 218 |
| Resident asteroids | 181 / 329 | 180 / 336 | 180 / 331 | 178 / 382 | 58 / 317 |
| Resident UI | 154 / 304 | 154 / 318 | 154 / 289 | 147 / 313 | 144 / 674 |

## Where the bytes go

Flags 1, 6, 7 and 14 mean device local, uncached coherent host, mapped coherent device local and cached coherent host respectively. Flags describe allocation properties. They cannot establish actual residency or bus traffic. The [checker](../../benchmarks/external/integrated.py) reconciles every bucket against independent native totals and requires copied plus directly published bytes to equal useful bytes including owned padding. The layer observes buffer bindings even for direct destinations with no copy. The audited VRX staging buffers have flags 14. Geometry keeps 14 → 1 except in whole-frame local repacking. In matched mode geometry adds two transfers totaling 660,000 B for the three grid scenes, 66,000 B for asteroids and 68 B for UI.

Each fixed-bin VRX frame writes 3.2 MB of matrices and 0.8 MB of records. The following counts are after the writers fill their assigned spans. A bulk direct update counts as both a host copy and a direct publication. Add only the last two columns to recover the 4 MB published. Native allocation peak includes setup, capacity and all slots. A second full local staging allocation costs 12 MB across the three slots. The regular allocation stays available. RSS and Vulkan requests can overlap.

| Route | Extra host copies | GPU copies by source → destination | Direct destination |
|---|---:|---|---:|
| Cached | 0 | 14 → 1, 4 MB | 0 |
| Matrix local | 0 | 7 → 1, 3.2 MB and 14 → 1, 0.8 MB | 0 |
| Record local | 0 | 14 → 1, 3.2 MB and 7 → 1, 0.8 MB | 0 |
| Both local | 0 | 7 → 1, 4 MB | 0 |
| Bulk local | 1 × 4 MB | 7 → 1, 4 MB | 0 |
| Matrix direct | 0 | 14 → 7, 0.8 MB | 1 × 3.2 MB |
| Both direct | 0 | None | 1 × 4 MB |
| Bulk direct | 1 × 4 MB | None | 1 × 4 MB |

The regular and bulk paths validate the cached records before publishing them. Writing the generated records into mapped local memory forces a CPU read of that same memory. The extra generation check cannot catch a change made after the worker joins. The retained submission check reads every record, checks the active matrix slot and ownership byte directly, and checks reserved and layout-specific words. It cannot infer whether a different legal index or arbitrary logical ID was intended. The shader and reference image checks cover the tested IDs and pixels.

## Fixed asteroids

All pairs show RTX / Radeon. General range uses the previous per-record call to the arbitrary-length transform validator on the same cached path. The extra generation check tests matrix ownership immediately before each store as well as at submission. The three routes that validate from mapped local memory were rejected here and excluded from subsequent sweeps. Other builds and smoke tests overlapped part of those slow RTX trials. Use them only for the scale of the penalty. Large changes in GPU intervals at very low frame rates remain unexplained.

| Native VRX | Pack | Generate | Validate | Replay | Submit | Renderer wall |
|---|---:|---:|---:|---:|---:|---:|
| General range | 165 / 165 | 23 / 22 | 246 / 252 | 71 / 108 | 323 / 378 | 552 / 614 |
| Cached | 171 / 157 | 23 / 22 | 82 / 72 | 72 / 100 | 160 / 188 | 401 / 417 |
| Extra generation check | 164 / 170 | 38 / 38 | 81 / 85 | 70 / 110 | 156 / 213 | 408 / 468 |
| Matrix local | 174 / 169 | 23 / 22 | 83 / 76 | 71 / 135 | 161 / 229 | 403 / 469 |
| Matrix direct | 172 / 168 | 22 / 22 | 75 / 71 | 67 / 98 | 151 / 186 | 392 / 421 |
| Bulk local | 161 / 161 | 23 / 22 | 77 / 75 | 212 / 244 | 298 / 335 | 525 / 561 |
| Bulk direct | 158 / 158 | 22 / 22 | 76 / 75 | 207 / 242 | 291 / 336 | 513 / 561 |
| Record local | 193 / 159 | 28 / 28 | 151876 / 17719 | 78 / 97 | 151976 / 17845 | 152255 / 18108 |
| Both local | 173 / 169 | 28 / 28 | 150022 / 17657 | 76 / 96 | 150146 / 17773 | 150406 / 18019 |
| Both direct | 178 / 169 | 28 / 28 | 125499 / 17635 | 93 / 95 | 125594 / 17749 | 125848 / 17991 |

| Native VRX | Whole GPU | Before render | Render | CPU/frame | Drained | FPS | Peak MB |
|---|---:|---:|---:|---:|---:|---:|---:|
| General range | 178 / 429 | 145 / 151 | 33 / 234 | 1963 / 1995 | 772 / 1297 | 510 / 501 | 28.4 / 28.6 |
| Cached | 177 / 380 | 145 / 151 | 33 / 228 | 1772 / 1782 | 628 / 881 | 564 / 562 | 28.4 / 28.6 |
| Extra generation check | 178 / 375 | 145 / 151 | 33 / 231 | 1771 / 1857 | 638 / 952 | 565 / 539 | 28.4 / 28.6 |
| Matrix local | 76 / 370 | 43 / 142 | 33 / 228 | 1674 / 1713 | 516 / 1031 | 597 / 584 | 40.4 / 40.6 |
| Matrix direct | 66 / 267 | 33 / 36 | 33 / 232 | 1643 / 1677 | 494 / 730 | 609 / 598 | 28.4 / 28.6 |
| Bulk local | 44 / 354 | 12 / 127 | 32 / 232 | 1800 / 1814 | 631 / 1150 | 555 / 552 | 40.4 / 40.6 |
| Bulk direct | 34 / 235 | 0 / 2 | 34 / 239 | 1772 / 1807 | 594 / 844 | 565 / 555 | 28.4 / 28.6 |
| Record local | 154 / 601 | 116 / 237 | 34 / 370 | 190347 / 19409 | 153584 / 19739 | 5 / 52 | 40.4 / 40.6 |
| Both local | 123 / 563 | 81 / 187 | 33 / 380 | 164404 / 19386 | 155959 / 19590 | 6 / 52 | 40.4 / 40.6 |
| Both direct | 36 / 386 | 0 / 11 | 78 / 373 | 134645 / 19301 | 153316 / 19321 | 7 / 52 | 28.4 / 28.6 |

**Keep the single-index ownership test.** Renderer wall and FPS improved against the general range call in both orders on both devices, including all four counter-disabled pairs. The duplicate generation check raised generation from 22–23 to 38 µs. Generation can establish the number of records written, the layout and the bounds of each disjoint range. It cannot certify the bytes that submission later receives.

**Prefer direct matrices with cached records for these bins.** This cut the interval before rendering by about 112 / 115 µs without the 12 MB staging increase. Drained P99 in the two orders fell from 744 and 681 to 549 and 605 µs on RTX and from 1,289 and 1,277 to 983 and 984 µs on Radeon. FPS rose in both orders with and without per-draw counters. Renderer wall rankings varied. Preparation also fell from 1,349 and 1,338 to 1,215 and 1,214 µs on RTX and from 1,312 and 1,313 to 1,228 and 1,217 µs on Radeon. These overlapping CPU and GPU changes preclude attributing the entire FPS gain to the shorter copy interval. Bulk direct gave the lowest GPU time, but the CPU copy added about 136 / 142 µs to replay and the FPS change reversed with order.

The 6K packed direct Vulkan controls also held 1,000 draws and 4 MB fixed. Their cached, uncached host, local and bulk local sources gave 179, 113, 45 and 45 µs on RTX and 334, 325, 310 and 361 µs on Radeon. Packing took 224, 263, 266 and 357 µs on RTX and 201, 247, 251 and 374 µs on Radeon. The direct application reads no generated records after packing. Its fast local source therefore tests a different CPU access pattern.

## GPU gap at equal placement

For every scene, [the comparison](../../benchmarks/external/placement.py) pairs native VRX bulk local, direct Vulkan local slices and bgfx by run order after checking inputs, native draws and instances, copy counts, bytes, memory flags and images. All copies use 7 → 1. This isolates the GPU comparison from the difference in memory properties. Only VRX pays the extra CPU copy here. Signed gaps are VRX minus each control. Whole-command times in µs use RTX / Radeon. The [RTX](../data/vrx-6l/nvidia/comparison.csv) and [Radeon](../data/vrx-6l/radeon/comparison.csv) tables retain the individual orders.

| Workload | VRX | Direct | bgfx | Gap to direct | Gap to bgfx |
|---|---:|---:|---:|---:|---:|
| Resident asteroids | 44.0 / 353.6 | 46.8 / 306.9 | 57.2 / 333.9 | -2.8 / +46.7 | -13.2 / +19.7 |
| Resident repeated | 13.9 / 80.4 | 13.5 / 85.7 | 26.4 / 84.6 | +0.4 / -5.2 | -12.5 / -4.2 |
| Resident unique | 174.4 / 959.7 | 192.0 / 968.6 | 189.8 / 985.1 | -17.6 / -8.9 | -15.4 / -25.4 |
| Resident materials | 15.4 / 205.3 | 15.5 / 231.1 | 27.0 / 218.3 | -0.1 / -25.8 | -11.6 / -13.0 |
| Resident UI | 120.5 / 309.0 | 131.4 / 292.6 | 144.5 / 659.0 | -10.8 / +16.4 | -24.0 / -350.0 |
| Matched repeated | 114.9 / 346.2 | 132.8 / 375.6 | 146.1 / 386.8 | -17.9 / -29.4 | -31.2 / -40.6 |
| Matched unique | 179.5 / 999.0 | 195.1 / 992.9 | 192.1 / 985.7 | -15.6 / +6.1 | -12.6 / +13.3 |
| Matched materials | 128.8 / 407.0 | 133.3 / 495.2 | 146.8 / 656.9 | -4.5 / -88.2 | -18.0 / -249.9 |
| Matched asteroids | 539.9 / 1431.5 | 620.8 / 1861.2 | 628.0 / 1989.9 | -80.9 / -429.7 | -88.0 / -558.4 |
| Matched UI | 123.6 / 309.6 | 133.5 / 310.9 | 145.3 / 670.3 | -9.8 / -1.4 | -21.6 / -360.8 |

For the fixed bins, VRX, direct and bgfx spent 11.6, 12.1 and 14.1 µs before rendering on RTX and 126.6, 125.1 and 127.0 µs on Radeon. Render intervals were 32.4, 34.4 and 43.1 µs on RTX and 231.8, 181.5 and 197.7 µs on Radeon. Matching the transfer properties more than closed the original RTX gap. The Radeon difference remains concentrated in rendering. The fixed-bin audit counted 1,011, 4,000 and 1,000 bound sets respectively. All three bound vertex slices 1,000 times. bgfx bound indices once, the other two 1,000 times. Storage and uniform layouts, destination reuse, command streams, barriers, target transitions and shader implementations still differ. The measurements do not identify a single remaining cause.

## Native VRX and bgfx

This comparison uses the [archived runs](#method-and-coverage) for the ten workloads above. Select `phase=time`, `binary=compare` from fixed, resident and dynamic. Compare `vrx-vulkan` with `bgfx` using `slices` for both, except for bgfx's `ordered-slices` in fixed bins. For matched local staging select VRX `bulk-local`. For the final allocator substitute VRX `slices` from [RTX confirm](../data/vrx-6l/nvidia/confirm/summary.csv.gz) or [Radeon confirm](../data/vrx-6l/radeon/confirm/summary.csv.gz). That sweep reran only native VRX contenders, so its comparison with bgfx spans separate sweeps. Treat small differences as inconclusive.

Each cell gives RTX / Radeon. Take the median of the two orders for each workload and path, compute `100 × (VRX / bgfx − 1)`, then take the median across workloads with equal weight. Use completed FPS, process CPU per frame and P50 times. Positive FPS and negative times favor VRX.

| VRX route | Completed FPS | CPU/frame | Renderer wall | Drained latency | Whole GPU |
|---|---:|---:|---:|---:|---:|
| Cached, main sweep | +20.3% / +16.3% | −16.2% / −13.2% | −27.4% / −25.9% | −19.1% / −17.2% | +16.3% / −6.4% |
| Cached, final allocator | +19.3% / +17.9% | −15.3% / −14.2% | −27.8% / −26.7% | −18.9% / −15.4% | +16.3% / −6.4% |
| Bulk local, main sweep | +19.8% / +16.6% | −15.8% / −13.3% | −17.6% / −14.8% | −22.4% / −8.8% | −15.7% / −8.2% |

With cached staging in the main sweep, VRX had higher FPS in both orders for six RTX and nine Radeon workloads. With [equal transfer flags](#gpu-gap-at-equal-placement) VRX used less GPU time in both orders for ten RTX and eight Radeon workloads. Its extra host copy cost CPU time. In the final RTX fixed bins, direct matrices reduced drained P50 in both orders, but P99 moved from 740 to 834 µs and from 780 to 621 µs. Preparation also changed. Longer runs with fixed inputs would isolate the effect on tails.

**Resident materials.** The unchanged [RTX core](../data/vrx-6l/nvidia/core/summary.csv) and [Radeon core](../data/vrx-6l/radeon/core/summary.csv) include ordinary and [producer-binned](external.md#grouping-before-recording) VRX on the same build. Both submitted 10k instances, 256 draws and 800,000 upload bytes. Grouping before recording reduced T1 from 800,000 to 20,480 B. Completed FPS rose from 2,373 to 5,335 on RTX and 2,447 to 4,378 on Radeon. The respective bgfx controls reached 4,307 and 3,548 FPS. These runs precede the validation and allocator changes. The final confirmation covered ordinary resident materials only.

### Direct Vulkan control

Reanalysis on 2026-12-25 of the [same ten workloads](#method-and-coverage). Repeat the cached main-sweep calculation above with `api=vulkan` as the denominator, selecting `ordered-slices` for fixed bins and `slices` elsewhere. Use `window_cpu / n` for process CPU per frame. Inputs, median draw counts, transfer regions and bytes matched across all three paths in each workload and order.

| Cached native VRX relative to direct Vulkan | Completed FPS | CPU/frame | Renderer wall | Drained latency | Whole GPU |
|---|---:|---:|---:|---:|---:|
| RTX 5080 | −33.3% | +50.1% | +73.4% | +50.4% | −5.4% |
| Integrated Radeon | −32.5% | +48.0% | +61.7% | +50.7% | 0.0% |

Direct Vulkan completed more frames per second in all ten workloads on each device by the two-order median. The GPU intervals alone do not explain this gap. The comparison includes differences in host preparation, recording, validation, bindings and shaders. These were explicit VRX frames. Reusable graph plans require a separate comparison.

## Shader, binding and synchronization controls

Signed whole-GPU change from direct Vulkan local slices, in µs on RTX / Radeon. The first control selects the [affine XY vertex calculation](../../support/rendering/shaders/triangle.vert). The second replaces the dynamic uniform base with a four-byte vertex push constant. It necessarily changes the associated layout, uniform traffic and shader load too. The third widens the two storage barrier stage masks to all commands, retaining the read and transfer-write accesses. Geometry barriers stay unchanged. No control drops a dependency.

| Workload | Affine XY | Push base | Broad stages |
|---|---:|---:|---:|
| Resident asteroids | -0.1 / +0.7 | -1.0 / -15.4 | -0.4 / -0.3 |
| Resident repeated | 0.0 / -1.4 | 0.0 / -0.1 | 0.0 / -1.6 |
| Resident unique | -0.1 / -0.6 | -7.8 / -300.3 | -0.1 / -6.0 |
| Resident materials | 0.0 / -0.6 | 0.0 / -0.8 | 0.0 / -0.5 |
| Resident UI | -0.3 / -4.3 | +32.4 / -33.1 | -0.1 / -5.9 |
| Matched repeated | +0.1 / -3.6 | -9.1 / -124.8 | 0.0 / -3.1 |
| Matched unique | 0.0 / -3.3 | -8.1 / -297.4 | 0.0 / +1.8 |
| Matched materials | 0.0 / -9.7 | +36.5 / -115.0 | -0.2 / -8.1 |
| Matched asteroids | -0.1 / -532.9 | -46.6 / -769.6 | -0.5 / -522.6 |
| Matched UI | +0.2 / -1.7 | +35.2 / -44.9 | 0.0 / -4.0 |

Pushing the base had opposite end-to-end effects on resident unique meshes. Radeon went from 962 and 965 to 1,036 and 1,068 FPS. RTX went from 1,293 and 1,327 down to 1,143 and 1,165 FPS despite the shorter GPU interval. On resident UI even the GPU change reversed between devices. The binding choice merits a separate native test on Radeon. Retain the current uniform contract. The arithmetic and barrier controls do not establish a general advantage.

**Radeon matched asteroid anomaly.** The direct local-slice control moved from 1,853 and 1,870 µs with the whole clock to 1,341 and 1,330 with the extra clock. The affine shader moved the other way. One direct trial also doubled renderer wall time. A separate [82-process repeat](../data/vrx-6l/radeon/recheck/samples.log.gz) with [checked timings](../data/vrx-6l/radeon/recheck/summary.csv) reproduced the direct split difference at 1,864 and 1,872 vs 1,382 and 1,309 µs. The shader and broad barrier whole timings varied from 1,414 to 1,807 and 1,290 to 1,881 respectively. Direct push stayed at 1,061–1,068. VRX bulk local stayed near 1,440. The whole-control gap above is real for those samples, but even its sign against direct Vulkan depends on instrumentation. Do not assign the apparent half-millisecond gain to arithmetic or synchronization. Driver scheduling, clocks and utilization were not measured.

## Probe cost and validation

Across the five main VRX routes × ten workloads × two orders per GPU, adding the middle timestamp changed whole GPU P50 by a median +0.11 / +0.86 µs. Median absolute shifts were 0.19 / 2.02 µs, P95 absolute shifts 4.00 / 15.48 and maxima 6.11 / 58.64. This is a paired estimate across fresh processes and includes ordinary variation. It excludes the external paths, including the direct Vulkan anomaly. Within each split frame the two intervals reconcile within one nanosecond.

With unchanged cached placement, the single-index test reduced validation time in all 40 whole-clock pairs, renderer wall in 38 and raised completed FPS in 37. Median validation savings were 30.6 / 29.7 µs across the ten scenes and both orders. With draw counters disabled on fixed bins and both unique workloads, validation and wall fell in all 12 pairs and FPS improved in 11. The three whole-clock FPS losses were one order each of RTX matched repeated and UI and Radeon resident UI.

## Placement decisions

The main sweep used the original per-request selection code. The [CPU follow-up](#cpu-regression-investigation) moved that choice to slot begin. The tables here use the **final allocator**. Each pair reads cached → matrix direct. The last percentages give the FPS change in each order. Compare [RTX raw](../data/vrx-6l/nvidia/confirm/samples.log.gz) and [summary](../data/vrx-6l/nvidia/confirm/summary.csv.gz) and [Radeon raw](../data/vrx-6l/radeon/confirm/samples.log.gz) and [summary](../data/vrx-6l/radeon/confirm/summary.csv.gz). This repeat included matrix local and bulk local, identical work and allocation checks, both clocks, both orders and the same counter controls. Each decision applies to the measured workload. Both public factories keep their existing staging policy.

### RTX 5080

| Workload | Whole GPU | CPU/frame | Drained | Peak MB | FPS | Direct FPS change % | Decision |
|---|---:|---:|---:|---:|---:|---:|---|
| Resident asteroids | 178 → 66 | 1731 → 1674 | 606 → 511 | 28.4 → 28.4 | 577 → 597 | +5.1, +1.7 | Direct matrices |
| Resident repeated | 47 → 25 | 119 → 117 | 120 → 104 | 10.2 → 10.2 | 8436 → 8540 | +0.3, +2.1 | Cached |
| Resident unique | 202 → 180 | 1317 → 1313 | 1446 → 1414 | 11.5 → 11.5 | 760 → 762 | +0.2, +0.3 | Cached |
| Resident materials | 42 → 20 | 341 → 351 | 336 → 333 | 10.2 → 10.2 | 2935 → 2849 | -3.9, -1.9 | Cached |
| Resident UI | 148 → 126 | 1570 → 1466 | 1330 → 1289 | 10.8 → 10.8 | 639 → 682 | +14.0, +0.4 | Cached |
| Matched repeated | 166 → 145 | 866 → 874 | 966 → 932 | 14.8 → 14.8 | 1155 → 1146 | -2.6, +1.1 | Cached |
| Matched unique | 229 → 209 | 1389 → 1406 | 1524 → 1537 | 14.8 → 14.8 | 720 → 711 | -0.8, -1.6 | Cached |
| Matched materials | 180 → 155 | 1235 → 1265 | 1344 → 1355 | 14.8 → 14.8 | 810 → 792 | ≈0, -4.6 | Cached |
| Matched asteroids | 675 → 566 | 5385 → 5360 | 4643 → 4489 | 38.1 → 38.1 | 186 → 187 | -0.1, +0.9 | Cached |
| Matched UI | 150 → 129 | 1488 → 1434 | 1334 → 1272 | 10.8 → 10.8 | 672 → 697 | +7.6, ≈0 | Cached |

### Integrated Radeon

| Workload | Whole GPU | CPU/frame | Drained | Peak MB | FPS | Direct FPS change % | Decision |
|---|---:|---:|---:|---:|---:|---:|---|
| Resident asteroids | 376 → 266 | 1778 → 1653 | 916 → 750 | 28.6 → 28.6 | 563 → 606 | +11.4, +3.9 | Direct matrices |
| Resident repeated | 85 → 65 | 131 → 130 | 170 → 158 | 10.4 → 10.4 | 7631 → 7723 | -2.4, +4.8 | Cached |
| Resident unique | 973 → 947 | 1714 → 1757 | 3060 → 3094 | 11.7 → 11.7 | 584 → 570 | -5.3, +0.6 | Cached |
| Resident materials | 209 → 195 | 393 → 373 | 635 → 625 | 10.4 → 10.4 | 2550 → 2691 | +8.0, +3.1 | Direct matrices |
| Resident UI | 326 → 295 | 1927 → 1809 | 2603 → 2418 | 11.0 → 11.0 | 519 → 553 | +4.6, +8.3 | Cached |
| Matched repeated | 353 → 341 | 1125 → 1097 | 1426 → 1394 | 15.0 → 15.0 | 891 → 913 | +3.9, +1.1 | Cached |
| Matched unique | 997 → 965 | 1754 → 1797 | 3091 → 3073 | 15.0 → 15.0 | 570 → 557 | -4.7, ≈0 | Cached |
| Matched materials | 411 → 405 | 1594 → 1568 | 1934 → 1925 | 15.0 → 15.0 | 628 → 639 | +3.6, ≈0 | Cached |
| Matched asteroids | 1467 → 1564 | 6634 → 6968 | 6680 → 7315 | 38.3 → 38.3 | 151 → 144 | -9.1, +0.1 | Cached |
| Matched UI | 316 → 300 | 1837 → 1829 | 2396 → 2333 | 11.0 → 11.0 | 544 → 546 | +0.6, +0.1 | Cached |

For a placement change, look for a completed FPS gain in both whole-clock orders of both sweeps, lower drained latency and no extra allocation. Direct matrices met those conditions for the fixed bins and Radeon resident materials. Matrix local also raised FPS in all four whole-clock comparisons on Radeon resident repeated and RTX matched asteroids, but requires another staging allocation. On Radeon repeated it raised latency as well. In the fixed-bin repeat, matrix local reached 602 / 607 FPS with 40.4 / 40.6 MB, compared with 597 / 606 FPS and 28.4 / 28.6 MB for direct matrices. The latter saved more GPU time.

The remaining direct choices lost at least one whole-clock comparison or failed to repeat the gain. In particular, both final matched RTX asteroid orders showed lower GPU time and drained latency, but the FPS change was −0.1% and +0.9%. Small rankings on unique meshes changed with the draw counter. Radeon matched asteroids again varied sharply. Keep the general policy and use these measured candidates only when the producer data is write-only, placement is supported and the matching workload justifies it. Neither the workload nor the CPU read pattern is a universal property of storage allocations.

## Correctness and recovery

The [eight-policy test](../../vendor/vrx/tests/support/placement.h) passed on [RTX](../data/vrx-6l/nvidia/ids.log) and [Radeon](../data/vrx-6l/radeon/ids.log) under Vulkan synchronization validation. Each compile mode rendered six frames per policy with shader-visible IDs and full image checks. Test-only transfer-source usage allowed an independent byte comparison of the three 512-byte storage partitions after reuse. This covered two three-byte markers and their zero tails, both alignment gaps, the matrices, both record layouts and unused capacity. The test checks host copy and direct publication counts independently of the layer's device-copy counters.

A shared source layout failed private placement setup. Injected loss of matrix ownership during generation failed compilation, which could then retry. After compilation, wrong-slot, out-of-bounds, unallocated and reserved record values, the wrong pushed base, a short upload and an upload extending into a gap all failed before replay. Restoring each input permitted correct submission. Cancellation after compilation published no work. A forced timeout on the first wrap denied writer access until a successful wait. With direct stores, cancellation abandons the contents. It does not roll back host memory. The next frame must initialize its referenced ranges.

## CPU regression investigation

The [unchanged snapshot](../data/vrx-6l/before.csv) preceded implementation. The [first run](../data/vrx-6l/allocator/after.csv) and [paired repeats](../data/vrx-6l/allocator/) exposed an allocator regression. For 8,192 five-byte writes, choosing the active mapping for each request increased optimized upload CPU by 20% and 35% in reversed pairs. GCC 15.3 at `-O2` emitted a shared out-of-line reservation loop for single and block requests. With one mapping selection at slot begin it again specialized the single-request path. The slot now records one base per producer arena, relative to each logical source origin. Shared layouts have origin zero. This adds three pointers per plan. Only producer address calculation changed in this follow-up.

Pinned CPU 4, one warm-up, 101 verified trials per mode and scene, prior → per request → slot and reverse. The table shows both optimized recording medians in µs. This interval includes data stores and request logging. It excludes compilation, validation at submission and GPU execution. All three builds share the same source fixture, compiler flags and SDL test doubles. These timings do not isolate the cost of inlining from the change in addressing.

| 8,192 reservations | Prior | Per request | Slot |
|---|---:|---:|---:|
| Contiguous | 39.8 / 45.5 | 64.9 / 66.3 | 47.6 / 46.4 |
| Interleaved | 45.2 / 44.4 | 67.5 / 68.2 | 46.4 / 47.3 |
| Fragmented | 47.1 / 46.4 | 70.0 / 70.9 | 48.6 / 49.5 |

The remaining 0.9–7.8 µs per 8,192 writes in these pairs is a cost of the new path for small requests. Prefer bulk reservations where possible. Compiler peak and Vulkan allocation counters exclude fixed host plan fields. On this 64-bit build the slot and storage mapping pointers add 72 bytes per plan over 6K.4.

The final [standard CPU snapshot](../data/vrx-6l/after.csv) follows the [same five-trial protocol and timing boundaries](../benchmarks.md#sources-and-measurement-boundaries) as [6K.4](../data/vrx-6k4/after.csv). The median paired CPU change was +1.75% against the unchanged snapshot, +0.14% against 6K.4 and −33.17% across 22 comparable [Milestone 1](../data/vrx-baseline.csv) rows. All 32 cases matched recent counts, traffic, T1, T2 and compiler peak. Comparable M1 physical bytes were three times current traffic. Its start boundary was narrower. Empty, tiny and individual upload cases still cost more than M1. The largest increase against 6K.4 was the optimized 16 MiB upload at +11.3%. Its direction reversed in the paired repeats.

Separate baseline executables ran [prior](../data/vrx-6l/old-1.csv), [current](../data/vrx-6l/new-1.csv), [current](../data/vrx-6l/new-2.csv), [prior](../data/vrx-6l/old-2.csv) with median changes +0.64% and +1.70%. Optimized contiguous requests still took 6.3% and 11.3% more CPU. Tiny and empty results moved by about 0.12–0.17 µs in the two pairs. The four-worker transparent reference also rose about 7% in these short runs, which include thread startup.

In the pinned 101-sample short controls, optimized empty medians were 621 and 501 ns before vs 491 and 491 ns after. For tiny frames the extended harness uses a persistent worker, so compare only the serial compile interval. Its optimized medians were 440 and 431 ns before vs 431 and 440 ns after. The short standard timing shifts did not persist at this boundary. The thread startup variation remains unresolved.

### Reproduction of CPU controls

Use the repository root, an `edb9e76` checkout in `$prior` and the [experimental build tree](../../benchmarks/external/README.md#gpu-intervals-and-upload-placement) in `$out/sweep`. For the standard repeats compile the unchanged `benchmarks/vrx/cpu/vrx_baseline.c` with the flags below and run the two executables in the orders above without pinning. For the [focused samples](../data/vrx-6l/allocator/) apply the [small writes fixture change](../data/vrx-6l/allocator/small-writes.patch) in a temporary directory. The pinned control uses the extended harness with one worker. The write loop runs on the caller.

```sh
set -eo pipefail
patch -s -o "$out/writes.c" benchmarks/vrx/cpu/vrx_baseline.c < docs/data/vrx-6l/allocator/small-writes.patch
sed 's/!small_writes(scenes\[i\].kind)/scenes[i].kind != EMPTY \&\& scenes[i].kind != TINY/' "$out/writes.c" > "$out/short.c"
for version in slot prior per-request; do
    case "$version" in
        slot) lib=vendor/vrx ;;
        prior) lib="$prior/vendor/vrx" ;;
        per-request) lib="$out/sweep/vendor/vrx" ;;
    esac
    for target in writes short; do
        cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -I"$lib/include" -Ivendor/vrx/tests/support \
            "$out/$target.c" vendor/vrx/tests/support/test_gpu.c "$lib"/src/*.c \
            "$lib"/src/{recording,resources,compiler,backend,backend/sdlgpu}/*.c \
            $(pkg-config --cflags --libs sdl3) -o "$out/$target-$version"
    done
done
for label in prior-1 per-request-1 slot-1 slot-2 per-request-2 prior-2; do
    taskset -c 4 "$out/writes-${label%-*}" | gzip -n > "$out/$label.csv.gz"
done
for label in prior-1 slot-1 slot-2 prior-2; do
    taskset -c 4 "$out/short-${label%-*}" > "$out/short-$label.csv"
done
```

## Verification

The [library suites](../data/vrx-6l/tests.log), [shader ID variants](../data/vrx-6l/id-checks.log), eight placement tests per device and GPU smoke passed. The [smoke log](../data/vrx-6l/demo.log) shows 480,000 equal pixels and 12 timestamps with three regions and 148 B each. Rebuilt the library, recursive tree, Flecs benchmark and both examples using Bake. Ran 12 frames of the triangle on [SDL](../data/vrx-6l/triangle-sdl.log) and [Vulkan](../data/vrx-6l/triangle-vulkan.log) and Flecs instancing on [SDL](../data/vrx-6l/flecs_instancing-sdl.log) and [Vulkan](../data/vrx-6l/flecs_instancing-vulkan.log) on the NVIDIA desktop. Radeon coverage is offscreen. The [secondary-display limitation](backends.md#method-and-coverage) remains.

C formatting and warnings, installed headers, example syntax with Clang 19, shell syntax, Doxygen, strict mypy, SPIR-V validation, 14 comparison tests, the native bucket test, prior 6I, 6J, 6K.1 and 6K.4 summary reproduction and the ten architecture diagrams passed.
