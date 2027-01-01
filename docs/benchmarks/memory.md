# Resource lifetime and memory stress

Use the [historical runner](../../benchmarks/README.md#historical-experiments) at `ff6a675` for the experiment commands below.

[Benchmark index](../benchmarks.md) · [Reuse contract](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/README.md#resource-lifetime-and-memory-stress)

**Keep explicit slot fences.** The three slots retained 45 MiB of upload capacity as demand fell. After returning to 1k draws the process still occupied 1.45 GB. The Vulkan counters cannot attribute that footprint to command storage.

## Reproduction and boundaries

2026-12-16 on `7ddeaa0` plus these test changes. Ryzen 7 7800X3D, Linux 7.3.0-15-generic, RTX 5080, NVIDIA 620.73.04, SDL 3.5.0 Vulkan. GCC 15.3.0, GNU C11, `-O2 -Wall -Wextra -Werror -pthread`, compiler clocks enabled. Run in a fresh directory.

```sh
bash benchmarks/run.sh --gpu-memory /tmp/vrx-memory
python3 -B benchmarks/tools/vrx_gpu_memory.py /tmp/vrx-memory
```

The [runner](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/vrx/gpu/vrx_gpu_staging.c) repeats the [6G.3A strict draw sweep](replay.md#direct-sdl-recording) in two fresh processes. Skip the 100k resident and dynamic prelude to observe first growth. Ascending runs VRX then direct SDL, descending reverses both size and path. Each size runs fixed, geometry, material and pipeline in that order. Both paths build T2. Each of 96 groups has two checked frames, three warm-ups and 11 samples. The last sample also gets readback. The [checker](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/tools/vrx_gpu_memory.py) reconciled all 1,536 frames including reference copies with Vulkan draw, instance, region and transfer counts. Checked images, geometry, matrices and instance records agreed.

In the [raw samples](../data/vrx-6g5/samples.csv.gz), `memory=0` is after setup. Filter on `idle=0` for one row per submission. Each group ends with another snapshot after SDL device idle, before readback, retaining the final frame's counters. The slot fence still belongs to VRX. Polling, readbacks and drains disrupt cadence. These runs measure memory, with no throughput inference or change to production performance. For scale, 100k VRX geometry times below use the [replay boundaries](replay.md#reproducing-the-replay-comparison), in ms as median / P95. Nearest-rank P99 equals P95 at 11 trials.

| Order | Compile | Replay | CPU through submit | GPU |
|---|---:|---:|---:|---:|
| Ascending | 2.96 / 3.12 | 15.18 / 15.32 | 23.65 / 23.87 | 2.19 / 2.39 |
| Descending | 2.95 / 3.02 | 13.98 / 14.19 | 22.40 / 22.64 | 2.30 / 3.32 |

## Staging demand and capacity

Each transfer allocation holds 15,728,640 B. All three retain 47,185,920 B until backend finalization. Destination storage separately reserves the same total across vertex, index and storage buffers. Each slot writes 60, 6 and 80 bytes per input in partitions starting at 0, 6 MiB and 7 MiB. The exclusive high offset includes holes. Occupied spans equal transferred bytes here. The table uses the last write in each slot after a full rotation. At idle no outstanding GPU work requires those bytes.

| Inputs | Occupied B per slot | Exclusive high B | Internal gaps B | Unused B per slot | Occupied B across slots | Unused B across slots |
|---|---:|---:|---:|---:|---:|---:|
| 100k peak | 14,600,000 | 15,340,032 | 740,032 | 1,128,640 | 43,800,000 | 3,385,920 |
| 1k before or after peak | 146,000 | 7,420,032 | 7,274,032 | 15,582,640 | 438,000 | 46,747,920 |

The host T2 list reached 16,400,140 B used including reference work and retained 16 MiB. The last descending pipeline frame needed only 132,140 B. The compiler's working estimate peaked at 49,131,452 B. These counters overlap and cannot be summed with process residency.

## Command buffers and process memory

The [Vulkan layer](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/support/gpu/vrx_gpu_memory.h) counted successful command buffer allocations, explicit frees and implicit frees on pool destruction. Setup already held 258 handles. Cumulative allocations, peak live and post-idle live all stayed at 258. Only two distinct handles recorded render passes in each sweep. EXT_memory_budget heap usage estimates stayed at 105,054,208 B device-local and 124,080,128 B elsewhere. Neither counter exposes command pool backing bytes, internal driver allocations or SDL's own command metadata.

[Linux RSS](../../benchmarks/support/gpu/vrx_gpu_rss.h) in decimal MB, sampled after submission and idle, then at [teardown](../data/vrx-6g5/teardown.csv). Peaks are sampled maxima. The final three columns follow release of VRX storage, release of SDL resources after the cycling controls, and GPU device destruction before window teardown.

| Order | Setup | Peak | Idle at 100k | Idle at 1k | VRX freed | SDL resources released | Device destroyed |
|---|---:|---:|---:|---:|---:|---:|---:|
| Ascending | 432 | 1,488 | 1,455 | 443 | 1,430 | 1,443 | 882 |
| Descending | 432 | 1,474 | 1,441 | 1,453 | 1,426 | 1,439 | 722 |

The 1k endpoints differ by about 1 GB. Device destruction released a substantial fraction. Process-wide RSS includes allocator retention, mappings, readback, compiler and driver storage. It can miss transient peaks and cannot establish a leak or identify an owner. Repeated growth after identical high-water cycles would warrant allocation tracing before changing reuse policy.

## Who owns reuse

| Allocation | Reuse rule |
|---|---|
| Mapped transfer per slot | [Begin](../../vendor/vrx/src/rendering/backend/submit.c) waits and retires the selected slot before mapping with cycling disabled. Cancellation unmaps without advancing the slot. |
| Shared vertex, index and storage buffers | The same fence protects disjoint destination ranges. [Replay](../../vendor/vrx/src/rendering/backend/sdlgpu/replay.c) disables cycling on every partial upload. Whole-buffer rotation could lose earlier writes needed by later draws. |
| Persistent and imported buffers | Recording pins survive release and recompilation. Submission retains allocation references through completion, cancellation drops pins. The external owner retains imports. |
| T1, T2 and compiler jobs | Producers join before compilation. The synchronous executor joins before publication or reuse. SDL has recorded native work by submit return. SDL owns native command storage. |

The [cycling control](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/vrx/gpu/vrx_gpu_cycle.h) compares three explicit transfer objects and three destination ranges with one cyclable transfer and one cyclable whole destination. Both throttle to three outstanding submissions. Every submission writes a complete 1 MiB pattern and copies it to a unique download offset. Both orders verified every byte across [192 submissions](../data/vrx-6g5/cycling.csv). Both observed three distinct mapped addresses per run. Addresses cannot prove the number or size of backing allocations. Cycling is viable for full replacement. It provides no independent retirement signal for registry references or preservation guarantee for partial updates.

## Lifetime and executor stress

The [resource suite](../../vendor/vrx/tests/resources.c) uses SDL doubles to inspect exact native object identity and release timing independently of GPU speed. [60 generations](../data/vrx-6g5/churn.csv) created and released 120 owned buffers while recording, submitted 48 frames and cancelled 12. Outstanding pairs survived until their slot wait. Cancelled pairs retired immediately. All 48 fences retired and all created buffers were released. Four recording arenas interleaved strict sequences. After inline compilation the test poisoned T2 and the generated table, recompiled and compared the full command and staging spans byte for byte before submission or cancellation.

| Draws | Trials | T1 B | Staging B | T2 B | T2 retained B | Working estimate B | Dispatches |
|---|---:|---:|---:|---:|---:|---:|---:|
| 16,384 | 40 | 1,310,720 | 1,310,720 | 327,852 | 524,288 | 4,084,012 | 4 |
| 64 | 20 | 5,120 | 5,120 | 1,452 | 524,288 | 36,652 | 0 |

Each worker retained a 360,448 B packet arena and 64 B descriptor. The [pool](../../vendor/vrx/tests/support/pool.h) occupied 480 B excluding thread stacks and runtime allocations. Startup took 100 µs once. Four threads rotated assignments and delayed lane zero by 500 µs per dispatch. At 16,384 draws inline wall time was 304 / 316 / 958 µs and delayed parallel was 2,442 / 2,507 / 2,593 µs (median / P95 / P99). Summed launch and join intervals were 14.9 / 23.0 / 29.7 and 18.3 / 24.9 / 25.4 µs respectively. These exclude the injected delay inside the worker interval. Inline ran first and the small case stayed inline under automatic thresholds. This tests lifetime and determinism, without estimating a scheduling crossover.

## Verification

Both Bake rebuilds, installed header comparisons and public consumer compilation passed. The [shared suites](../../vendor/vrx/README.md#tests), 808 extended trials, four demo frames, 480,000 matching pixels and twelve timestamped frames passed. GCC warnings as errors, Clang 19 analysis, formatting, Bash syntax, strict mypy 2.5.0, Doxygen and resource ASan, UBSan and leak checks passed. Analysis exposed an invalid budget and bulk combination in the generic staging fixture. It now requires fixed or adaptive quotas before reservation. Existing series already obeyed that constraint.
