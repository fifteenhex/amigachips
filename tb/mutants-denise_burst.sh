#!/usr/bin/env bash
# mutants-denise_burst.sh - the colour burst gate.
#
# Window arithmetic, where every mistake puts the reference in the
# wrong place and a receiver shows a monochrome picture. The option
# straps that used to share this file are in mutants-denise_opts.sh.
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

mut_summary
