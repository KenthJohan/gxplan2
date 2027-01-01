# AGENTS.md — First-Principles Engineering & Ground-Up Design

## Project context

[VRX](README.md) covers work compilation and rendering. The portable Work compiler reasons about operations, storage and observable effects. In the C renderer, workers record draw packets (T1). The rendering compiler orders them and emits a command stream (T2) for SDL GPU or native Vulkan. Renderer tests deliberately change recorded commands to check that submission rejects incorrect draws and that valid frames reproduce reference images and buffers.

For implementation work, start by naming the requested subsection and the behavior it must preserve. For the work compiler, state the observable inputs, outputs and effects. For the renderer, name the rendering behavior. Keep the work within that scope, including the required verification.

## Core Directive
Do NOT default to minimal, surface-level patches or wrappers around flawed abstractions. When an API, schema, spec, or architecture is broken, inconsistent, or fighting the actual problem, fix the root cause from the ground up.

## 1. First-Principles Analysis (Before Writing Code)
Before proposing any edit, state your reasoning explicitly in this order:
1. **The Fundamental Problem:** What is the system actually trying to achieve at the data, state, and invariant level?
2. **Audit the Existing Spec & API:** Are the current types, endpoints, contracts, or specs broken, misleading, or overly coupled? Do NOT assume existing interfaces are sacred.
3. **Challenge Assumptions:** List any legacy conventions or workarounds in the current code that exist only to patch an earlier design flaw.
4. **Delete Before Adding:** Identify dead abstractions, redundant adapters, or flawed specs that should be removed or replaced rather than wrapped.

## 2. Anti-Workaround Rules (Strictly Enforced)
- **Fix the cause of a bug. Do not add a workaround that hides the symptom.**
  - Do NOT add defensive null checks, silent fallbacks, `try/catch` swallowers, or special-case `if` branches to mask upstream bugs or broken contracts.
  - Trace every bug back to the invalid state, broken spec, or flawed API that produced it, and fix it there.
- **Never paper over a bad API:** Do not write adapter layers, translation shims, or defensive hacks to accommodate a broken internal API or spec. Fix the API and spec directly.
- **No "minimal diff" bias on broken foundations:** Prefer a clean, breaking internal refactor over a small patch that preserves technical debt.
- **Single Source of Truth:** If code and specification (OpenAPI, JSON Schema, types, docs) disagree, determine which represents the true domain requirement, fix the spec first, and align all callers and tests to it.

