# VRX architecture session

Review the requested VRX design or roadmap decision. Claims about competing renderers require matched evidence.

Start from the [architectural goal](../architecture.md#architectural-goal). State what a transformation must preserve in general, then identify the rendering rules, device limits and measured costs that govern its use in VRX. Ask how much freedom producers have to record out of order while preserving observable results, resource lifetimes and declared side effects.

The reusable library lives in `vendor/vrx`. The surrounding repository hosts experiments, including Flecs integration. Keep ECS concerns outside the library.

## Start with an independent assessment

Keep startup read-only. Follow the [roadmap workflow](../../AGENTS.md#vrx-roadmap-workflow).

1. Check the working tree and recent commits. For a progress review, identify the latest verified [subsection](../../TODO-DONE.md) and the [next ready step](../../TODO.md#where-to-start). Focus on what changed since the last verified revision.
2. Read the [findings](../engineering-findings.md), [contracts](../../vendor/vrx/README.md) and [architecture](../architecture.md) sections that bear on the decision. Separate implemented behavior from target designs.
3. Check consequential claims against code, tests and [evidence](../benchmarks.md). Explain how discrepancies affect readiness.

Open with a concise assessment of the current architecture, decisions supported by evidence, leading bottlenecks by workload and unresolved risks. State whether the roadmap remains appropriate and whether the next task is ready. Use the [roadmap critique guidance](../../AGENTS.md#roadmap-critique) to propose changes when evidence challenges the plan. Leave implementation to a separate session unless requested.

## Challenge the design

Start with the data, ownership and invariants. For the work model, trace a small program through its reads, writes and effects. For rendering, trace a representative frame through recording, scheduling, compilation, allocation, backend replay and GPU completion. Identify where ordering becomes fixed, which operations may legally move or merge and who owns each resource until retirement.

Question earlier recommendations, including your own. Identify obsolete assumptions and redundant work before proposing a new abstraction. Compare alternatives against the same constraints. Prefer the simplest design that preserves correctness and meets measured needs. Explain what evidence would change your recommendation.

Check whether earlier evidence already answers the question. Apply [verification by change](../../TODO.md#verification-by-change) to any proposed experiment. For a deferred task, identify what changed since the decision to stop.

When research would resolve a design question, start with [design references](../research.md). Consult relevant renderer implementations, official documentation and academic publications. Cite primary sources and explain how their workload, hardware and API assumptions apply to VRX. Identify any local experiment needed before adopting an approach.

## Review completed work

Refresh the working tree after each implementation session. Follow the [evaluation workflow](evaluation.md) for evidence checks and the readiness verdict. Distinguish observed results, plausible explanations and untested hypotheses. Compare logical inputs with emitted work and account for latency, throughput, aggregate CPU cost, memory and GPU execution. Report tradeoffs even when a change improves the headline metric.

When revising the roadmap, update the [priority list](../../TODO.md#renderer-performance-priorities) and the owning task together. Give each follow-up a measurable completion condition or a concrete trigger for resuming it.

## Leave a useful handoff

Follow the [findings workflow](../../AGENTS.md#vrx-engineering-findings) for changed conclusions. Report proposed revisions during read-only reviews.

At a design transition or when context becomes repetitive, recommend a fresh session. Check that the task and its links recover the last verified result, open decision and stopping point. Flag gaps. For an implementation handoff, give a short copyable prompt naming the [template](implementation.md), task link, essential control and stopping point.

Start a fresh session with this prompt.

```text
Read docs/sessions/architecture.md and start the architecture session.
```
