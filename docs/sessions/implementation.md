# VRX implementation session

Implement and verify the requested milestone or subsection. If asked to continue the roadmap, select the earliest ready unfinished task. Stop at the requested boundary.

## Establish scope

Read [agent instructions](../../AGENTS.md), the [active checklist](../../TODO.md), [contracts](../../vendor/vrx/README.md), [architecture](../architecture.md) and [engineering findings](../engineering-findings.md). Check relevant [prior decisions](../../TODO-DONE.md) and [benchmark controls](../benchmarks.md).

Inspect the working tree and preserve unrelated changes. Identify dependencies, acceptance criteria and applicable shared checks. Follow the first-principles review in AGENTS.md before proposing edits.

## Implement and verify

1. Capture unchanged controls before performance changes. Keep historical snapshots intact.
2. Update affected contracts and types first. Implement the change across callers and tests. Keep affected diagrams consistent.
3. Use `bake` from the repository root and run the applicable shared verification checklist. For performance experiments, compare equivalent workloads and verify outputs. Save raw samples, reproducible commands, timing boundaries and limitations.
4. Update the roadmap and engineering findings under the repository workflow. Archive verified subsections and keep unfinished parents active. Follow the [retention policy](../../AGENTS.md#vrx-benchmark-retention) for saved results. Leave unverified tasks unchecked and explain what remains.

Report the changes, checks run, measured tradeoffs, rejected experiments and blockers. Identify the next ready task without starting it.
