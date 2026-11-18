#!/usr/bin/env bash
# mutants-akiko_io.sh - the CD32's joypad buttons, keyboard and
# indicators.
#
# Three of these are the point of the block: reading back the drive
# instead of the pin, coming out of reset unmuted, and losing an
# interrupt that arrives as the clear is written.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=akiko_io
MUT_TB=tb/tb_akiko_io.cpp
MUT_SRC="akiko/akiko_io.sv"
MUT_INC="akiko"
trap mut_cleanup EXIT
mut_init

mutate "the keyboard lines are read back as the DRIVE" akiko/akiko_io.sv '
s = s.replace("            IO_STATUS:  dout = {12'"'"'h000, kb_dat_in, kb_clk_in,",
              "            IO_STATUS:  dout = {12'"'"'h000, ~kdat_drive, ~kclk_drive,")
'

mutate "the fire buttons are inverted" akiko/akiko_io.sv '
s = s.replace("                                fire1_n, fire0_n};",
              "                                ~fire1_n, ~fire0_n};")
'

mutate "the two fire buttons swap" akiko/akiko_io.sv '
s = s.replace("                                fire1_n, fire0_n};",
              "                                fire0_n, fire1_n};")
'

mutate "the audio comes out of reset UNMUTED" akiko/akiko_io.sv '
s = s.replace("            mute_q     <= 1'"'"'b1;", "            mute_q     <= 1'"'"'b0;")
'

mutate "the light comes out of reset ON" akiko/akiko_io.sv '
s = s.replace("            led_q      <= 1'"'"'b0;", "            led_q      <= 1'"'"'b1;")
'

mutate "the LED pin is not inverted" akiko/akiko_io.sv '
s = s.replace("    assign led_n  = ~led_q;", "    assign led_n  = led_q;")
'

mutate "the MUTE pin is not inverted" akiko/akiko_io.sv '
s = s.replace("    assign mute_n = ~mute_q;", "    assign mute_n = mute_q;")
'

mutate "the LED and MUTE bits swap" akiko/akiko_io.sv '
s = s.replace("""                led_q      <= din[0];
                mute_q     <= din[1];""",
"""                led_q      <= din[1];
                mute_q     <= din[0];""")
'

mutate "the keyboard drive bits swap" akiko/akiko_io.sv '
s = s.replace("""                kdat_drive <= din[2];
                kclk_drive <= din[3];""",
"""                kdat_drive <= din[3];
                kclk_drive <= din[2];""")
'

mutate "the keyboard lines are driven high as well as low" akiko/akiko_io.sv '
s = s.replace("""    assign kb_dat_pull = kdat_drive;
    assign kb_clk_pull = kclk_drive;""",
"""    assign kb_dat_pull = ~kdat_drive;
    assign kb_clk_pull = ~kclk_drive;""")
'

mutate "an interrupt asserts without being enabled" akiko/akiko_io.sv '
s = s.replace("    wire [2:0] active = pend & ena;", "    wire [2:0] active = pend;")
'

mutate "an interrupt asserts on the enable alone" akiko/akiko_io.sv '
s = s.replace("    wire [2:0] active = pend & ena;", "    wire [2:0] active = ena;")
'

mutate "the three interrupt lines are crossed" akiko/akiko_io.sv '
s = s.replace("""    assign int2_pull = active[0];
    assign int3_pull = active[1];
    assign int6_pull = active[2];""",
"""    assign int2_pull = active[2];
    assign int3_pull = active[0];
    assign int6_pull = active[1];""")
'

mutate "one interrupt asserts all three lines" akiko/akiko_io.sv '
s = s.replace("""    assign int2_pull = active[0];
    assign int3_pull = active[1];
    assign int6_pull = active[2];""",
"""    assign int2_pull = |active;
    assign int3_pull = |active;
    assign int6_pull = |active;""")
'

mutate "a request arriving with the clear is LOST" akiko/akiko_io.sv '
s = s.replace("            pend <= (pend & ~(wr_req ? din[2:0] : 3'"'"'b000)) | int_set;",
              "            pend <= (pend | int_set) & ~(wr_req ? din[2:0] : 3'"'"'b000);")
'

mutate "writing /INTREQ sets rather than clears" akiko/akiko_io.sv '
s = s.replace("            pend <= (pend & ~(wr_req ? din[2:0] : 3'"'"'b000)) | int_set;",
              "            pend <= pend | (wr_req ? din[2:0] : 3'"'"'b000) | int_set;")
'

mutate "a request is never recorded" akiko/akiko_io.sv '
s = s.replace("            pend <= (pend & ~(wr_req ? din[2:0] : 3'"'"'b000)) | int_set;",
              "            pend <= (pend & ~(wr_req ? din[2:0] : 3'"'"'b000));")
'

mutate "the chip answers on writes too" akiko/akiko_io.sv '
s = s.replace("    assign dout_oe = hit & ~we;", "    assign dout_oe = hit;")
'

mutate "the chip answers for every address in the window" akiko/akiko_io.sv '
s = s.replace("    assign dout_oe = hit & ~we;", "    assign dout_oe = sel & ~we;")
'

mutate "the chip answers only when the value is non-zero" akiko/akiko_io.sv '
s = s.replace("    assign dout_oe = hit & ~we;", "    assign dout_oe = hit & ~we & (dout != 16'"'"'h0000);")
'

mutate "the select is ignored on writes" akiko/akiko_io.sv '
s = s.replace("    wire wr_ctrl  = sel & we & (addr == IO_CONTROL);",
              "    wire wr_ctrl  = we & (addr == IO_CONTROL);")
'

mut_summary
