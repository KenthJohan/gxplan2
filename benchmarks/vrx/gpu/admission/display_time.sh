#!/usr/bin/env bash
# Record the same coarse observations throughout both display conditions.
set -euo pipefail
o=$1
phase=$2
[[ $phase == time || $phase == boundary ]]
dir=$o/data
test ! -e "$dir/$phase-gpu.csv"
test ! -e "$o/$phase-pmon.log"
# stdbuf can spawn a child. Give each observer its own process group
# so that it cannot keep polling during the next series.
setsid taskset -c 0-3 stdbuf -oL nvidia-smi pmon -i 0 -o DT > "$o/$phase-pmon.log" &
clients=$!
setsid taskset -c 0-3 stdbuf -oL nvidia-smi -i 0 -l 1 --format=csv,nounits \
    --query-gpu=timestamp,name,driver_version,display_active,utilization.gpu,clocks.gr,temperature.gpu \
    > "$dir/$phase-gpu.csv" &
device=$!
stop_observers() {
    kill -TERM -- "-$clients" "-$device"
    for pid in "$clients" "$device"; do
        wait "$pid" || test $? = 143
        for attempt in {1..50}; do
            kill -0 -- "-$pid" 2>/dev/null || break
            sleep 0.1
        done
        if kill -0 -- "-$pid" 2>/dev/null; then
            echo "GPU observer group $pid still running" >&2
            return 1
        fi
    done
}
trap stop_observers EXIT
sleep 2
taskset -c 4-7 python3 -B benchmarks/vrx/gpu/admission/display.py "$phase" "$o/pinned" "$dir"
sleep 2
trap - EXIT
stop_observers
# Keep each per-client measurement, including unavailable fields. Omit
# unrelated process names and use local IDs in place of system PIDs.
awk '
BEGIN { print "date,time,gpu,client,type,sm,mem,enc,dec,jpg,ofa,role" }
/^#/ { next }
{
    if (NF < 12) exit 1
    if (!($4 in ids)) ids[$4] = ++count
    role = ($12 == "probe" || $12 == "Xwayland" || $12 == "gnome-shell") ? $12 : "other"
    printf "%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s\n", $1,$2,$3,ids[$4],$5,$6,$7,$8,$9,$10,$11,role
}' "$o/$phase-pmon.log" > "$dir/$phase-clients.csv"
grep -q ',probe$' "$dir/$phase-clients.csv"
grep -q 'RTX 5080' "$dir/$phase-gpu.csv"
