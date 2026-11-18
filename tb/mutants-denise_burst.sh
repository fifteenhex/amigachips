#!/usr/bin/env bash
# mutants-denise_burst.sh - Lisa's colour burst gate and the option
# straps.
#
# The strap mutations are only catchable because the testbench models
# the 74HCT166 rather than watching the shift register; the burst ones
# are window arithmetic, where every mistake puts the reference in the
# wrong place and a receiver shows a monochrome picture.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=denise_burst
MUT_TB=tb/tb_denise_burst.cpp
MUT_SRC="denise8362/denise_burst.sv"
MUT_INC="denise8362"
trap mut_cleanup EXIT
mut_init

mutate "the burst window opens a clock early" denise8362/denise_burst.sv '
s = s.replace("                 & (hcount >= 9'"'"'(BURST_START))",
              "                 & (hcount >= 9'"'"'(BURST_START - 1))")
'

mutate "the burst window is one clock long too many" denise8362/denise_burst.sv '
s = s.replace("                 & (hcount <  9'"'"'(BURST_START + BURST_LEN));",
              "                 & (hcount <= 9'"'"'(BURST_START + BURST_LEN));")
'

mutate "the burst window never closes" denise8362/denise_burst.sv '
s = s.replace("                 & (hcount <  9'"'"'(BURST_START + BURST_LEN));", "                 ;")
'

mutate "the burst is not suppressed by vertical sync" denise8362/denise_burst.sv '
s = s.replace("    assign burst = ~vsync", "    assign burst = 1'"'"'b1")
'

mutate "the burst is suppressed EXCEPT in vertical sync" denise8362/denise_burst.sv '
s = s.replace("    assign burst = ~vsync", "    assign burst = vsync")
'

mutate "the line counter runs on core clocks" denise8362/denise_burst.sv '
s = s.replace("        else if (pix_en)     hcount <= hcount + 9'"'"'d1;",
              "        else                 hcount <= hcount + 9'"'"'d1;")
'

mutate "the line counter never resets" denise8362/denise_burst.sv '
s = s.replace("        else if (line_start) hcount <= 9'"'"'d0;", "")
'

mutate "the straps shift in LSB first" denise8362/denise_burst.sv '
s = s.replace("                        sh <= {sh[OPTS-2:0], mdat};",
              "                        sh <= {mdat, sh[OPTS-1:1]};")
'

mutate "the straps are sampled on the falling edge" denise8362/denise_burst.sv '
s = s.replace("                    if (!sclk_q) begin", "                    if (sclk_q) begin")
'

mutate "seven straps are read, not eight" denise8362/denise_burst.sv '
s = s.replace("                        if (bitcnt == 4'"'"'(OPTS - 1)) begin",
              "                        if (bitcnt == 4'"'"'(OPTS - 2)) begin")
'

mutate "nine straps are read" denise8362/denise_burst.sv '
s = s.replace("                        if (bitcnt == 4'"'"'(OPTS - 1)) begin",
              "                        if (bitcnt == 4'"'"'(OPTS)) begin")
'

mutate "the shift register is never latched" denise8362/denise_burst.sv '
s = s.replace("                            opts       <= sh;", "")
'

mutate "the read never finishes: /MLD stays asserted" denise8362/denise_burst.sv '
s = s.replace("                        state  <= S_SHIFT;", "                        state  <= S_LOAD;")
'

mutate "/MLD is asserted while shifting instead of loading" denise8362/denise_burst.sv '
s = s.replace("    assign mld  = (state == S_LOAD);", "    assign mld  = (state != S_LOAD);")
'

mutate "/MLD is never asserted, so the register never loads" denise8362/denise_burst.sv '
s = s.replace("    assign mld  = (state == S_LOAD);", "    assign mld  = 1'"'"'b0;")
'

mutate "the straps are read again and again" denise8362/denise_burst.sv '
s = s.replace("""            S_DONE: begin
                // Jumpers do not move. Read once and stop: the clock
                // parks low and /MLD stays released.
                sclk_q <= 1'"'"'b0;
                divcnt <= 16'"'"'d0;
            end""",
"""            S_DONE: begin
                sclk_q <= 1'"'"'b0;
                divcnt <= 16'"'"'d0;
                state  <= S_LOAD;
            end""")
'

mutate "opts_valid is set before the read finishes" denise8362/denise_burst.sv '
s = s.replace("            opts_valid <= 1'"'"'b0;\n        end else begin",
              "            opts_valid <= 1'"'"'b1;\n        end else begin")
'

mut_summary