## 3. Execution Workflow
1. **Prove the Root Cause:** For any bug or design flaw, state in one sentence *why* the invalid state was possible in the first place and how your change makes it impossible.
2. **Propose the Ground-Up Design:** Briefly outline the clean target architecture/spec and list every file/caller that will be updated.
3. **Update the Spec & Types First:** Modify the core schemas, interfaces, and API contracts before touching implementation details.
4. **Refactor Callers & Tests:** Update all consumers cleanly—do not leave deprecated shims or backward-compatibility wrappers unless explicitly requested for an external public API.
5. **Verify only affected behavior.** Follow the [verification scope](#verification-scope) below.

### Verification scope

- For a local change, run only the builds, tests, lint and type checks needed to verify the changed behavior and affected callers. Skip unrelated examples, backends, GPU suites, benchmarks and repository-wide checks.
- For example, after changing console output in `examples/flecs_modules`, run `bake run examples/flecs_modules -- --frames 1` and check the output. For documentation-only edits, check the changed text and any affected links.
- Expand coverage only when a shared dependency or a failure points to a wider impact, the user requests it, or an applicable milestone closure criterion requires it. State the reason before running broader checks. Run the full suite only when that scope warrants it.

## 4. When to Ask Before Breaking
- **Proceed autonomously** on internal modules, private APIs, internal specs, and unshipped features.
- **Ask for confirmation ONLY** before changing public/external versioned APIs, production database schemas with live data, or billing/auth boundaries.


# AI Build Notes

## Compile

- Build this project from the repository root with `bake` (the user's shell aliases `bake` to `bake3`; always use the `bake` command).
- Example:

```sh
bake
```

- For a recursive rebuild, use `bake rebuild -r`. Bake skips `examples/` during recursive discovery. Build affected examples individually.

- For package/library compile checks only, use `bake rebuild` to quickly verify the library code builds.
- To rebuild a specific app or package, pass its bake project path: `bake rebuild <bake_project_path>`.
- Example:

```sh
bake rebuild examples/triangle
```

- If public headers (for example `vendor/draw/include/draw.h`) change, run `bake rebuild` so the generated headers under `bake3/include/` are refreshed; otherwise stale headers can cause editor/type-check mismatches.

## Run

- Run this project from the repository root with `bake run`.
- Example:

```sh
bake run
```

- To run/test a specific app or package, pass its bake project path: `bake run <bake_project_path>`.
- Example:

```sh
bake run examples/triangle
```

- When all examples need verification, `bash examples/smoke.sh` runs `flecs_modules` for 12 updates and the rendering examples for 12 frames on each backend, including both extraction modes of `flecs_incremental`.


## Repository ownership

- Keep `examples/` focused on examples using public APIs. Shared SDL pipelines and shaders live in `support/rendering/`.
- Keep renderer correctness and integration checks in `vendor/vrx/tests/`. When the renderer suite is in scope, run `bash vendor/vrx/tests/run.sh` independently of benchmarks.
- Preserve the independent C11 build and GPU-free tests of [Work within VRX](docs/architecture.md#work-within-vrx). Rendering may depend on Work. Work must build without the renderer. Keep the executable reference with Work tests and rendering fixtures with the renderer.
- Keep performance workloads and probes in `benchmarks/`. Follow the [runner instructions](benchmarks/README.md) and [Flecs controls](benchmarks/flecs/README.md). Run `bake rebuild benchmarks/flecs` explicitly when verifying that target.
- Keep historical reports and raw data under `docs/`. Reproduction commands run from the repository root unless specified.

## VRX session templates

Use the template matching the requested session. Start from the current tree and [roadmap entry point](TODO.md#where-to-start). Treat chat handoffs as pointers and verify progress on disk.

- [Architecture](docs/sessions/architecture.md) for design, research and roadmap review.
- [Implementation](docs/sessions/implementation.md) for delivering a named milestone or subsection.
- [Evaluation](docs/sessions/evaluation.md) for an independent review of completed work.

## VRX roadmap workflow

Read the selected [task](TODO.md), its parent criteria and dependencies, the applicable [Work](vendor/vrx/WORK.md) or [renderer](vendor/vrx/README.md) contracts and matching [archive entries](TODO-DONE.md). Use headings and targeted searches to find them. Expand to other sections when a dependency, failure or requested review needs them. Summarize large logs and link the evidence. Keep one current checkpoint and avoid copying task lists into prompts or other documents.

When a milestone names an authoritative design, follow its shared rules and the linked step during implementation and review. Verify required removals and exit conditions before closing the step. Keep progress in TODO.md. If evidence warrants a design change, revise the design before implementing it. In read-only reviews, report the proposed revision.

1. Follow the user's requested scope. For general continuation, use [Where to start](TODO.md#where-to-start). Use [renderer priorities](TODO.md#renderer-performance-priorities) for renderer performance requests. Skip deferred work until its stated trigger is met. Apply [verification by change](TODO.md#verification-by-change) before proposing a new experiment. Refer to active work by name. Preserve existing numbers and give new milestones unused numbers in the [ID lookup](TODO.md#milestone-id-lookup).
2. Keep unfinished work, dependencies, parent completion criteria and shared checks in TODO.md. Check a task only after implementation and verification. For partial or blocked work, keep one current note beside the unchecked item so work can [resume from disk](docs/sessions/implementation.md#checkpoints-and-recovery) if a session ends early.
3. Before closing a milestone or independently verifiable subsection, confirm each acceptance criterion, run applicable shared checks and update the owning package's contract documentation. Record failed or unavailable checks and leave the work open if required verification is missing.
4. In the same change, replace the completed checklist with a concise entry in TODO-DONE.md. Preserve the number, title, verification date, acceptance criteria, outcome, limitations and evidence links. Include a revision when available. Keep unfinished parents active with a link to verified subsections. Close the parent only after its own criteria and shared checks pass.
5. Keep each detailed task in one place. Update links and progress summaries, report blockers and add follow-ups beside their dependencies without rewriting historical results. Keep design references in [docs/research.md](docs/research.md).

### Roadmap critique

During architecture, implementation and evaluation sessions, challenge the relevant roadmap assumptions,
dependencies, priorities and acceptance criteria when evidence warrants it. Raise material concerns even
when the user has not asked for a review. A passing checklist can still leave the original question unanswered.

- Name the affected task. Cite the contract, code, failing case or matched measurements that challenge it.
  Distinguish the observation from its interpretation and explain the impact on the next decision.
- Propose a specific change to the task, its order or its completion criteria. State the tradeoff and what
  evidence would reverse the recommendation. If the evidence is inconclusive, propose the smallest test
  that would distinguish the alternatives. Avoid speculative additions to the backlog.
- In read-only sessions, report the proposal. When revising the roadmap within scope, update the affected
  item, dependencies and summary together. Keep the original criteria visible when evaluating completed
  work. Never weaken a failed check to close a task or silently redirect the user's requested work.

## VRX benchmark retention

- Keep reference baselines, regression fixtures, measurement methods, summaries and reproduction tools in Git. Link each subject report from the [benchmark index](docs/benchmarks.md). Preserve original samples, controls and repeats needed for open comparisons, including later milestones. Write fresh runs to a separate directory.
- Store CSV snapshots of 100 KiB or more as deterministic `.csv.gz` files. Keep smaller tables readable. Check consumers before conversion, verify decompressed bytes against the original and update links. Record hardware, build, timing boundaries, sample counts and limitations with the results.
- Review superseded sweeps after integrated comparisons. Before removing unique samples from Git, verify a durable archive by restoring it and checking its SHA-256 digest. Record the archive location, digest and retrieval instructions in the subject report. Keep evidence in Git until that is possible. Discard temporary duplicates only after confirming coverage.

## VRX engineering findings

- Read the relevant [engineering findings](docs/engineering-findings.md) when starting an architecture session, evaluating a milestone or revisiting a design decision. Check the linked evidence and current contracts before applying a conclusion to a new workload.
- Architecture sessions maintain the guide after significant milestone reviews and before handoffs. Update it when verified evidence changes a conclusion, including when another session produced the evidence. Keep startup assessments, independent evaluations and explicitly read-only requests read-only. In those cases, report any proposed revisions.
- Revise existing conclusions in place and remove duplication. Keep useful reasons for rejecting alternatives and identify what could justify reconsideration. Avoid session logs and routine status entries.
- When verified results change a decision, assumption or open question, revise the relevant finding in the same change as the benchmark or contract documentation. Include significant submilestones while their parent remains active. Advance the coverage marker after reviewing the evidence.
- State the workload, measurement boundary, tradeoff and limits. Link to the supporting section. Distinguish retained behavior, deferred experiments and target designs. If newer evidence supersedes a finding, explain why and preserve the historical measurements.
- Keep the guide concise. Link raw results from the subject reports under docs/benchmarks/. Keep contracts in the owning package's README and task status in TODO.md and TODO-DONE.md. Verify changed links and anchors.

## VRX documentation conventions

- Read the affected sections of [the architecture](docs/architecture.md) before changing module boundaries or execution contracts. Label implemented behavior and target designs separately.
- Use Mermaid for architecture, dependencies, execution flow and state transitions. Keep each diagram in one place and link to it from other documents.
- Use Markdown tables for responsibilities and comparisons, and fenced text blocks for directory trees and memory layouts.
- Update affected diagrams alongside contract changes. Check that they render and that links still resolve after changing headings.
