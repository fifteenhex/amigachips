#!/usr/bin/env bash
# mutants-denise_mouse.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=denise_mouse
MUT_TB=tb/tb_denise_mouse.cpp
MUT_INC="common denise8362"
trap mut_cleanup EXIT
MUT_SRC="denise8362/denise_mouse.sv"
mut_init

mutate "direction inverted" denise8362/denise_mouse.sv '
s = s.replace("        wire [1:0] lo = {b_m2, a_m2 ^ b_m2};", "        wire [1:0] lo = {a_m2, a_m2 ^ b_m2};")
'

mutate "only line A counts" denise8362/denise_mouse.sv '
s = s.replace("        wire [1:0] lo = {b_m2, a_m2 ^ b_m2};", "        wire [1:0] lo = {1\x27b0, a_m2};")
'

mutate "no carry going up" denise8362/denise_mouse.sv '
s = s.replace("                hi <= hi + 6\x27d1;", "                hi <= hi;")
'

mutate "no borrow going down" denise8362/denise_mouse.sv '
s = s.replace("                hi <= hi - 6\x27d1;", "                hi <= hi;")
'

mutate "the low bits read zero" denise8362/denise_mouse.sv '
s = s.replace("        assign count[i] = {hi, lo};", "        assign count[i] = {hi, 2\x27b00};")
'

mutate "X and Y swapped in the register" denise8362/denise_mouse.sv '
s = s.replace("            dout = {count[1], count[0]};", "            dout = {count[0], count[1]};")
'

mutate "both ports read the same counters" denise8362/denise_mouse.sv '
s = s.replace("            dout = {count[3], count[2]};", "            dout = {count[1], count[0]};")
'

mutate "all four axes share one counter" denise8362/denise_mouse.sv '
s = s.replace("            a_m1 <= quad_a[i];", "            a_m1 <= quad_a[0];")
s = s.replace("            b_m1 <= quad_b[i];", "            b_m1 <= quad_b[0];")
'

mutate "JOYTEST loads only the low byte" denise8362/denise_mouse.sv '
s = s.replace("                hi <= (i == 0 || i == 2) ? din[7:2] : din[15:10];",
              "                hi <= din[7:2];")
'

mutate "JOYTEST does nothing" denise8362/denise_mouse.sv '
s = s.replace("            else if (wr_test)", "            else if (1\x27b0)")
'

mut_summary
