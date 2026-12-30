# VRX implementation session

Implement and verify the requested milestone or subsection. If asked to continue the roadmap, select the earliest ready unfinished task. Stop at the requested boundary.

## Establish scope

Read [agent instructions](../../AGENTS.md) and the [active checklist](../../TODO.md). Use the behavior under test to select the relevant sections of the [renderer contracts](../../vendor/vrx/README.md), [architecture](../architecture.md), [engineering findings](../engineering-findings.md), [prior decisions](../../TODO-DONE.md) and [benchmark controls](../benchmarks.md).

Inspect the working tree and preserve unrelated changes. Identify dependencies, acceptance criteria and applicable shared checks. Follow the first-principles review in AGENTS.md before proposing edits.

## Checkpoints and recovery

When resuming a named subsection, check its entry in [TODO.md](../../TODO.md) and [TODO-DONE.md](../../TODO-DONE.md) first. If the archive and evidence confirm completion, report the result and stop. A missing chat reply alone is no reason to repeat the work or start the next subsection.

- **During implementation**, update the [roadmap note](../../AGENTS.md#vrx-roadmap-workflow) in place after each substantial change or verification batch. Summarize what changed, what passed or failed, where the evidence lives and the next unfinished step.
- **Before a long run**, record the command, source revision, relevant local changes and fresh output directory in the note. Have the shell save the log and exit status separately from benchmark samples.
- **After an interruption**, inspect `git status --short`, staged and unstaged diffs, new files, running jobs and saved results. Wait for checks already running for this task. Reuse results only when they cover the current code, inputs and backend. Treat missing exit status as unconfirmed and rerun any missing, failed or stale checks.

## Implement and verify

1. Capture unchanged controls before performance changes. Keep historical snapshots intact.
2. Update affected contracts and types first. Implement the change across callers and tests. Keep affected diagrams consistent.
3. Use `bake` from the repository root and run the applicable [shared checks](../../TODO.md#implementation-and-verification-checklist). For performance experiments, compare equivalent workloads and verify outputs. Save raw samples, reproducible commands, timing boundaries and limitations.
4. Before the final reply, update the roadmap and engineering findings. Replace the completed checklist and progress note with the verified archive entry and evidence links. Keep unfinished parents active. Follow the [retention policy](../../AGENTS.md#vrx-benchmark-retention) for saved results. Leave unverified tasks unchecked and explain what remains.

Report the changes, checks run, measured tradeoffs, rejected experiments and blockers. If implementation or verification challenges a roadmap assumption, [propose a revision](../../AGENTS.md#roadmap-critique). Identify the next ready task without starting it.
