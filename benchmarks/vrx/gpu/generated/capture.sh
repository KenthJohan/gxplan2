#!/usr/bin/env bash
# Reproduce the two physical profiles and compare the shared setup to 10.1.
set -euo pipefail
out=$1
src=benchmarks/vrx/gpu/generated
support=docs/data/vrx-10/support
data=$out/data
checks=$data/checks
case ${2-} in
    '') build=execute ;;
    --verify) build=verify ;;
    *) echo "Usage: capture.sh <fresh directory> [--verify]" >&2; exit 2 ;;
esac
mkdir "$out"
mkdir "$data" "$checks"

record() {
    local label=$1 status=0
    shift
    "$@" || status=$?
    echo "$label $status" >> "$checks/status.txt"
    return "$status"
}

{
    date -Is
    git branch --show-current
    git rev-parse HEAD cc82332
    bash benchmarks/tools/check-specialization.sh --compiler
    git diff --exit-code cc82332 -- vendor/vrx/tests/{runs.comp,visibility.vert,ids.frag}
    echo "Renderer and Work implementations and original run shaders match cc82332"
    uname -srm
    grep -m1 'model name' /proc/cpuinfo
    cc --version
    glslc --version
    spirv-val --version
    python3 --version
    pkg-config --modversion vulkan
    grep api_version /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json
    sha256sum "$src"/*.{c,h,sh,comp,vert,frag,py} vendor/vrx/tests/{runs.comp,visibility.vert,ids.frag} > "$checks/inputs.sha256"
    record support-build bash -x "$src/build.sh" "$out/support"
    record "${build}-build" bash -x "$src/$build.sh" "$out/build"
    (cd "$out" && sha256sum support/support build/execute build/*.spv)
    if [[ $build == verify ]]; then
        mkdir "$out/execution"
        (cd "$out" && sha256sum build/verify)
    fi
} > "$checks/build.log" 2>&1

unset DISPLAY WAYLAND_DISPLAY
export VK_LAYER_VALIDATE_SYNC=1
for icd in nvidia radeon lvp; do
    export VK_DRIVER_FILES="/usr/share/vulkan/icd.d/${icd}_icd.json"
    echo "$VK_DRIVER_FILES VK_LAYER_VALIDATE_SYNC=$VK_LAYER_VALIDATE_SYNC"
    record "support-$icd" "$out/support/support" > "$out/$icd-support.log" 2>> "$checks/validation.log"
    record "match-$icd" cmp "$support/$icd.log" "$out/$icd-support.log"
    if [[ $icd != lvp ]]; then
        record "execute-$icd" "$out/build/execute" "$out/$icd.bin" > "$data/$icd.log" 2>> "$checks/validation.log"
        record "compress-$icd" xz -T1 -3 -c "$out/$icd.bin" > "$data/$icd.bin.xz"
        xz -dc "$data/$icd.bin.xz" | record "restore-$icd" cmp "$out/$icd.bin" -
        (cd "$out" && sha256sum "$icd.bin")
        if [[ $build == verify ]]; then
            record "verify-$icd" "$out/build/verify" "$out/$icd-execution.bin" > "$out/execution/$icd.log" 2>> "$checks/validation.log"
            record "compress-execution-$icd" xz -T1 -3 -c "$out/$icd-execution.bin" > "$out/execution/$icd.bin.xz"
            xz -dc "$out/execution/$icd.bin.xz" | record "restore-execution-$icd" cmp "$out/$icd-execution.bin" -
            (cd "$out" && sha256sum "$icd-execution.bin")
        fi
    fi
done > "$checks/devices.log" 2>&1
record validation test ! -s "$checks/validation.log"
record profile python3 -B "$src/check.py" "$support" > "$checks/replay.log" 2>&1
record replay python3 -B "$src/replay.py" "$data" >> "$checks/replay.log" 2>&1
if [[ $build == verify ]]; then
    record audit python3 -B "$src/audit.py" "$out/execution" >> "$checks/replay.log" 2>&1
fi
cat "$checks/replay.log"
