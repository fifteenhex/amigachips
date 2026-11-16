#!/usr/bin/env bash
# mutants-cia8520.sh - put each of the 8520's bugs back and check that
# tb_cia8520 fails.
#
#     tb/mutants-cia8520.sh
#
# WHY THIS EXISTS
#
# A test that has never been seen to fail is not evidence. Two of the
# mutations below are bugs this core actually shipped with for an hour
# (#1 and #2); three more are the behaviours minimig's CIA has, which
# are the ones most likely to creep back in if someone "simplifies" this
# code by comparing it against the reference implementation. The rest
# are single-bit slips in decode and register masking of the kind that
# boot a machine and corrupt one thing.
#
# Each mutation must make the testbench FAIL. A mutation that still
# passes means the suite does not cover that behaviour, and the script
# says so rather than exiting 0 quietly.
#
# Runs in about a minute and needs only verilator.
#
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cp -r rtl "$WORK/rtl-good"

rc=0
n=0

# Apply a python snippet over the text of one RTL file and build+run.
# The snippet asserts on its own match: a replace() that silently
# matched nothing yields a clean unmutated build and a PASS, which reads
# exactly like coverage and is the trap this whole script exists to
# avoid.
mutate() {
    local name="$1" file="$2" snippet="$3"
    n=$((n + 1))

    rm -rf "$WORK/rtl"
    cp -r "$WORK/rtl-good" "$WORK/rtl"

    if ! python3 -I -c "
import sys
p = sys.argv[1]
s = open(p).read()
before = s
$snippet
assert s != before, 'MUTATION MATCHED NOTHING'
open(p, 'w').write(s)
" "$WORK/rtl/$file"; then
        printf '  BROKEN  %-44s mutation did not apply\n' "$name"
        rc=1
        return
    fi

    rm -rf "$WORK/obj"
    if ! verilator --cc --exe --build -j 0 -O2 --x-assign fast --x-initial fast \
            -I"$WORK/rtl/common" -I"$WORK/rtl/cia8520" -Mdir "$WORK/obj" \
            --top-module cia8520 "$WORK/rtl/amigachips.vlt" \
            "$WORK/rtl/common/ac_edge.sv" "$WORK/rtl"/cia8520/*.sv \
            tb/tb_cia8520.cpp > "$WORK/build.log" 2>&1; then
        # A mutation that will not compile has not tested anything.
        printf '  BROKEN  %-44s did not build\n' "$name"
        rc=1
        return
    fi

    if "$WORK/obj/Vcia8520" > "$WORK/run.log" 2>&1; then
        printf '  PASSED  %-44s NOT COVERED\n' "$name"
        rc=1
    else
        printf '  failed  %-44s ok\n' "$name"
    fi
}

echo "mutants-cia8520: each mutation must make the testbench fail"
echo

# ---- bugs this core actually had ---------------------------------------

# 1. The synchroniser left reset holding 0 while CNT, SP and FLAG idle
#    high, so the first tick after release saw an edge the pin never
#    had. One phantom CNT edge put every keyboard byte one bit out.
mutate "ac_edge: reset sync to 0, not to the pin" common/ac_edge.sv '
s = s.replace("""        if (rst)
            sync <= meta2;
        else if (sample_en)""", """        if (rst)
            sync <= 1'"'"'b0;
        else if (sample_en)""")
'

# 2. The serial interrupt was registered, so it pulsed on the clock
#    AFTER the PHI2 tick -- and cia8520_int only samples on the tick, so
#    the interrupt never arrived at all.
mutate "sp: SP interrupt off by one bit" cia8520/cia8520_sp.sv '
s = s.replace("irq = cnt_rise & (bitcnt == 3\x27d7);", "irq = cnt_rise & (bitcnt == 3\x27d6);")
'

# ---- the behaviours minimig has ----------------------------------------

# 3. minimig cia_timera.v: "assign count = eclk;" -- CRA bit 5 ignored,
#    so timer A cannot count CNT edges.
mutate "timer A ignores INMODE (minimig)" cia8520/cia8520_timer.sv '
s = s.replace("count = creg[5] ? cnt_rise : phi2_en;", "count = phi2_en;")
'

# 4. minimig cia_int.v has no delay between source and ICR.
mutate "int: no one-PHI2 source delay (minimig)" cia8520/cia8520_int.sv '
s = s.replace("wire [4:0] arriving = phi2_en ? src_q : 5\x27d0;",
              "wire [4:0] arriving = {src_flag, src_sp, src_alrm, src_tb, src_ta};")
'

# 5. minimig has no PBON: the timers never reach PB6/PB7.
mutate "no PBON timer output on PB6/PB7 (minimig)" cia8520/cia8520.sv '
s = s.replace("""        if (ta_pbon) begin
            pb_out[6] = ta_pb;
            pb_oe[6]  = 1\x27b1;
        end""", "")
'

# 6. minimig has no /PC strobe.
mutate "no /PC handshake strobe (minimig)" cia8520/cia8520.sv '
s = s.replace("assign pc_pull = pc_q;", "assign pc_pull = 1\x27b0;")
'

# ---- 6526 behaviour where the 8520 differs ------------------------------

# 7. Storing CRA bit 7: that is the 6526's TOD predivider select. This
#    die has no predivider and the bit reads back 0.
mutate "CRA bit 7 stored, as on a 6526" cia8520/cia8520_timer.sv '
s = s.replace("creg <= {IS_TIMER_B ? din[7] : 1\x27b0, din[6:5], 1\x27b0, din[3:0]};",
              "creg <= {din[7:5], 1\x27b0, din[3:0]};")
'

# 8. The LOAD strobe must never be stored.
mutate "LOAD strobe stored in the control register" cia8520/cia8520_timer.sv '
s = s.replace("creg <= {IS_TIMER_B ? din[7] : 1\x27b0, din[6:5], 1\x27b0, din[3:0]};",
              "creg <= {IS_TIMER_B ? din[7] : 1\x27b0, din[6:5], din[4], din[3:0]};")
'

# ---- single-bit slips --------------------------------------------------

# 9. Register decode: DDRA aliased onto PRA. Boots a machine, corrupts
#    whatever reads the direction register back.
mutate "decode: DDRA reads as PRA" cia8520/cia8520.sv '
s = s.replace("4\x27h2: dout = ddra_reg;", "4\x27h2: dout = pra_read;")
'

# 10. An ICR read that does not clear leaves /IRQ asserted, which wires
#     straight to the 68000 IPL pins and wedges the machine.
mutate "ICR read does not clear the flags" cia8520/cia8520_int.sv '
s = s.replace("""        else if (rd_icr)
            icr <= arriving;""", """        else if (rd_icr && 1\x27b0)
            icr <= arriving;""")
'

# 11. A port read that ignores DDR returns the pin on bits the chip is
#     driving.
mutate "port read ignores DDR" cia8520/cia8520.sv '
s = s.replace("wire [7:0] pra_read = (pa_oe & pa_out) | (~pa_oe & pa_level);",
              "wire [7:0] pra_read = pa_level;")
'

# 12. The TOD counter must stop while software loads its three bytes, or
#     a carry runs between the writes.
mutate "TOD counter does not halt for a write" cia8520/cia8520_tod.sv '
s = s.replace("""        end else if (!alarm_sel && wr_hi) begin
            running <= 1\x27b0;""", """        end else if (!alarm_sel && wr_hi && 1\x27b0) begin
            running <= 1\x27b0;""")
'

# 13. The TOD read freeze stops a 24-bit read tearing across a carry.
mutate "TOD read freeze removed" cia8520/cia8520_tod.sv '
s = s.replace("assign read_value = (hold && !rd_hi_sel) ? latched : counter;",
              "assign read_value = counter;")
'

# 14. Writes with CRB7 set must go to the alarm, not the counter.
mutate "TOD write ignores the ALARM select" cia8520/cia8520_tod.sv '
s = s.replace("end else if (!alarm_sel && (wr_lo || wr_mid || wr_hi)) begin",
              "end else if ((wr_lo || wr_mid || wr_hi)) begin")
'

# 15. Serial input is MSB first. LSB first still fills SDR after eight
#     edges, with the bits backwards.
mutate "serial input shifts LSB first" cia8520/cia8520_sp.sv '
s = s.replace("""                if (cnt_rise) begin
                    shifter <= {shifter[6:0], sp_in};""", """                if (cnt_rise) begin
                    shifter <= {sp_in, shifter[7:1]};""")
'

# 16. The keystroke acknowledge: entering output mode has to pull SP
#     low, or the keyboard waits for a handshake that never comes.
mutate "SP is not driven in output mode" cia8520/cia8520_sp.sv '
s = s.replace("assign sp_pull = spmode & ~shifter[7];", "assign sp_pull = 1\x27b0;")
'

echo
if [ $rc -eq 0 ]; then
    echo "mutants-cia8520: all $n mutations were caught"
else
    echo "mutants-cia8520: SOME MUTATIONS WERE NOT CAUGHT (see above)"
fi
exit $rc
