# Each link already passed the oracle, command bounds and accounting.
# Compare actual orders, cuts, draw counts and independent bind counts.
function control(name, min, mask, order, v, new_mask, new_order, new_v) {
    minimum[name] = min
    vertices[name] = v
    after[name] = new_v
    original_order[name] = report(min, min + 1, mask, order, v)
    winner[name] = report(min, min, new_mask, new_order, new_v)
}
BEGIN {
    group = kind == "select"
    control("unordered",      2, "3", "123",  3, group ? "2" : "1", group ? "132" : "213", 2)
    control("unordered-abca", 3, "7", "1234", 4, "6", "1423", 3)
    control("free-split",     3, "d", "123",  3, "6", "213",  2)
    control("free-cut",       3, "7", "1234", 4, "3", "1324", 2)
}
NR == FNR {
    original[FNR] = $0
    lines = FNR
    next
}
function require(ok) {
    if (!ok) {
        print "Unexpected", kind, "result at line", FNR > "/dev/stderr"
        print original[FNR] > "/dev/stderr"
        print $0 > "/dev/stderr"
        failed = 1
        exit 1
    }
}
function report(min, draws, cuts, order, v) {
    return "batches=" draws " minimum=" min " cuts=0x" cuts " order=" order \
           " draws=" draws " draw_limit=" draws " binds=1/1/" (v + 3) " "
}
function calls(draws, v) {
    return "  Vulkan draws=" draws " pipeline=1 vertex=" v " index=1 descriptors=" (draws + 1)
}
{
    was = original[FNR]
    if ($4 == "optimized" && ($1 in minimum)) {
        name = $1
        require(!seen[name,$2,$3]++)
        ++cases[name]
        win = name != "unordered-abca" || group
        require(index(was, original_order[name]) && was ~ / known unordered repeat excess_over_minimum=1$/)
        native = FNR + 1
        if (!win) {
            require(was == $0)
            next
        }
        require(sub(original_order[name], winner[name], was))
        sub(/ known unordered repeat excess_over_minimum=1$/, "", was)
        require(match(was, / T2=[0-9]+B$/))
        bytes = substr(was, RSTART + 4) + 0
        prefix = substr(was, 1, RSTART - 1)
        require(match($0, / T2=[0-9]+B$/) && substr($0, 1, RSTART - 1) == prefix)
        smaller = substr($0, RSTART + 4) + 0
        require(smaller < bytes)
        if ($3 == "contiguous") print kind, name, $2, winner[name] "T2 bytes", bytes, "->", smaller
        ++wins
        binds += vertices[name] - after[name]
    } else if ($1 == "Vulkan" && FNR == native) {
        require(was == calls(minimum[name] + 1, vertices[name]))
        require($0 == (win ? calls(minimum[name], after[name]) : was))
        ++recordings
    } else {
        if ($2 == "legal" && $3 == "streams")
            require(sub(/\(36 known unordered/, group ? "(0 known unordered" : "(9 known unordered", was))
        require(was == $0)
    }
}
END {
    if (failed) exit 1
    for (name in minimum) require(cases[name] == 9)
    require(lines == FNR && wins == (group ? 36 : 27) && recordings == (vulkan ? 36 : 0))
    print kind, "saved", wins, "draws and", binds, "T2 buffer binds"
    if (vulkan) print "Vulkan saved", binds, "vertex binds and", wins, "descriptor binds"
    print "All other streams, rejections and faults matched production"
}
