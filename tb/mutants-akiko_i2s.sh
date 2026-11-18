#!/usr/bin/env bash
# mutants-akiko_i2s.sh - the CD32's audio output.
#
# The edge and bit-order mutations are only catchable because the
# testbench models the DAC and samples the wire; the two that matter
# most are the interchannel skew and the C2 pointer arriving a word
# late, neither of which any other kind of check would see.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=akiko_i2s
MUT_TB=tb/tb_akiko_i2s.cpp
MUT_SRC="akiko/akiko_i2s.sv"
MUT_INC="akiko"
trap mut_cleanup EXIT
mut_init

mutate "the data shifts out LSB first" akiko/akiko_i2s.sv '
s = s.replace("    assign da_data  = shift[WIDTH-1];", "    assign da_data  = shift[0];")
s = s.replace("                        shift  <= {shift[WIDTH-2:0], 1'"'"'b0};",
              "                        shift  <= {1'"'"'b0, shift[WIDTH-1:1]};")
'

mutate "the data shifts on the RISING edge of BCLK" akiko/akiko_i2s.sv '
s = s.replace("                if (bclk_q) begin", "                if (!bclk_q) begin")
'

mutate "LRCLK is HIGH for the left channel" akiko/akiko_i2s.sv '
s = s.replace("    assign da_lrclk = chan;", "    assign da_lrclk = ~chan;")
'

mutate "the channels swap" akiko/akiko_i2s.sv '
s = s.replace("                            shift      <= valid ? left  : '"'"'0;",
              "                            shift      <= valid ? right : '"'"'0;")
s = s.replace("                            right_hold <= valid ? right : '"'"'0;",
              "                            right_hold <= valid ? left  : '"'"'0;")
'

mutate "the right channel is re-read when the left word ends" akiko/akiko_i2s.sv '
s = s.replace("                            shift <= right_hold;", "                            shift <= right;")
'

mutate "the word is fifteen bits" akiko/akiko_i2s.sv '
s = s.replace("                    if (bitcnt == CNTW'"'"'(WIDTH - 1)) begin",
              "                    if (bitcnt == CNTW'"'"'(WIDTH - 2)) begin")
'

mutate "the word is seventeen bits" akiko/akiko_i2s.sv '
s = s.replace("                    if (bitcnt == CNTW'"'"'(WIDTH - 1)) begin",
              "                    if (bitcnt == CNTW'"'"'(WIDTH)) begin")
'

mutate "the channel never alternates" akiko/akiko_i2s.sv '
s = s.replace("                        chan   <= ~chan;", "                        chan   <= 1'"'"'b0;")
'

mutate "a new pair is taken every word, not every pair" akiko/akiko_i2s.sv '
s = s.replace("                        if (chan) begin", "                        if (1'"'"'b1) begin")
'

mutate "the C2 pointer is a word late" akiko/akiko_i2s.sv '
s = s.replace("                            c2_q       <= valid ? c2    : 1'"'"'b0;", "")
'

mutate "the C2 pointer is read live rather than held" akiko/akiko_i2s.sv '
s = s.replace("    assign da_c2po  = c2_q;", "    assign da_c2po  = c2;")
'

mutate "the C2 pointer is dropped on the right channel" akiko/akiko_i2s.sv '
s = s.replace("                            c2_q  <= c2_hold;", "                            c2_q  <= 1'"'"'b0;")
'

mutate "the C2 pointer is inverted" akiko/akiko_i2s.sv '
s = s.replace("    assign da_c2po  = c2_q;", "    assign da_c2po  = ~c2_q;")
'

mutate "an invalid sample is held rather than zeroed" akiko/akiko_i2s.sv '
s = s.replace("                            shift      <= valid ? left  : '"'"'0;",
              "                            shift      <= left;")
s = s.replace("                            right_hold <= valid ? right : '"'"'0;",
              "                            right_hold <= right;")
'

mutate "only the left channel is gated on valid" akiko/akiko_i2s.sv '
s = s.replace("                            right_hold <= valid ? right : '"'"'0;",
              "                            right_hold <= right;")
'

mutate "sample_req is never asserted" akiko/akiko_i2s.sv '
s = s.replace("                            sample_req <= 1'"'"'b1;", "")
'

mutate "sample_req stays high" akiko/akiko_i2s.sv '
s = s.replace("            sample_req <= 1'"'"'b0;\n            divcnt     <= tick",
              "            divcnt     <= tick")
'

mutate "the bit clock divider is one clock out" akiko/akiko_i2s.sv '
s = s.replace("    wire tick = (divcnt == 16'"'"'(CLK_DIV - 1));", "    wire tick = (divcnt == 16'"'"'(CLK_DIV));")
'

mutate "the bit counter does not reset at a word boundary" akiko/akiko_i2s.sv '
s = s.replace("                        bitcnt <= '"'"'0;\n                        chan   <= ~chan;",
              "                        chan   <= ~chan;")
'

mut_summary
