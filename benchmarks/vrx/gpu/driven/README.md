# GPU-driven controls

These are application experiments. Temporal selection is off. See the
[renderer contract](../../../../vendor/vrx/README.md#compute-generated-indexed-draws)
and [reference cases](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/runs.md#workloads-and-attribution).
Keep generation, grouping and count consumption independent. Strategy 9
uses the CPU instanced list on a plan with the same two ordered render
groups and full uploads as strategy 1. A view with no draws still clears
or loads its target. The original four visibility strategies stay available.

The [strategy comparison](../strategy/README.md) also uses that plan for
packed geometry. Prefix the visibility arguments with
`--series SAMPLES HIERARCHICAL` to choose a window length and scan.
For table update audits, append the total frame count after the edit
rate to inspect longer traces. On VRX, slot fence waits are a subset
of raw `record`. The direct Vulkan reference leaves the VRX `slot` and
`wait` fields unused. The table probe reports preparation before its raw `wall`.
The comparison accounts for both when reporting phases and latency.
Use the historical revisions for the original clocks and executables.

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

Use [9.6 reproduction](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#reproducing-the-experiments)
for the historical build variants and collection order. Run
`python3 -B benchmarks/vrx/gpu/driven/test_strategy.py` to check
parity and malformed samples. The [archive](../../../../docs/benchmarks.md#restore-the-archive)
includes the original full 9.6 replay. The native-only sweep uses a
second Vulkan adapter. Keep driver, enabled feature bits and physical
command limits with every comparison. The compiler's direct packet
stride proof is independent of every visibility and run policy.
