#!/usr/bin/env bash
# mutants-budgie_clocks.sh - the A1200's clock tree.
#
# A clock generator's bugs are all "right shape, wrong rate" or "right
# rate, wrong phase", so these are divider-stage mutations and phase
# mutations. The rate ones are only catchable because the testbench
# counts against the oscillator rather than comparing the outputs with
# each other -- a wrong number of stages gets every ratio right.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=budgie_clocks
MUT_TB=tb/tb_budgie_clocks.cpp
MUT_SRC="budgie/budgie_clocks.sv"
MUT_INC="budgie"
trap mut_cleanup EXIT
mut_init

mutate "the divider is Fat Gary's two bits" budgie/budgie_clocks.sv '
s = s.replace("""    assign cpuclk = clkdiv[0];
    assign c7m    = clkdiv[1];
    assign cck    = clkdiv[2];""",
"""    assign cpuclk = clkdiv[0];
    assign c7m    = clkdiv[0];
    assign cck    = clkdiv[1];""")
'

mutate "C7MHz and CCK swap" budgie/budgie_clocks.sv '
s = s.replace("""    assign c7m    = clkdiv[1];
    assign cck    = clkdiv[2];""",
"""    assign c7m    = clkdiv[2];
    assign cck    = clkdiv[1];""")
'

mutate "CPUCLK is the oscillator itself" budgie/budgie_clocks.sv '
s = s.replace("    assign cpuclk = clkdiv[0];", "    assign cpuclk = clk;")
'

mutate "C28MHz is the divider's first stage" budgie/budgie_clocks.sv '
s = s.replace("    assign c28m   = clk;", "    assign c28m   = clkdiv[0];")
'

mutate "CDAC_ is not shifted at all" budgie/budgie_clocks.sv '
s = s.replace("    assign cdac_n = ~c7m_q;", "    assign cdac_n = ~clkdiv[1];")
'

mutate "CDAC_ is shifted a HALF period, as Fat Gary must" budgie/budgie_clocks.sv '
s = s.replace("    assign cdac_n = ~c7m_q;", "    assign cdac_n = clkdiv[1];")
'

mutate "CDAC_ is not inverted" budgie/budgie_clocks.sv '
s = s.replace("    assign cdac_n = ~c7m_q;", "    assign cdac_n = c7m_q;")
'

mutate "CDAC_ is shifted two oscillator clocks" budgie/budgie_clocks.sv '
s = s.replace("        else     c7m_q <= clkdiv[1];", "        else     c7m_q <= ~clkdiv[1];")
'

mutate "CCK_4 is CCK, unshifted" budgie/budgie_clocks.sv '
s = s.replace("    assign cck_4  = clkdiv[2] ^ clkdiv[1];", "    assign cck_4  = clkdiv[2];")
'

mutate "CCK_4 is CCK inverted: a half period" budgie/budgie_clocks.sv '
s = s.replace("    assign cck_4  = clkdiv[2] ^ clkdiv[1];", "    assign cck_4  = ~clkdiv[2];")
'

mutate "CCK_4 is CCK divided by four" budgie/budgie_clocks.sv '
s = s.replace("""    logic [2:0] clkdiv;""", """    logic [4:0] clkdiv;""")
s = s.replace("        if (rst) clkdiv <= 3'"'"'d0;", "        if (rst) clkdiv <= 5'"'"'d0;")
s = s.replace("        else     clkdiv <= clkdiv + 3'"'"'d1;", "        else     clkdiv <= clkdiv + 5'"'"'d1;")
s = s.replace("    assign cck_4  = clkdiv[2] ^ clkdiv[1];", "    assign cck_4  = clkdiv[4];")
'

mutate "the external clock select is inverted" budgie/budgie_clocks.sv '
s = s.replace("    assign osc_sel = ~xclken_n;", "    assign osc_sel = xclken_n;")
'

mutate "the divider never advances" budgie/budgie_clocks.sv '
s = s.replace("        else     clkdiv <= clkdiv + 3'"'"'d1;", "        else     clkdiv <= clkdiv;")
'

mutate "the divider counts by two" budgie/budgie_clocks.sv '
s = s.replace("        else     clkdiv <= clkdiv + 3'"'"'d1;", "        else     clkdiv <= clkdiv + 3'"'"'d2;")
'

mut_summary
