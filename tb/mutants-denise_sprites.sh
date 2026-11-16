#!/usr/bin/env bash
# mutants-denise_sprites.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=denise_sprites
MUT_TB=tb/tb_denise_sprites.cpp
MUT_INC="common denise8362"
trap mut_cleanup EXIT
MUT_SRC="denise8362/denise_sprites.sv"
mut_init

mutate "a sprite is armed by any write" denise8362/denise_sprites.sv '
s = s.replace("""            else if (wr_data)
                armed <= 1\x27b1;
            else if (wr_ctl)
                armed <= 1\x27b0;""",
"""            else if (wr_data || wr_pos || wr_datb)
                armed <= 1\x27b1;
            else if (wr_ctl)
                armed <= 1\x27b0;""")
'

mutate "SPRnCTL does not disarm" denise8362/denise_sprites.sv '
s = s.replace("""            else if (wr_ctl)
                armed <= 1\x27b0;""", """            else if (1\x27b0)
                armed <= 1\x27b0;""")
'

mutate "sprites display without being armed" denise8362/denise_sprites.sv '
s = s.replace("                if (armed && count == 5\x27d0 && hpos == hstart) begin",
              "                if (count == 5\x27d0 && hpos == hstart) begin")
'

mutate "sprites are 15 pixels wide" denise8362/denise_sprites.sv '
s = s.replace("                    count <= 5\x27d16;", "                    count <= 5\x27d15;")
'

mutate "HSTART ignores its low bit from SPRnCTL" denise8362/denise_sprites.sv '
s = s.replace("                if (wr_ctl) hstart[0]   <= din[0];", "                if (wr_ctl) hstart[0]   <= 1\x27b0;")
'

mutate "ATTACH read from the even sprite" denise8362/denise_sprites.sv '
s = s.replace("        if (n % 2 == 1) begin : g_att", "        if (n % 2 == 0) begin : g_att")
s = s.replace("            assign attach[n/2] = att;", "            assign attach[n/2] = att;")
'

mutate "sprite data planes swapped" denise8362/denise_sprites.sv '
s = s.replace("""                if (wr_data) shift_a <= din;
                if (wr_datb) shift_b <= din;""",
"""                if (wr_data) shift_b <= din;
                if (wr_datb) shift_a <= din;""")
'

mutate "all sprites share one register decode" denise8362/denise_sprites.sv '
s = s.replace("        wire sel   = we & in_block & (spr_n == n[2:0]);",
              "        wire sel   = we & in_block;")
'

mutate "active ignores transparency" denise8362/denise_sprites.sv '
s = s.replace("""        assign active[n]     = (count != 5\x27d0)
                             & (shift_a[15] | shift_b[15]);""",
"""        assign active[n]     = (count != 5\x27d0);""")
'
mut_summary
