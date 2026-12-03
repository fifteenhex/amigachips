#!/usr/bin/env bash
# mutants-cia8520.sh - put each of the 8520's bugs back and check that
# tb_cia8520 fails.
#
#     tb/mutants-cia8520.sh
#
# Two of these are bugs this core actually shipped with for an hour (#1
# and #2); four are the behaviours minimig's CIA has, which are the ones
# most likely to creep back in if someone "simplifies" this code by
# comparing it against the reference implementation; two are 6526
# behaviours the 8520 die does not have. The rest are single-bit slips
# in decode, masking and handshaking of the kind that boot a machine and
# corrupt one thing.
#
# See tb/mutate-lib.sh for why this exists at all.
#
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh

MUT_TOP=cia8520
MUT_TB=tb/tb_cia8520.cpp
MUT_SRC="common/ac_edge.sv cia8520/cia8520.sv cia8520/cia8520_timer.sv \
         cia8520/cia8520_tod.sv cia8520/cia8520_sp.sv cia8520/cia8520_int.sv"
MUT_INC="common cia8520"

trap mut_cleanup EXIT
mut_init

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
s = s.replace("wire [7:0] pra_read = (pa_oe & pa_out) | (~pa_oe & pa_now);",
              "wire [7:0] pra_read = pa_now;")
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
s = s.replace("assign sp_pull = spmode & (tx_active ? ~shifter[7] : 1\x27b1);", "assign sp_pull = 1\x27b0;")
'

mutate "the acknowledge drives SP from the shift register" cia8520/cia8520_sp.sv '
s = s.replace("assign sp_pull = spmode & (tx_active ? ~shifter[7] : 1\x27b1);", "assign sp_pull = spmode & ~shifter[7];")
'

mutate "CNT idles low in output mode" cia8520/cia8520_sp.sv '
s = s.replace("assign cnt_out = tx_active ? sclk : 1\x27b1;", "assign cnt_out = sclk;")
'

mutate "a port read returns the pin as of the last PHI2 tick" common/ac_edge.sv '
s = s.replace("    assign now   = meta2;", "    assign now   = sync;")
'

mut_summary
