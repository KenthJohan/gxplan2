#!/usr/bin/env bash
# Two-phase run on the 10.1 hardware profiles. Never append more pairs.
set -euo pipefail
src=benchmarks/vrx/gpu/generated
out=$2
data=$out/data
checks=$data/checks
original=docs/data/vrx-10
unset DISPLAY WAYLAND_DISPLAY VK_INSTANCE_LAYERS

record() {
    local label=$1 status=0
    shift
    "$@" || status=$?
    echo "$label $status" >> "$checks/status.txt"
    return "$status"
}

audit() {
    mkdir "$out"
    mkdir "$data" "$checks"
    record controls bash "$src/capture.sh" "$out/controls" --verify > "$checks/controls.log" 2>&1
    cp "$out"/controls/data/checks/{build.log,inputs.sha256,devices.log,validation.log} "$checks"
    cp "$out/controls/data/checks/status.txt" "$checks/control-status.txt"
    record build cc -std=c11 -O2 -Wall -Wextra -Werror -I"$out/controls/build" "$src/cost.c" -lvulkan -o "$out/cost" >> "$checks/build.log" 2>&1
    (cd "$out" && sha256sum cost) > "$checks/binary.sha256"
    for icd in nvidia radeon; do
        for scope in state execution; do
            folder=$scope
            if [[ $scope == state ]]; then folder=data; fi
            for ext in log bin.xz; do
                record "$icd-$scope-$ext" cmp "$original/$scope/$icd.$ext" "$out/controls/$folder/$icd.$ext"
            done
        done
        export VK_DRIVER_FILES="/usr/share/vulkan/icd.d/${icd}_icd.json"
        VK_LAYER_VALIDATE_SYNC=1 record "$icd-audit" "$out/cost" audit "$out/$icd.bin" > "$data/$icd-audit.log" 2>> "$checks/validation.log"
        record "$icd-compress" xz -T1 -3 -c "$out/$icd.bin" > "$data/$icd.bin.xz"
        xz -dc "$data/$icd.bin.xz" | record "$icd-restore" cmp "$out/$icd.bin" -
        (cd "$out" && sha256sum "$icd.bin") >> "$checks/devices.log"
    done
    record validation test ! -s "$checks/validation.log"
    record replay python3 -B "$src/costs.py" "$data" > "$checks/replay.log" 2>&1
    cat "$checks/replay.log"
}

case $1 in
    audit) audit ;;
    *) exit 2 ;;
esac
