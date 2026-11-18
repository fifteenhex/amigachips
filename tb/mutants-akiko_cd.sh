#!/usr/bin/env bash
# mutants-akiko_cd.sh - the CD32's link to its drive.
#
# Bit order, clock edge and bit count, which are the three ways a
# serial link goes wrong -- and they are only catchable because the
# testbench plays the other end of the wire rather than watching the
# shift register. Then SCOR, whose whole observable effect is that a
# partial subcode group is discarded.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=akiko_cd
MUT_TB=tb/tb_akiko_cd.cpp
MUT_SRC="akiko/akiko_cd.sv common/ac_edge.sv"
MUT_INC="akiko common"
trap mut_cleanup EXIT
mut_init

mutate "the command byte shifts out LSB first" akiko/akiko_cd.sv '
s = s.replace("    assign if_data_out = shift[BITS-1];", "    assign if_data_out = shift[0];")
s = s.replace("                    shift  <= dir_q ? {shift[BITS-2:0], 1'"'"'b0} : shift;",
              "                    shift  <= dir_q ? {1'"'"'b0, shift[BITS-1:1]} : shift;")
'

mutate "the command byte shifts on the RISING edge" akiko/akiko_cd.sv '
s = s.replace("                if (clk_q) begin", "                if (!clk_q) begin")
s = s.replace("                end else begin\n                    // The RISING edge",
              "                end else begin\n                    // The other edge")
'

mutate "a received byte is sampled on the falling edge" akiko/akiko_cd.sv '
s = s.replace("                    if (!dir_q) shift <= {shift[BITS-2:0], if_data_in};", "")
s = s.replace("                    shift  <= dir_q ? {shift[BITS-2:0], 1'"'"'b0} : shift;",
              "                    shift  <= {shift[BITS-2:0], dir_q ? 1'"'"'b0 : if_data_in};")
'

mutate "a received byte comes in LSB first" akiko/akiko_cd.sv '
s = s.replace("                    if (!dir_q) shift <= {shift[BITS-2:0], if_data_in};",
              "                    if (!dir_q) shift <= {if_data_in, shift[BITS-1:1]};")
'

mutate "the transfer is seven bits" akiko/akiko_cd.sv '
s = s.replace("                    if (bitcnt == ($clog2(BITS)+1)'"'"'(BITS - 1)) begin",
              "                    if (bitcnt == ($clog2(BITS)+1)'"'"'(BITS - 2)) begin")
'

mutate "the transfer is nine bits" akiko/akiko_cd.sv '
s = s.replace("                    if (bitcnt == ($clog2(BITS)+1)'"'"'(BITS - 1)) begin",
              "                    if (bitcnt == ($clog2(BITS)+1)'"'"'(BITS)) begin")
'

mutate "IF_DIR is inverted" akiko/akiko_cd.sv '
s = s.replace("    assign if_dir      = dir_q;", "    assign if_dir      = ~dir_q;")
'

mutate "IF_DATA is driven on a receive as well" akiko/akiko_cd.sv '
s = s.replace("    assign if_data_oe  = busy & dir_q;", "    assign if_data_oe  = busy;")
'

mutate "IF_DATA is driven when idle" akiko/akiko_cd.sv '
s = s.replace("    assign if_data_oe  = busy & dir_q;", "    assign if_data_oe  = dir_q | busy;")
'

