# mutate-lib.sh - the shared runner for the per-chip mutation scripts.
#
# Sourced, not executed. A chip's script sets the four variables below
# and then calls `mutate` once per bug it wants put back.
#
#     MUT_TOP     top module name, e.g. cia8520
#     MUT_TB      testbench source, e.g. tb/tb_cia8520.cpp
#     MUT_SRC     RTL files, relative to rtl/, space separated
#     MUT_INC     -I flags for verilator, relative to the work copy
#     MUT_GFLAGS  optional: parameter overrides for the top (-GNAME=V),
#                 for a block that is a parameterisation of another
#
# WHY A MUTATION RUNNER EXISTS AT ALL
#
# A test that has never been seen to fail is not evidence. `make check`
# printing a screen of `ok` says only that the testbench ran. So each
# chip keeps a list of bugs -- ones it actually had, ones the reference
# implementations have, and plausible single-bit slips -- and every one
# of them must make the testbench FAIL.
#
# The two traps this guards against, both of which look exactly like
# coverage:
#
#   * a mutation whose replace() matched nothing. The build is then
#     unmutated and passes. Every snippet asserts on its own match.
#   * a mutation that does not compile. It has tested nothing, so it is
#     reported as BROKEN rather than counted as caught.
#
# SPDX-License-Identifier: GPL-2.0-only

MUT_RC=0
MUT_N=0
MUT_WORK=""

mut_init() {
    MUT_WORK=$(mktemp -d)
    cp -r rtl "$MUT_WORK/rtl-good"
    echo "mutants-$MUT_TOP: each mutation must make the testbench fail"
    echo
}

mut_cleanup() { [ -n "$MUT_WORK" ] && rm -rf "$MUT_WORK"; }

# mutate <name> <file-under-rtl> <python snippet over the string `s`> \
#        [<file> <snippet> ...]
#
# More than one file/snippet pair is allowed, and it is not a
# convenience: some statements are made TWICE in different modules --
# belt and braces, deliberately -- and a mutation that removes one of
# them cannot fail. Such a mutation would be reported as uncovered
# whatever the testbench did, so it has to remove both at once, and
# then the pair of files is the honest shape of it.
mutate() {
    local name="$1"
    shift
    MUT_N=$((MUT_N + 1))

    rm -rf "$MUT_WORK/rtl"
    cp -r "$MUT_WORK/rtl-good" "$MUT_WORK/rtl"

    while [ $# -ge 2 ]; do
        local file="$1" snippet="$2"
        shift 2
        # -I so a planted module in the work directory cannot be
        # imported by the interpreter.
        if ! python3 -I -c "
import sys
p = sys.argv[1]
s = open(p).read()
before = s
$snippet
assert s != before, 'MUTATION MATCHED NOTHING'
open(p, 'w').write(s)
" "$MUT_WORK/rtl/$file"; then
            printf '  BROKEN  %-46s mutation did not apply\n' "$name"
            MUT_RC=1
            return
        fi
    done

    local srcs=""
    for f in $MUT_SRC; do srcs="$srcs $MUT_WORK/rtl/$f"; done
    local incs=""
    for i in $MUT_INC; do incs="$incs -I$MUT_WORK/rtl/$i"; done

    rm -rf "$MUT_WORK/obj"
    if ! verilator --cc --exe --build -j 0 -O2 --x-assign fast --x-initial fast \
            $incs -Mdir "$MUT_WORK/obj" --top-module "$MUT_TOP" ${MUT_GFLAGS:-} \
            "$MUT_WORK/rtl/amigachips.vlt" $srcs "$MUT_TB" \
            > "$MUT_WORK/build.log" 2>&1; then
        printf '  BROKEN  %-46s did not build\n' "$name"
        MUT_RC=1
        return
    fi

    if "$MUT_WORK/obj/V$MUT_TOP" > "$MUT_WORK/run.log" 2>&1; then
        printf '  PASSED  %-46s NOT COVERED\n' "$name"
        MUT_RC=1
    else
        printf '  failed  %-46s ok\n' "$name"
    fi
}

mut_summary() {
    echo
    if [ $MUT_RC -eq 0 ]; then
        echo "mutants-$MUT_TOP: all $MUT_N mutations were caught"
    else
        echo "mutants-$MUT_TOP: SOME MUTATIONS WERE NOT CAUGHT (see above)"
    fi
    return $MUT_RC
}
