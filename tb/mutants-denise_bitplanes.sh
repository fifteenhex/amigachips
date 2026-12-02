#!/usr/bin/env bash
# mutants-denise_bitplanes.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=denise_bitplanes
MUT_TB=tb/tb_denise_bitplanes.cpp
MUT_INC="common denise8362"
trap mut_cleanup EXIT
MUT_SRC="denise8362/denise_bitplanes.sv"
mut_init

mutate "shifters load individually, not on BPL1DAT" denise8362/denise_bitplanes.sv '
s = s.replace("            else if (load)\n                shifter[p] <= (wr_this ? fresh : latch[p]) << align;",
              "            else if (wr_this)\n                shifter[p] <= fresh << align;")
'

mutate "shift LSB first" denise8362/denise_bitplanes.sv '
s = s.replace("                shifter[p] <= {shifter[p][SW-2:0], 1\x27b0};",
              "                shifter[p] <= {1\x27b0, shifter[p][SW-1:1]};")
'

mutate "no scroller: BPLCON1 does nothing" denise8362/denise_bitplanes.sv '
s = s.replace("        assign plane_bit[p] = tap[px] & (4\x27(p) < bpu);",
              "        assign plane_bit[p] = shifter[p][SW-1] & (4\x27(p) < bpu);")
'

mutate "both playfields take PF1 scroll" denise8362/denise_bitplanes.sv '
s = s.replace("        wire [7:0]  dly = (p % 2 == 0) ? pf1_h : pf2_h;",
              "        wire [7:0]  dly = pf1_h;")
'

mutate "PF1 and PF2 scroll fields swapped" denise8362/denise_bitplanes.sv '
s = s.replace("""    wire [7:0] pf1_h = {bplcon1[11:10], bplcon1[3:0], bplcon1[9:8]};
    wire [7:0] pf2_h = {bplcon1[15:14], bplcon1[7:4], bplcon1[13:12]};""",
"""    wire [7:0] pf1_h = {bplcon1[15:14], bplcon1[7:4], bplcon1[13:12]};
    wire [7:0] pf2_h = {bplcon1[11:10], bplcon1[3:0], bplcon1[9:8]};""")
'

mutate "playfield 1 and 2 take the wrong planes" denise8362/denise_bitplanes.sv '
s = s.replace("""    assign pf1 = {(PLANES >= 8) ? pb[6] : 1\x27b0, pb[4], pb[2], pb[0]};
    assign pf2 = {(PLANES >= 8) ? pb[7] : 1\x27b0, pb[5], pb[3], pb[1]};""",
"""    assign pf1 = {(PLANES >= 8) ? pb[7] : 1\x27b0, pb[5], pb[3], pb[1]};
    assign pf2 = {(PLANES >= 8) ? pb[6] : 1\x27b0, pb[4], pb[2], pb[0]};""")
'

mutate "HIRES and HOMOD read the wrong bits" denise8362/denise_bitplanes.sv '
s = s.replace("    assign hires = bplcon0[15];", "    assign hires = bplcon0[11];")
'

mutate "BPU is one bit too narrow" denise8362/denise_bitplanes.sv '
s = s.replace("    assign bpu   = {(PLANES >= 8) ? bplcon0[4] : 1\x27b0, bplcon0[14:12]};",
              "    assign bpu   = {2\x27b0, bplcon0[14:13]};")
'

mutate "hires counts the scroll in its own pixels" denise8362/denise_bitplanes.sv '
s = s.replace("                        : hires      ? 8\x27(sh >> 1)", "                        : hires      ? 8\x27(sh >> 2)")
'

mutate "super-hires counts the scroll in its own pixels" denise8362/denise_bitplanes.sv '
s = s.replace("        wire [7:0]  px  = shres_mode ? ((sh > 10\x27d255) ? 8\x27d255 : 8\x27(sh))", "        wire [7:0]  px  = shres_mode ? 8\x27(sh >> 1)")
'

mutate "a plane BPLCON0 does not enable still shows its latch" denise8362/denise_bitplanes.sv '
s = s.replace("        assign plane_bit[p] = tap[px] & (4\x27(p) < bpu);", "        assign plane_bit[p] = tap[px];")
'

mutate "one plane too many is shown" denise8362/denise_bitplanes.sv '
s = s.replace("        assign plane_bit[p] = tap[px] & (4\x27(p) < bpu);", "        assign plane_bit[p] = tap[px] & (4\x27(p) < bpu + 4\x27d1);")
'

mut_summary
