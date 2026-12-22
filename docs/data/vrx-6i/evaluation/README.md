# 6I independent evaluation data

The [report](../../../benchmarks/external.md#independent-evaluation) records the hardware, timing boundaries and results for `b2c1d33` on 2026-12-18. Use the [pinned dependencies and release build](../../../../benchmarks/external/README.md#reproduction) from that revision. Run from the repository root with a fresh output directory.

## Full repeat

[Raw samples](samples.log.gz) and [summary](summary.csv) use the original 74-case format. The [CPU baseline](baseline.csv) uses the separate SDL doubles harness.

```sh
data=docs/data/vrx-6i/evaluation
python3 -B benchmarks/external/samples.py "$data" | cmp - "$data/summary.csv"
work=$(mktemp -d)
bash benchmarks/run.sh > "$work/baseline.csv"
bash benchmarks/external/run.sh "$work/repeat"
```

## Additional probes

The [probe archive](probes.tar.gz) contains 59 individual process logs and three independent diffs. The [probe table](probes.csv) uses each log's filename without the directory or extension as its case key. Pair CPU and GPU rows by frame number. Take medians over frames 6–106. For timed cases, divide 101 billion by the sum of those frames' GPU end intervals in ns and round to the nearest FPS. Exclude binding audits and extra readbacks from timing comparisons.

Use separate temporary source trees for each variant. Export absolute `BGFX_DIR` and `FLECS_DIR` paths as in the pinned instructions. This example builds the original and material-ordered versions and runs one direct SDL pair.

```sh
work=$(mktemp -d)
tar -xzf docs/data/vrx-6i/evaluation/probes.tar.gz -C "$work"
for variant in build ordered; do
    mkdir "$work/$variant"
    git archive b2c1d33 benchmarks support vendor/vrx | tar -xf - -C "$work/$variant"
    (
        cd "$work/$variant"
        if [ "$variant" = ordered ]; then git apply "$work/order.diff"; fi
        bash benchmarks/external/build.sh "$work/$variant/out"
    )
done
run_renderer_probe() {
    out="$work/$1/out"
    shift
    VK_ADD_LAYER_PATH="$out" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing "$out/compare" "$@"
}
run_renderer_probe build 0 3 0 "$work/ref" 1 > "$work/ref3.log"
run_renderer_probe build 1 3 1 "$work/ref" 0 > "$work/mesh.log"
run_renderer_probe ordered 1 3 1 "$work/ref" 0 > "$work/material.log"
```

Arguments after the variant are API, scene, mode, reference prefix and reference-write flag. Use the [runner's indices](../../../../benchmarks/external/samples.py#L8-L12). Generate a strict VRX reference for each scene and readback schedule. Each process compares full images while running and logs CRCs. The archive omits temporary image files.

| Log stem | Configuration |
|---|---|
| `probe/ref1`, `probe/ref3` | Matched VRX references for unique meshes and asteroids |
| `probe/order-R-A-build`, `probe/order-R-A-ordered` | Resident asteroids, four repeats R for direct SDL (A=1) and bgfx (A=2). Run mesh order first when R+A is even. The probe in `order.diff` requires all 1,000 mesh bins to be populated. |
| `wrap/test-M-A` | Apply `wrap.diff` to all asteroid paths including the strict reference. Check frames 49, 50, 99, 100, 150 and 199. Use modes M=0,1 for all APIs and M=2,3 for VRX only. |
| `probe/draw-R-A-build`, `probe/draw-R-A-nodraw` | Matched unique meshes, all APIs. Run the original then `draw.diff` and reverse on repeat two. With the draw hook disabled, zero native draw and instance counts indicate unavailable counters. |
| `auditA/matched-S-A` | Matched scene S and API A with `-DVRX_BENCH_AUDIT` added only to the Vulkan layer build |
| `probe/bind-A-auditA`, `probe/bind-A-auditB` | Same layer audit on resident asteroids with the original and material-ordered producers. `vk_sets` counts descriptor sets bound. |
