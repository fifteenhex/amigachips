#!/usr/bin/env bash
# mutants-denise_opts.sh - Lisa's read of the board's option straps.
#
# Only catchable because the testbench models the 74HCT166 on the other
# end of the wire rather than watching the core's own shift register: a
# clock edge the wrong way round or a bit order reversed is invisible to
# a test that asks the register what it thinks it has.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=denise_opts
MUT_TB=tb/tb_denise_opts.cpp
MUT_SRC="denise8362/denise_opts.sv"
MUT_INC="denise8362"
trap mut_cleanup EXIT
mut_init

mutate "the straps shift in LSB first" denise8362/denise_opts.sv '
s = s.replace("                        sh <= {sh[OPTS-2:0], mdat};",
              "                        sh <= {mdat, sh[OPTS-1:1]};")
'

mutate "the straps are sampled on the falling edge" denise8362/denise_opts.sv '
s = s.replace("                    if (!sclk_q) begin", "                    if (sclk_q) begin")
'

mutate "seven straps are read, not eight" denise8362/denise_opts.sv '
s = s.replace("                        if (bitcnt == 4'"'"'(OPTS - 1)) begin",
              "                        if (bitcnt == 4'"'"'(OPTS - 2)) begin")
'

mutate "nine straps are read" denise8362/denise_opts.sv '
s = s.replace("                        if (bitcnt == 4'"'"'(OPTS - 1)) begin",
              "                        if (bitcnt == 4'"'"'(OPTS)) begin")
'

mutate "the shift register is never latched" denise8362/denise_opts.sv '
s = s.replace("                            opts       <= sh;", "")
'

mutate "the read never finishes: /MLD stays asserted" denise8362/denise_opts.sv '
s = s.replace("                        state  <= S_SHIFT;", "                        state  <= S_LOAD;")
'

mutate "/MLD is asserted while shifting instead of loading" denise8362/denise_opts.sv '
s = s.replace("    assign mld  = (state == S_LOAD);", "    assign mld  = (state != S_LOAD);")
'

mutate "/MLD is never asserted, so the register never loads" denise8362/denise_opts.sv '
s = s.replace("    assign mld  = (state == S_LOAD);", "    assign mld  = 1'"'"'b0;")
'

mutate "the straps are read again and again" denise8362/denise_opts.sv '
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

mutate "opts_valid is set before the read finishes" denise8362/denise_opts.sv '
s = s.replace("            opts_valid <= 1'"'"'b0;\n        end else begin",
              "            opts_valid <= 1'"'"'b1;\n        end else begin")
'

mut_summary

mut_summary