mutate "a write to the data register starts a RECEIVE" akiko/akiko_cd.sv '
s = s.replace("                dir_q  <= 1'"'"'b1;             // Akiko drives: a send",
              "                dir_q  <= 1'"'"'b0;")
'

mutate "the control bit is ignored: any write starts a receive" akiko/akiko_cd.sv '
s = s.replace("            end else if (wr_ctrl && din[0]) begin",
              "            end else if (wr_ctrl) begin")
'

# NOT "the clock does not park low at the end of a transfer": it parks
# itself. The branch that ends a transfer IS the falling edge, so the
# toggle has already driven the clock low, and an explicit assignment
# there sets the value it already has. The suite proved that by being
# unable to break it, and the core now says so. What CAN go wrong is
# parking it the other way:
mutate "the clock parks HIGH between transfers" akiko/akiko_cd.sv '
s = s.replace("""                        busy <= 1'"'"'b0;""",
"""                        busy  <= 1'"'"'b0;
                        clk_q <= 1'"'"'b1;""")
'

mutate "the divider is one clock out" akiko/akiko_cd.sv '
s = s.replace("    wire tick = (divcnt == 16'"'"'(CLK_DIV - 1));", "    wire tick = (divcnt == 16'"'"'(CLK_DIV));")
'

mutate "busy never clears" akiko/akiko_cd.sv '
s = s.replace("                        busy <= 1'"'"'b0;", "                        busy <= 1'"'"'b1;")
'

mutate "the status bits swap" akiko/akiko_cd.sv '
s = s.replace("            CD_STATUS:  dout = {14'"'"'h0000, sub_rdy, busy};",
              "            CD_STATUS:  dout = {14'"'"'h0000, busy, sub_rdy};")
'

mutate "SCOR is ignored" akiko/akiko_cd.sv '
s = s.replace("""            if (scor_rise) begin
                n  = 4'"'"'d0;
                sh = 8'"'"'h00;
            end""", "")
'

mutate "SCOR arrives after the bit, not before" akiko/akiko_cd.sv '
s = s.replace("""            if (scor_rise) begin
                n  = 4'"'"'d0;
                sh = 8'"'"'h00;
            end

            if (sclk_rise) begin
                sh = {sh[6:0], sdata_level};
                n  = (n == 4'"'"'d8) ? 4'"'"'d8 : n + 4'"'"'d1;
            end""",
"""            if (sclk_rise) begin
                sh = {sh[6:0], sdata_level};
                n  = (n == 4'"'"'d8) ? 4'"'"'d8 : n + 4'"'"'d1;
            end

            if (scor_rise) begin
                n  = 4'"'"'d0;
                sh = 8'"'"'h00;
            end""")
'

mutate "a partial subcode group is latched anyway" akiko/akiko_cd.sv '
s = s.replace("                if (n == 4'"'"'d8) begin", "                if (1'"'"'b1) begin")
'

mutate "a subcode group of seven bits counts" akiko/akiko_cd.sv '
s = s.replace("                if (n == 4'"'"'d8) begin", "                if (n >= 4'"'"'d7) begin")
'

mutate "the subcode shifts in LSB first" akiko/akiko_cd.sv '
s = s.replace("                sh = {sh[6:0], sdata_level};", "                sh = {sdata_level, sh[7:1]};")
'

mutate "the subcode bit count never resets at a word boundary" akiko/akiko_cd.sv '
s = s.replace("""                n  = 4'"'"'d0;
                sh = 8'"'"'h00;
            end else if (rd_subcode) begin""",
"""            end else if (rd_subcode) begin""")
'

mutate "the ready flag is not cleared by a read" akiko/akiko_cd.sv '
s = s.replace("                sub_rdy <= 1'"'"'b0;\n            end\n\n            sub_bits  <= n;",
              "            end\n\n            sub_bits  <= n;")
'

mutate "the ready flag is never set" akiko/akiko_cd.sv '
s = s.replace("                    sub_rdy   <= 1'"'"'b1;", "")
'

mutate "the subcode register answers only when non-zero" akiko/akiko_cd.sv '
s = s.replace("    assign dout_oe = hit & ~we;", "    assign dout_oe = hit & ~we & (dout != 16'"'"'h0000);")
'

mutate "the chip answers on writes too" akiko/akiko_cd.sv '
s = s.replace("    assign dout_oe = hit & ~we;", "    assign dout_oe = hit;")
'

mutate "the chip answers for every address" akiko/akiko_cd.sv '
s = s.replace("    assign dout_oe = hit & ~we;", "    assign dout_oe = sel & ~we;")
'

mut_summary
