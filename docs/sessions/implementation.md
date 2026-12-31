# VRX implementation session

Implement and verify the requested milestone or subsection. For general continuation, take one ready step from [Where to start](../../TODO.md#where-to-start). Stop at the requested boundary.

## Establish scope

Follow the [roadmap workflow](../../AGENTS.md#vrx-roadmap-workflow). State the behavior to preserve, the decision this step must resolve and where to stop. For standalone Work tasks start with the [model](../work-model.md) and [C11 checks](../../vendor/work/README.md#build-and-test). Use [renderer controls](../benchmarks.md) when the task calls for them.

Inspect the working tree and preserve unrelated changes. Identify dependencies, acceptance criteria and applicable shared checks. Follow the first-principles review in AGENTS.md before proposing edits.

## Checkpoints and recovery

Resume from the [task note](../../TODO.md) and matching [archive entry](../../TODO-DONE.md). If the evidence confirms completion or a stated stop condition still holds, report it and stop. A missing chat reply alone is no reason to repeat the work.

- **During implementation**, replace the task note after each substantial change or verification batch. Keep the current result, evidence link and next step or reopening condition. Leave detailed logs with the evidence.
- **Before a long run**, record the command, source revision, relevant local changes and fresh output directory in the note. Have the shell save the log and exit status separately from benchmark samples.
- **After an interruption**, inspect `git status --short`, staged and unstaged diffs, new files, running jobs and saved results. Wait for checks already running for this task. Reuse results only when they cover the current code, inputs and backend. Treat missing exit status as unconfirmed. Recover missing or stale checks and diagnose failures before retrying. Count valid samples toward the original limit, including losses.

## Implement and verify

1. Apply [verification by change](../../TODO.md#verification-by-change). Capture unchanged controls before performance changes. Keep historical snapshots intact.
2. Update affected contracts and types first. Implement the change across callers and tests. Keep affected diagrams consistent.
3. Use `bake` from the repository root and run the applicable [shared checks](../../TODO.md#implementation-and-verification-checklist). For performance experiments, compare equivalent workloads and verify outputs. Save raw samples, reproducible commands, timing boundaries and limitations.
4. Update the roadmap and archive per the [workflow](../../AGENTS.md#vrx-roadmap-workflow). Revise [findings](../../AGENTS.md#vrx-engineering-findings) when conclusions change. Follow the [retention policy](../../AGENTS.md#vrx-benchmark-retention) for saved results. Leave unverified tasks unchecked and explain what remains.

Report the changes, checks run, measured tradeoffs, rejected experiments and blockers. If implementation or verification challenges a roadmap assumption, [propose a revision](../../AGENTS.md#roadmap-critique). Identify the next ready task without starting it.
