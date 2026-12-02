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
s = s.replace("        wire [3:0]  dly = (p % 2 == 0) ? pf1_scroll : pf2_scroll;",
              "        wire [3:0]  dly = pf1_scroll;")
'

mutate "PF1 and PF2 scroll fields swapped" denise8362/denise_bitplanes.sv '
s = s.replace("""    wire [3:0] pf1_scroll = bplcon1[3:0];
    wire [3:0] pf2_scroll = bplcon1[7:4];""",
"""    wire [3:0] pf1_scroll = bplcon1[7:4];
    wire [3:0] pf2_scroll = bplcon1[3:0];""")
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
s = s.replace("                        : hires      ? 7\x27({lo, 1\x27b0})", "                        : hires      ? lo")
'

mutate "super-hires counts the scroll in its own pixels" denise8362/denise_bitplanes.sv '
s = s.replace("        wire [6:0]  px  = shres_mode ? 7\x27({lo, 2\x27b00})", "        wire [6:0]  px  = shres_mode ? 7\x27({lo, 1\x27b0})")
'

mutate "a plane BPLCON0 does not enable still shows its latch" denise8362/denise_bitplanes.sv '
s = s.replace("        assign plane_bit[p] = tap[px] & (4\x27(p) < bpu);", "        assign plane_bit[p] = tap[px];")
'

mutate "one plane too many is shown" denise8362/denise_bitplanes.sv '
s = s.replace("        assign plane_bit[p] = tap[px] & (4\x27(p) < bpu);", "        assign plane_bit[p] = tap[px] & (4\x27(p) < bpu + 4\x27d1);")
'

mut_summary
