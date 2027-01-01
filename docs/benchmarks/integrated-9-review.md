# Independent review of GPU-driven rendering

Reviewed `0a500519a7ff31a28f04d679b185f557c39d221a` on 2026-12-30.
Compared the [original milestone](https://github.com/KenthJohan/gxplan2/blob/537d503/TODO.md#9-add-gpu-driven-rendering-incrementally)
with the [final requirements](https://github.com/KenthJohan/gxplan2/blob/678ff78/TODO.md#96-integrated-verification-and-strategy-selection).
The earlier expectation that the compiler could choose a producer
does not survive the comparisons. The compiler can prove ranges,
ordering and legal batching. Future visibility, occupant changes and
tolerance for latency spikes belong to the application.

## Material findings

- **No general count threshold.** Paired light windows at the same
  87.52% empty ratio gave 1.014× fixed FPS at 2,500 slots (two wins of
  four) and 1.303× at 20,000 (four of four). Counted draws at the
  larger size took 0.743× device time. Their drained P50, P95 and P99
  were 0.838×, 0.876× and 1.048×. Detailed P99 was 0.793×. Require
  a longer tail study before claiming an improvement to a latency
  objective. At fixed packed arguments grouping won all 42 light
  pairs in each campaign. Repeated geometry still favored a single
  instanced command over splitting it.
- **CPU relief can cost GPU time.** Populated GPU generation beat
  instancing on a reusable plan in both campaigns, at 1.236× and
  1.214× the device cost. Beside simulation sparse throughput changed
  from 0.945× to 1.043× and P50 worsened both times. Keep the CPU
  alternative. Demonstrate GPU saturation before evaluating scheduling.
- **The direct costs are real.** Recomputed the pre-9.1 unique Vulkan
  ratios of 1.094× validation, 1.029× P50 and 0.978× host FPS. Compared
  with pre-9.3, busy 50k dynamic FPS was 0.972× on SDL and 0.973× on
  Vulkan. Populated CPU instanced validation rose in eight of eight
  pre-9.5 pairs from 20.198–20.298 to 21.881–21.971 µs. A single
  logical input spanning 10k records gave register / stack ratios
  of 1.000, 0.990, 1.011 and 0.932 across placements. With alternating
  owners and 10k physical draws the register variant lost 21/24.
  Preserve the independent checks. The [open controls](../../TODO.md#direct-costs-after-9)
  should isolate the representation under the same bindings and
  placements. Repeated interleaved writes remain placement-sensitive.
- **The traversal correction is narrow and justified.** In
  [recording](../../vendor/vrx/src/rendering/recording/packet.h) a direct
  indexed payload is strictly smaller than an array, and indirect
  addressing appends bytes. No writer inserts padding. A sealed
  worker at the minimum byte total can advance by a constant stride.
  [Gather](../../vendor/vrx/src/rendering/compiler/schedule.c) still checks
  state, sequence, flags and depth. Mixed arenas retain tagged
  traversal. The two 100k series won 27/32 host windows, with
  0.923–0.933× compile time. Inter-completion rates corroborate
  wall rates. No extra storage or per-record validation changes.

## Rechecking correctness

[Recording](../../vendor/vrx/src/rendering/recording/declarations.c) proposes dirty
pages against each destination. [Registry publication](../../vendor/vrx/src/rendering/resources/registry.c)
requires the expected writer set. The resource and generation are
part of the selection. [Validation](../../vendor/vrx/src/rendering/backend/validate.c)
compares the independent frozen draw and source against T2. This
covers buffer, offsets, 20-byte stride, command capacity, mode, enabled
features, geometry, payload and owner. CPU arguments can be read at
submission. For device writes only the envelope is available then.

[View IDs and access ranges](../../vendor/vrx/tests/support/visibility.h)
and the [smallest-ready-ID order](../../vendor/vrx/src/rendering/constraints/projection.c)
put classify before the optional scan and scatter for the timed views.
The [scan](../../vendor/vrx/tests/scan.comp) assigns disjoint spans,
synchronizes shared reads and writes and replaces just the block
totals. [Scatter](../../vendor/vrx/tests/runs.comp) takes the previous
inclusive prefix as its base. The last group writes both bounded counts,
independent overflow flags and a zero tail. The [direct Vulkan control](../../benchmarks/vrx/gpu/driven/direct_runs.h)
orders transfers before compute and compute writes before later reads.
[VRX submission](../../vendor/vrx/src/rendering/backend/submit.c) only clears a
pending slot after a successful wait. The [mutation and reuse tests](../../vendor/vrx/tests/support/visibility_images.h)
exercise sealed retries, release before submission, failed waits and
three-slot reuse. Readback follows completion and stays outside timing.

For scenes 5 and 7 I checked the detailed native call and command
capacity fields for every recorded frame. With 1,248 visible instances
in each view, post-fence audits gave 156 and 1,248 occupied slots per
view. Fixed and padded draws issue two calls and fetch the full
capacity. The native count path issues two calls with the same maxima
and consumes 312 or 2,496 commands. These executed counts follow from
the audited argument buffers and API semantics. There is no hardware
counter for actual per-command execution here. SDL cannot consume the
count. The [capability limits](integrated-9.md#capability-and-correctness-audit)
distinguish enabled features, exposed limits and tested sizes.

## Fresh runs and recomputation

I used `git archive` into a fresh directory, checked the exported
archive entry and reviewed the source delta. The only changes under
`vendor/vrx/src` were the two traversal files. I rebuilt and ran
the GPU suite on RTX and placement on RADV. I also rebuilt the
visibility, sweep, isolated Vulkan and operand probes. [Logs and
exit codes](../data/vrx-9/integrated/review/checks/) are separate
from [new samples](../data/vrx-9/integrated/review/). The four grid
modes passed 12 full-image checks each. All 482 strategy cases
(428 RTX and 54 native RADV) matched both archived campaigns on
the 12-frame image hashes and applicable per-view audit records.
That covers 5,784 frames apart from the isolated grid. The new
probe runs check rejection and the controlled binary difference.
Use the original six rounds for operand timing.

The [new light series](../data/vrx-9/integrated/review/plans-light/)
used the same 7800X3D, cores 4–7, RTX 5080, driver 620.85.02, and
two opposite orders. All 60 windows used six warm frames, 101
continuous frames through drain and 101 individually drained.
Results below compare GPU single against CPU instanced on a plan.
Ratios use the median of matched trials. Process CPU and FPS use
the continuous window. Device time uses its median frame. Latency
uses nearest ranks in the serialized window.

| Full uploads | FPS wins | FPS | Process CPU | Device | P50 | P95 | P99 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Populated | 4/4 | 1.305 | 0.646 | 1.228 | 0.805 | 0.806 | 0.826 |
| Sparse | 0/4 | 0.975 | 0.919 | 1.328 | 1.089 | 0.958 | 1.027 |
| Sorted | 2/4 | 1.036 | 0.819 | 1.201 | 1.007 | 0.981 | 1.004 |

[Independent arithmetic](../../benchmarks/vrx/gpu/driven/review9.py)
reads raw samples without importing a project reader or reading any
summary. The separate [project replay](../../benchmarks/vrx/gpu/driven/replay.sh)
also reconstructed the archived summaries. In the 570 supported
external windows, frame-level T1 and T2 sizes and emitted draws
matched the preceding milestone. The six unsupported timed bgfx
cases remain outside the rates. The long permanent timings, driver
and placement sweeps, examples, window tests, builds and static checks
use [original evidence](../data/vrx-9/integrated/checks/status.txt).
I did not repeat all of those campaigns.

To reproduce the calculations from the repository root, run

```bash
data=docs/data/vrx-9/integrated
python3 -B benchmarks/vrx/gpu/driven/review9.py "$data"
bash benchmarks/vrx/gpu/driven/replay.sh
```

Use the [same dependencies](integrated-9.md#reproducing-the-experiments)
and CPU affinity for fresh runs. The following commands assume the
measurement host. The operand build checks a specific GCC output.

```bash
set -euo pipefail
out=$(mktemp -d)
mkdir "$out/tree"
git archive 0a50051 | tar -xf - -C "$out/tree"
src=benchmarks/vrx/gpu/driven
(
    cd "$out/tree"
    export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
    radv=/usr/share/vulkan/icd.d/radeon_icd.json
    bash vendor/vrx/tests/run.sh --gpu
    env -u SDL_VIDEO_DRIVER VK_DRIVER_FILES="$radv" bash vendor/vrx/tests/run.sh --placement
    bash "$src/replay.sh"
    python3 -B "$src/test_strategy.py"
    for v in runs-light sweep-light; do bash "$src/visibility.sh" "$out/$v" "--$v"; done
    python3 -B "$src/runs.py" audit "$out/runs-light" "$out/audit"
    for group in plans scan density native-scan; do
        (
            v=sweep-light
            if [[ $group == plans ]]; then v=runs-light; fi
            if [[ $group == native-scan ]]; then export VK_DRIVER_FILES=$radv; unset SDL_VIDEO_DRIVER; fi
            taskset -c 4-7 python3 -B "$src/strategy.py" "$group" audit "$out/$v" "$out/$group-audit"
        )
    done
    bash "$src/isolated/build.sh" "$out/grid"
    for mode in 0 1 2 3; do VK_LAYER_VALIDATE_SYNC=1 "$out/grid/grid" "$mode" 1; done
    taskset -c 4-7 python3 -B "$src/strategy.py" plans light "$out/runs-light" "$out/plans-light"
    bash "$src/host.sh" "$out/host" "$PWD" --operand
    for v in 3-0 stack-0 register-0; do taskset -c 4 "$out/host/$v" > "$out/$v.csv"; done
)
python3 -B "$src/review9.py" docs/data/vrx-9/integrated "$out"
```

## Acceptance and verdict

| Scope | Independent verdict |
|---|---|
| 9.1–9.2 | Pass. Resident addressing and revision tests passed. Static one-draw FPS was 2.074× repacking. Clustered 10% edits with 64-record pages gave 1.355×. Keep repacking for scattered updates and as the rebuild oracle. |
| 9.3 | Pass. Fixed visibility retains CPU indirect and direct Vulkan controls. The rejection and lifetime tests cover malformed arguments and selected bindings. Keep direct instancing for known groups. |
| 9.4 | Pass. Reuse, overflow, ordered records and empty transitions agreed with the bounded CPU result. A reused CPU plan did not erase the populated GPU win. |
| 9.5 | Pass. Grouping and count controls, full-image coverage checks and supported limits held. Coverage gained 10.3% in the final high-coverage light case and lost 2.1% with little coverage. Keep the application proof separate. |
| 9.6 controls and costs | Pass for [criteria 1, 5 and 6](integrated-9.md#acceptance-audit). Both orders, all four permanent matrices and the disabled comparisons support the traversal decision. Host validation, contention and write placement remain open investigations. |
| 9.6 producer, consumer and equivalence | Pass for criteria 2–4 and 7. At 1,025 blocks the final native RADV hierarchy won all twelve FPS pairs across both counters. No sustained RTX crossover. Isolated meshlets achieved 1.694× FPS with compressed topology. The descriptor comparison won three of four with substantial control variation. Neither supports a renderer policy. |
| Shared checks and parent | Pass. Both backends, supported capabilities, measured deferrals, archived controls and verification meet the parent criteria. No blocking finding or unverified requirement remains. |

**Milestone 9 is complete.** Keep explicit selection. The data support
testing GPU-bound delivery next. They do not establish that the current
small scenes are GPU-bound, that state changes inside a compatible
run are cheap, or that irregular work expansion would benefit from
a different execution model.

## Hardware inventory for follow-up

After the independent review, at `ab42691`, I checked the local
Vulkan drivers again with `vulkaninfo` on 2026-12-30. Both report
`VK_EXT_device_generated_commands` revision 1 and
`deviceGeneratedCommands`. The [stage masks](../data/vrx-9/integrated/roadmap/roadmap-stages.log.gz)
and [limits](../data/vrx-9/integrated/roadmap/roadmap-capabilities.log.gz)
differ. The logs include the driver selection and filters. Both
[queries succeeded](../data/vrx-9/integrated/roadmap/status.txt).

| Reported property | RTX 5080, 620.85.02 | RADV Raphael, Mesa 26.2.4 |
|---|---:|---:|
| Maximum sequences | 4,194,303 | 1,048,576 |
| Maximum tokens | 32 | 128 |
| Maximum indirect pipelines | 16,384 | 4,096 |
| Maximum indirect stride in bytes | 4,294,967,295 | 2,048 |
| Pipeline and shader binding stages | Include vertex and fragment | Compute only |

Those masks distinguish graphics command support from the ability
to select a different graphics pipeline. Start the dynamic graphics
comparison on RTX. Check the actual enabled layout and supported
operations before timing any path. Neither driver listed
`VK_AMDX_shader_enqueue`. No device-generated pipeline selection or
work graph was enabled, compiled or timed in this assessment.
