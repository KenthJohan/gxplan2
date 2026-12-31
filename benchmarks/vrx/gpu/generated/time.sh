#!/usr/bin/env bash
# Collect once, after costs.sh audit. Preserve failures and incomplete runs.
set -euo pipefail
src=benchmarks/vrx/gpu/generated
out=$1
data=$out/data
checks=$data/checks
unset DISPLAY WAYLAND_DISPLAY VK_INSTANCE_LAYERS VK_LAYER_VALIDATE_SYNC

# Require the validated executable and both complete audits, including
# successful control replay. Reserve this collection before the first run.
test ! -s "$checks/validation.log"
grep -qx 'replay 0' "$checks/status.txt"
awk '$2 != 0 {exit 1}' "$checks/status.txt" "$checks/control-status.txt"
sha256sum --check "$checks/inputs.sha256"
(cd "$out" && sha256sum --check data/checks/binary.sha256)
python3 -B "$src/costs.py" "$data"
python3 -B -m unittest discover -s "$src" -v
mkdir "$out/timing"
sha256sum "$src"/{time.sh,results.py,test_costs.py} > "$checks/timing.sha256"

desktop() {
    date -Is
    ls -l /dev/dri/by-path/
    for port in /sys/class/drm/card?-*/enabled; do
        echo "$port $(cat "$port") $(readlink -f "$(dirname "$port")/device")"
    done
    nvidia-smi --query-gpu=pci.bus_id,name,driver_version,display_active,utilization.gpu --format=csv
}

# One-second observations. Keep unrelated names and system PIDs out of the archive.
observe() {
    echo 'time,busy_pct,cost,other' > "$checks/radeon.csv"
    while [[ ! -e "$out/timing/done" ]]; do
        local busy ids pid other=0 cost=0
        busy=$(cat /sys/class/drm/card1/device/gpu_busy_percent)
        ids=$(fuser /dev/dri/by-path/pci-0000:11:00.0-{card,render} 2>/dev/null | tr ' ' '\n' | sort -u)
        for pid in $ids; do
            if grep -qx cost "/proc/$pid/comm" 2>/dev/null; then
                cost=$((cost+1))
            else
                other=$((other+1))
            fi
        done
        echo "$(date -Is),$busy,$cost,$other" >> "$checks/radeon.csv"
        sleep 1
    done
}

desktop > "$checks/desktop.log"
test "$(cat /sys/class/drm/card1/device/vendor)" = 0x1002
setsid taskset -c 0-3 stdbuf -oL nvidia-smi pmon -i 0 -o DT > "$out/timing/pmon.log" &
clients=$!
setsid taskset -c 0-3 stdbuf -oL nvidia-smi -i 0 -l 1 --format=csv,nounits \
    --query-gpu=timestamp,name,driver_version,display_active,utilization.gpu,clocks.gr,temperature.gpu \
    > "$checks/nvidia.csv" &
gpu=$!
observe &
radeon=$!
stop() {
    touch "$out/timing/done"
    for pid in "$clients" "$gpu"; do
        kill -TERM -- "-$pid"
        wait "$pid" || test $? = 143
    done
    wait "$radeon"
    awk '
    BEGIN {print "date,time,gpu,client,type,sm,mem,enc,dec,jpg,ofa,role"}
    /^#/ {next}
    {
        if (NF < 12) exit 1
        if (!($4 in ids)) ids[$4] = ++count
        role = ($12 == "cost" || $12 == "Xwayland" || $12 == "gnome-shell") ? $12 : "other"
        printf "%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s\n",$1,$2,$3,ids[$4],$5,$6,$7,$8,$9,$10,$11,role
    }' "$out/timing/pmon.log" > "$checks/clients.csv"
}

trap stop EXIT
sleep 2
kill -0 "$gpu" "$clients" "$radeon"
test -s "$checks/nvidia.csv"
test -s "$checks/radeon.csv"
test -s "$out/timing/pmon.log"
for icd in nvidia radeon; do
    export VK_DRIVER_FILES="/usr/share/vulkan/icd.d/${icd}_icd.json"
    echo "$(date -Ins) $icd start $VK_DRIVER_FILES taskset -c 4-7" >> "$checks/desktop.log"
    status=0
    taskset -c 4-7 "$out/cost" time "$out/timing/$icd.csv" > "$data/$icd-time.log" 2>> "$checks/timing-stderr.log" || status=$?
    echo "$icd-time $status" >> "$checks/status.txt"
    echo "$(date -Ins) $icd stop $status" >> "$checks/desktop.log"
    test "$status" = 0
done
sleep 1
trap - EXIT
stop
desktop >> "$checks/desktop.log"
for icd in nvidia radeon; do
    gzip -n -9 -c "$out/timing/$icd.csv" > "$data/$icd.csv.gz"
    gzip -dc "$data/$icd.csv.gz" | cmp "$out/timing/$icd.csv" -
    (cd "$out/timing" && sha256sum "$icd.csv") >> "$checks/frames.sha256"
    echo "$icd-restore-csv 0" >> "$checks/status.txt"
done
test ! -s "$checks/timing-stderr.log"
python3 -B "$src/results.py" "$data"
