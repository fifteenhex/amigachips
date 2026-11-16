#!/usr/bin/env bash
# mutants-denise_collision.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=denise_collision
MUT_TB=tb/tb_denise_collision.cpp
MUT_INC="common denise8362"
trap mut_cleanup EXIT
MUT_SRC="denise8362/denise_collision.sv"
mut_init

mutate "the undocumented single-playfield gating removed" denise8362/denise_collision.sv '
s = s.replace("    wire oddmatch = oddmatch_raw & (dblpf | evenmatch);",
              "    wire oddmatch = oddmatch_raw;")
'

mutate "odd and even plane groups swapped" denise8362/denise_collision.sv '
s = s.replace("""    wire evenmatch = bm[1] & bm[3] & bm[5];
    wire oddmatch_raw = bm[0] & bm[2] & bm[4];""",
"""    wire evenmatch = bm[0] & bm[2] & bm[4];
    wire oddmatch_raw = bm[1] & bm[3] & bm[5];""")
'

mutate "a disabled plane is required to be zero" denise8362/denise_collision.sv '
s = s.replace("    wire [5:0] bm = (planes ~^ mvbp) | ~enbp;",
              "    wire [5:0] bm = (planes ~^ mvbp) & enbp;")
'

mutate "ENSP ignored: odd sprites always collide" denise8362/denise_collision.sv '
s = s.replace("                           | (spr_active[2*g+1] & clxcon[12+g]);",
              "                           | spr_active[2*g+1];")
'

mutate "reading CLXDAT does not clear it" denise8362/denise_collision.sv '
s = s.replace("""        else if (rd_clxdat)
            clxdat <= pix_en ? cl : 15\x27d0;""",
"""        else if (1\x27b0)
            clxdat <= pix_en ? cl : 15\x27d0;""")
'

mutate "a collision arriving during a read is dropped" denise8362/denise_collision.sv '
s = s.replace("            clxdat <= pix_en ? cl : 15\x27d0;", "            clxdat <= 15\x27d0;")
'

mutate "CLXDAT bit 15 reads 0" denise8362/denise_collision.sv '
s = s.replace("    assign dout = rd_clxdat ? {1\x27b1, clxdat} : 16\x27h0000;",
              "    assign dout = rd_clxdat ? {1\x27b0, clxdat} : 16\x27h0000;")
'

mutate "sprite pair collision bits scrambled" denise8362/denise_collision.sv '
s = s.replace("        cl[9]  = sprmatch[0] & sprmatch[1];", "        cl[9]  = sprmatch[2] & sprmatch[3];")
'

mutate "collisions do not accumulate" denise8362/denise_collision.sv '
s = s.replace("            clxdat <= clxdat | cl;", "            clxdat <= cl;")
'
mut_summary
