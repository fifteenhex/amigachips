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
s = s.replace("end else if (armed && !pend && !early_q && (hpos != hq || !armed_q)",
              "end else if (!pend && !early_q && (hpos != hq || !armed_q)")
'

mutate "sprites are 15 pixels wide" denise8362/denise_sprites.sv '
s = s.replace("""                    pend    <= 1\x27b0;
                    count   <= 7\x27(wide) * 7\x27d16;""", """                    pend    <= 1\x27b0;
                    count   <= 7\x27(wide) * 7\x27d16 - 7\x27d1;""")
s = s.replace("""                    else begin
                        count   <= 7\x27(wide) * 7\x27d16;""", """                    else begin
                        count   <= 7\x27(wide) * 7\x27d16 - 7\x27d1;""")
'

mutate "HSTART ignores its low bit from SPRnCTL" denise8362/denise_sprites.sv '
s = s.replace("                if (wr_ctl) hstart[0]   <= din[0];", "                if (wr_ctl) hstart[0]   <= 1\x27b0;")
'

mutate "ATTACH read from the even sprite" denise8362/denise_sprites.sv '
s = s.replace("        if (n % 2 == 1) begin : g_att", "        if (n % 2 == 0) begin : g_att")
s = s.replace("            assign attach[n/2] = att;", "            assign attach[n/2] = att;")
'

mutate "sprite data planes swapped" denise8362/denise_sprites.sv '
s = s.replace("""                if (wr_data) begin
                    hold_a  <= WIDTH\x27({hold_a, din});
                    wc_a    <= (wc_a + 3\x27d1 >= wide) ? 3\x27d0 : wc_a + 3\x27d1;
                end
                if (wr_datb) begin
                    hold_b  <= WIDTH\x27({hold_b, din});
                    wc_b    <= (wc_b + 3\x27d1 >= wide) ? 3\x27d0 : wc_b + 3\x27d1;
                end""",
"""                if (wr_data) begin
                    hold_b  <= WIDTH\x27({hold_b, din});
                    wc_b    <= (wc_b + 3\x27d1 >= wide) ? 3\x27d0 : wc_b + 3\x27d1;
                end
                if (wr_datb) begin
                    hold_a  <= WIDTH\x27({hold_a, din});
                    wc_a    <= (wc_a + 3\x27d1 >= wide) ? 3\x27d0 : wc_a + 3\x27d1;
                end""")
'

mutate "all sprites share one register decode" denise8362/denise_sprites.sv '
s = s.replace("        wire sel   = we & in_block & (spr_n == n[2:0]);",
              "        wire sel   = we & in_block;")
'

mutate "active ignores transparency" denise8362/denise_sprites.sv '
s = s.replace("""        assign active[n]     = (count != 7\x27d0)
                             & (shift_a[tap] | shift_b[tap]);""",
"""        assign active[n]     = (count != 7\x27d0);""")
'

# ---- FMODE on a build that has no FMODE ----------------------------------
#
# This build has 16-bit shifters, which is every part before AGA, and an
# ECS part has no FMODE at all. A core that acted on the register here
# would grow its sprites because software -- or a stray write -- set a
# bit that does not exist on the hardware.
# NOT MUTATED: the `WIDTH > 16` guard on the FMODE write, and the
# `WIDTH <= 16` guard on the width decode. Removing both DOES make this
# build act on FMODE -- and it cannot change any output, which is worth
# writing down rather than reporting as a hole. The tap is clamped by
# the register width, so it stays at bit 15; a 16-bit shifter holds one
# word; and the pixels past the sixteenth are therefore zeros either
# way. What the guards buy is that an ECS build has no FMODE flop and
# no decode AT ALL -- an area property, which `make area` measures and
# no mutation can. The testbench still checks the visible half: a
# sprite on this build is sixteen pixels with FMODE $C set.
#
# The mutations that bite live in mutants-denise_lisa.sh, against the
# 64-bit build, where the width is observable.
# ---- HSTART IS IN LORES PIXELS -------------------------------------------
#
# ...and `hpos` is in colour clocks, two lores pixels each. The first of
# these is the bug this module had: every sprite appeared at twice its
# programmed position, and anything past lores pixel 454 was unreachable.
# The second throws away the ninth bit\x27s whole purpose -- SPRxCTL bit 0
# exists to place a sprite on an ODD lores pixel.

mutate "HSTART is compared whole against a colour-clock counter" denise8362/denise_sprites.sv '
s = s.replace("                    && hpos == {1\x27b0, hstart[8:1]}) begin",
              "                    && hpos == hstart) begin")
'

mutate "an odd HSTART starts the sprite half a clock early" denise8362/denise_sprites.sv '
s = s.replace("""                    if (hstart[0])
                        // Half a clock later: the next lores pixel.
                        pend <= 1\x27b1;
                    else begin""",
"""                    begin""")
'

mutate "the odd pixel never arrives" denise8362/denise_sprites.sv '
s = s.replace("                end else if (pend && lo_en) begin",
              "                end else if (1\x27b0) begin")
'

mutate "DATA is written straight into the shifter: no holding register" denise8362/denise_sprites.sv '
s = s.replace("                    hold_a  <= WIDTH\x27({hold_a, din});", "                    hold_a  <= WIDTH\x27({hold_a, din});\n                    shift_a <= WIDTH\x27({shift_a, din});")
s = s.replace("""                        count   <= 7\x27(wide) * 7\x27d16;
                        shift_a <= hold_a;""", """                        count   <= 7\x27(wide) * 7\x27d16;""")
'

mutate "a match retriggers on every clock of the colour clock" denise8362/denise_sprites.sv '
s = s.replace("end else if (armed && !pend && !early_q && (hpos != hq || !armed_q)", "end else if (armed && !pend && !early_q")
'

mut_summary
