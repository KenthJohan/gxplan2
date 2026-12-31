# VRX independent evaluation session

Evaluate the requested milestone or subsection. Keep repository files unchanged unless the user requests edits. Use temporary output directories for reruns.

## Review the evidence

1. Follow the [roadmap workflow](../../AGENTS.md#vrx-roadmap-workflow). Locate the original criteria for the requested scope in the [roadmap](../../TODO.md) or [archive](../../TODO-DONE.md). Read the relevant [findings](../engineering-findings.md), [contracts](../../vendor/vrx/README.md) and [architecture](../architecture.md).
   For condensed entries, use the historical checklist revision recorded in the archive to recover individual tasks.
2. Inspect relevant commits, uncommitted changes, callers and tests. Map each criterion to evidence. Check ordering, resource lifetimes, failure handling and output equivalence where applicable. For the work compiler, check the bounds of the reference cases and whether the reference computes its answers independently.
3. For performance claims, trace the [benchmark report](../benchmarks.md) to raw samples. Check workload parity, hardware, flags, warm-up, sample counts and instrumentation overhead. Recompute key statistics and rates. Compare repeated runs and investigate regressions.
4. Separate logical inputs from physical work, CPU stages from device timestamps and serialized latency from continuous throughput. Avoid summing overlapping intervals or independent percentiles.
5. Rerun relevant checks where feasible. Replay saved samples first. Apply [verification by change](../../TODO.md#verification-by-change) before collecting new timings. Distinguish fresh observations, independently recalculated results and reported-only evidence. Record missing checks and their impact.

## Deliver the review

Lead with the most consequential findings and cite files, lines or datasets. Explain the impact and smallest experiment that would resolve each uncertainty. State which criteria passed, failed or remain unverified. Apply the [roadmap critique guidance](../../AGENTS.md#roadmap-critique) even when all criteria pass. Recommend any findings updates and give a clear verdict on readiness for the next task.
