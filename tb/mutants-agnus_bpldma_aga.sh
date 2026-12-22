#!/usr/bin/env bash
# mutants-agnus_bpldma_aga.sh - the bitplane engine built as Alice builds
# it (eight planes): the AGA hard-limit behaviour a real A4000 measured.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_bpldma
MUT_GFLAGS="-GECS=1 -GPLANES=8"
MUT_TB=tb/tb_agnus_bpldma_aga.cpp
MUT_SRC="agnus8367/agnus_bpldma.sv"
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
mut_init

mutate "SHRES does not open the hard stop (minimig)" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire hard_stop_open = hard_disable | ((PLANES >= 8) & shres);",
              "    wire hard_stop_open = hard_disable;")
'

mutate "SHRES opens the hard start as well" agnus8367/agnus_bpldma.sv '
s = s.replace("                          & (hard_start_in | hard_disable)\n",
              "                          & (hard_start_in | hard_stop_open)\n")
'

mutate "HIRES opens the hard stop instead of SHRES" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire hard_stop_open = hard_disable | ((PLANES >= 8) & shres);",
              "    wire hard_stop_open = hard_disable | ((PLANES >= 8) & (shres | hires));")
'

mutate "the DDF flop never carries into the next line" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire carry_in = (PLANES >= 8) & ddf_carry & (ddf_stop > ddf_start);",
              "    wire carry_in = 1\x27b0;")
'

mutate "a carried flop is ignored when the window opens" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [8:0] ddf_open = carry_in ? 9\x27d0 : ddf_start;",
              "    wire [8:0] ddf_open = ddf_start;")
'

mutate "a carried flop opens the window at the hard start even with HARDDIS" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [8:0] ddf_open = carry_in ? 9\x27d0 : ddf_start;",
              "    wire [8:0] ddf_open = carry_in ? 9\x27h18 : ddf_start;")
'

mutate "a carry also when DDFSTOP is before DDFSTRT" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire carry_in = (PLANES >= 8) & ddf_carry & (ddf_stop > ddf_start);",
              "    wire carry_in = (PLANES >= 8) & ddf_carry;")
'

mutate "DDFSTOP does not clear the flop" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire  ddf_on_d = (hpos == ddf_stop)  ? 1\x27b0\n",
              "    wire  ddf_on_d = 1\x27b0 ? 1\x27b0\n")
'

mutate "DDFSTRT does not set the flop" agnus8367/agnus_bpldma.sv '
s = s.replace("                   : (hpos == ddf_start) ? 1\x27b1 : ddf_on;",
              "                   : ddf_on;")
'

mutate "the flop is cleared at every line end" agnus8367/agnus_bpldma.sv '
s = s.replace("            ddf_on <= ddf_on_d;\n",
              "            ddf_on <= line_end ? 1\x27b0 : ddf_on_d;\n")
'

mutate "the carry is never latched" agnus8367/agnus_bpldma.sv '
s = s.replace("                ddf_carry <= ddf_on_d;", "                ddf_carry <= 1\x27b0;")
'

mutate "reset does not clear the flop" agnus8367/agnus_bpldma.sv '
s = s.replace("            ddf_on    <= 1\x27b0;\n            ddf_carry <= 1\x27b0;\n", "")
'

mutate "the hard stop is lifted in every mode" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire hard_stop_open = hard_disable | ((PLANES >= 8) & shres);",
              "    wire hard_stop_open = 1\x27b1;")
'

mut_summary
