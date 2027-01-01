# Both runs already passed the oracle, command bounds and accounting.
# Only nine optimized reports (and their native calls) may differ.
NR == FNR {
    original[FNR] = $0
    lines = FNR
    next
}
function require(ok) {
    if (!ok) {
        print "Unexpected exchange result at line", FNR > "/dev/stderr"
        print original[FNR] > "/dev/stderr"
        print $0 > "/dev/stderr"
        failed = 1
        exit 1
    }
}
{
    was = original[FNR]
    if ($1 == "unordered" && $4 == "optimized") {
        require(!seen[$2,$3]++)
        require(sub(/batches=3 minimum=2 cuts=0x3 order=123 draws=3 draw_limit=3 binds=1\/1\/6 /,
                    "batches=2 minimum=2 cuts=0x1 order=213 draws=2 draw_limit=2 binds=1/1/5 ", was))
        require(sub(/ known unordered A B A excess_over_minimum=1$/, "", was))
        require(match(was, / T2=[0-9]+B$/))
        before = substr(was, RSTART + 4) + 0
        prefix = substr(was, 1, RSTART - 1)
        require(match($0, / T2=[0-9]+B$/) && substr($0, 1, RSTART - 1) == prefix)
        after = substr($0, RSTART + 4) + 0
        require(after < before)
        if ($3 == "contiguous") print $2, "unordered T2 bytes", before, "->", after
        ++wins
        native = FNR + 1
    } else if ($1 == "Vulkan" && FNR == native) {
        require(was == "  Vulkan draws=3 pipeline=1 vertex=3 index=1 descriptors=4")
        require($0 == "  Vulkan draws=2 pipeline=1 vertex=2 index=1 descriptors=3")
        ++calls
    } else {
        if ($2 == "legal" && $3 == "streams")
            require(sub(/\(9 known unordered/, "(0 known unordered", was))
        require(was == $0)
    }
}
END {
    if (failed) exit 1
    require(lines == FNR && wins == 9 && calls == (vulkan ? 9 : 0))
    print "Work exchange: 9 unordered 123 -> 213, draws 3 -> 2, T2 binds 1/1/6 -> 1/1/5"
    if (vulkan) print "Vulkan vertex binds 3 -> 2, descriptor binds 4 -> 3"
    print "All other streams, rejections and faults matched production"
}
