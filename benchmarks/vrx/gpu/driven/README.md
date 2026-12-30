# GPU-driven controls

These are application experiments. Temporal selection is off. See the
[renderer contract](../../../../vendor/vrx/README.md#compute-generated-indexed-draws)
and [reference cases](../../../../docs/benchmarks/runs.md#workloads-and-attribution).
Keep generation, grouping and count consumption independent. Strategy 9
uses the CPU instanced list on a plan with the same two ordered render
groups and full uploads as strategy 1. A view with no draws still clears
or loads its target. The original four visibility strategies stay available.

The scan comparison keeps the classifier, stable candidate ranks, arguments,
records, guards and overflow semantics fixed. The original scatter reduces
all preceding block totals for each block. A hierarchical variant inserts
one ordered compute dispatch per view. It replaces only the block totals
with inclusive prefixes in the same allocation. Workgroup-local record
and command ranks stay unchanged. Scatter takes the previous prefix
(or zero) and the last prefix gives the requested counts. Check every
defined word and all pixels after completion. Never time a readback.

For direct overhead, use the host probe on already sealed frames. Vary
logical IDs, one long input vs single-record inputs, one owner vs alternating
owners and the number of physical draws independently. Keep the two
payload allocations and all checks in both owner cases. Rewalk 100k
packets in four worker arenas separately from worker startup and recording.
The host probe excludes replay, driver and waits. Only paired end-to-end
windows can establish a delivery improvement.

Use [9.6 reproduction](../../../../docs/benchmarks/integrated-9.md#reproducing-the-experiments)
for build variants, external dependencies and collection order. From
the root, `bash benchmarks/vrx/gpu/driven/replay.sh` checks the archived
traces and `python3 -B benchmarks/vrx/gpu/driven/test_strategy.py`
checks parity and malformed samples. The native-only sweep uses a
second Vulkan adapter. Keep driver, enabled feature bits and physical
command limits with every comparison. The compiler's direct packet
stride proof is independent of every visibility and run policy.
