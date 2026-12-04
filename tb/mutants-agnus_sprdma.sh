#!/usr/bin/env bash
# mutants-agnus_sprdma.sh - the sprite DMA engine.
#
# The vertical comparison is the whole chip, and every mutation here is
# a machine whose sprites are on the wrong lines, in the wrong place, or
# nowhere. The one that matters most is VSTOP's precedence over VSTART:
# without it a sprite whose list has been left behind the beam never
# stops, and software's way of turning a sprite off stops working.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_sprdma
MUT_TB=tb/tb_agnus_sprdma.cpp
MUT_SRC="agnus8367/agnus_sprdma.sv"
MUT_INC="agnus8367"
trap mut_cleanup EXIT
mut_init

mutate "VSTART takes precedence over VSTOP" agnus8367/agnus_sprdma.sv '
s = s.replace("""            if (vblank || vpos == vstop[n])
                next_active[n] = 1\x27b0;
            else if (vpos == vstart[n])
                next_active[n] = 1\x27b1;""",
"""            if (vpos == vstart[n])
                next_active[n] = 1\x27b1;
            else if (vblank || vpos == vstop[n])
                next_active[n] = 1\x27b0;""")
'

mutate "vertical blank does not stop a running sprite" agnus8367/agnus_sprdma.sv '
s = s.replace("            if (vblank || vpos == vstop[n])", "            if (vpos == vstop[n])")
'

mutate "the list is never picked up" agnus8367/agnus_sprdma.sv '
s = s.replace("            next_ctl[n] = vblend | (~vblank & (vpos == vstop[n]));",
              "            next_ctl[n] = 1\x27b0;")
'

mutate "the list is picked up on every line" agnus8367/agnus_sprdma.sv '
s = s.replace("            next_ctl[n] = vblend | (~vblank & (vpos == vstop[n]));",
              "            next_ctl[n] = 1\x27b1;")
'

mutate "the list is picked up during the whole blank, not its last line" agnus8367/agnus_sprdma.sv '
s = s.replace("            next_ctl[n] = vblend | (~vblank & (vpos == vstop[n]));",
              "            next_ctl[n] = vblank | (~vblank & (vpos == vstop[n]));")
'

mutate "the VSTOP line fetches data, not the next entry" agnus8367/agnus_sprdma.sv '
s = s.replace("            next_ctl[n] = vblend | (~vblank & (vpos == vstop[n]));",
              "            next_ctl[n] = vblend;")
'

# NOT MUTATED: adding "| (vpos == vstart[n])" to the last branch cannot
# change anything, because that branch is only reached when vpos is NOT
# vstart -- the branch above has already taken that case. An equivalent
# mutation is reported as uncovered however good the testbench is, so
# the real statement is made instead: a sprite stays on between VSTART
# and VSTOP rather than fetching only on the line it starts.
mutate "a sprite is on for one line only" agnus8367/agnus_sprdma.sv '
s = s.replace("""            else
                next_active[n] = active[n];""",
"""            else
                next_active[n] = 1\x27b0;""")
'

mutate "the position and data registers swap" agnus8367/agnus_sprdma.sv '
s = s.replace("""    wire [1:0] reg_sel = ctl_line[ack_n]
                       ? (first_word ? 2\x27d0 : 2\x27d1)    // POS, CTL
                       : (first_word ? 2\x27d2 : 2\x27d3);   // DATA, DATB""",
"""    wire [1:0] reg_sel = ctl_line[ack_n]
                       ? (first_word ? 2\x27d2 : 2\x27d3)
                       : (first_word ? 2\x27d0 : 2\x27d1);""")
'

mutate "the two words of a pair swap" agnus8367/agnus_sprdma.sv '
s = s.replace("""    wire [1:0] reg_sel = ctl_line[ack_n]
                       ? (first_word ? 2\x27d0 : 2\x27d1)    // POS, CTL
                       : (first_word ? 2\x27d2 : 2\x27d3);   // DATA, DATB""",
"""    wire [1:0] reg_sel = ctl_line[ack_n]
                       ? (first_word ? 2\x27d1 : 2\x27d0)
                       : (first_word ? 2\x27d3 : 2\x27d2);""")
'

mutate "three words a line instead of two" agnus8367/agnus_sprdma.sv '
s = s.replace("                              ? 2\x27d2 : 2\x27d0;",
              "                              ? 2\x27d3 : 2\x27d0;")
'

mutate "one word a line" agnus8367/agnus_sprdma.sv '
s = s.replace("                              ? 2\x27d2 : 2\x27d0;",
              "                              ? 2\x27d1 : 2\x27d0;")
'

mutate "SPREN does not gate the fetch" agnus8367/agnus_sprdma.sv '
s = s.replace("                    words[n] <= (dma_ena && (next_ctl[n] ||",
              "                    words[n] <= ((next_ctl[n] ||")
'

mutate "VSTART and VSTOP swap in the control word" agnus8367/agnus_sprdma.sv '
s = s.replace("""                            vstop[n][7:0] <= dma_din[15:8];
                            vstart[n][8]  <= dma_din[2];
                            vstop[n][8]   <= dma_din[1];""",
"""                            vstart[n][7:0] <= dma_din[15:8];
                            vstop[n][8]    <= dma_din[2];
                            vstart[n][8]   <= dma_din[1];""")
'

mutate "VSTART comes from the control word, not the position word" agnus8367/agnus_sprdma.sv '
s = s.replace("                            vstart[n][7:0] <= dma_din[15:8];",
              "                            vstart[n][7:0] <= dma_din[7:0];")
'

mutate "the ninth bits of VSTART and VSTOP swap" agnus8367/agnus_sprdma.sv '
s = s.replace("""                            vstart[n][8]  <= dma_din[2];
                            vstop[n][8]   <= dma_din[1];""",
"""                            vstart[n][8]  <= dma_din[1];
                            vstop[n][8]   <= dma_din[2];""")
'

mutate "a register write does not reach the comparison" agnus8367/agnus_sprdma.sv '
s = s.replace("            if (we && in_spr) begin", "            if (1\x27b0) begin")
'

mutate "a write to SPRxDATA is taken as a position" agnus8367/agnus_sprdma.sv '
s = s.replace("                if (spr_r == 2\x27d0)", "                if (spr_r[0] == 1\x27b0)")
'

mutate "nothing is written to Denise" agnus8367/agnus_sprdma.sv '
s = s.replace("            if (ack_any && (unit_head || !ctl_line[ack_n])) begin",
              "            if (1\x27b0) begin")
'

mutate "the writes go to sprite 0 whichever sprite was fetched" agnus8367/agnus_sprdma.sv '
s = s.replace("                rga_addr <= A_SPR0POS[8:1] + 8\x27({ack_n, reg_sel});",
              "                rga_addr <= A_SPR0POS[8:1] + 8\x27({3\x27d0, reg_sel});")
'

mutate "the word counter never counts down" agnus8367/agnus_sprdma.sv '
s = s.replace("                    words[n] <= words[n] - 2\x27d1;", "")
'

# ---- the WIDE SPRITE FETCH (FMODE 3..2) ----------------------------------
#
# An AGA sprite is the same sixteen sprite-pixels wide at four times the
# data, and the extra words belong to the slot that was granted. Each of
# these is a machine that fetches the wrong number of words or lets the
# slot go in the middle of a fetch. The control pair is fetched as wide
# as the data too -- a 64-bit list is POS,0,0,0,CTL,0,0,0 -- and each
# register takes the FIRST word of its fetch; a core that fetched them
# one word each took CTL from a padding word.

mutate "the fetch width is ignored at the start of a line" agnus8367/agnus_sprdma.sv '
s = s.replace("""                    // words included.
                    sub[n]   <= words_wide;""",
"""                    // words included.
                    sub[n]   <= 3\x27d1;""")
'

mutate "the control words are one word each" agnus8367/agnus_sprdma.sv '
s = s.replace("""                    // words included.
                    sub[n]   <= words_wide;""",
"""                    // words included.
                    sub[n]   <= next_ctl[n] ? 3\x27d1 : words_wide;""")
'

mutate "the second fetch of a line is one word" agnus8367/agnus_sprdma.sv '
s = s.replace("""                    end else begin
                        sub[n]   <= words_wide;""",
"""                    end else begin
                        sub[n]   <= 3\x27d1;""")
'

mutate "the control word after the first is one word" agnus8367/agnus_sprdma.sv '
s = s.replace("""                    end else begin
                        sub[n]   <= words_wide;""",
"""                    end else begin
                        sub[n]   <= ctl_line[n] ? 3\x27d1 : words_wide;""")
'

mutate "a control register takes every word of its fetch" agnus8367/agnus_sprdma.sv '
s = s.replace("                    if (ctl_line[n] && sub[n] == words_wide) begin",
              "                    if (ctl_line[n]) begin")
'

mutate "a control register takes the last word of its fetch" agnus8367/agnus_sprdma.sv '
s = s.replace("                    if (ctl_line[n] && sub[n] == words_wide) begin",
              "                    if (ctl_line[n] && sub[n] == 3\x27d1) begin")
'

mutate "the padding words of a control fetch are written to Denise" agnus8367/agnus_sprdma.sv '
s = s.replace("            if (ack_any && (unit_head || !ctl_line[ack_n])) begin",
              "            if (ack_any) begin")
'

mutate "only the first word of a data fetch is written to Denise" agnus8367/agnus_sprdma.sv '
s = s.replace("            if (ack_any && (unit_head || !ctl_line[ack_n])) begin",
              "            if (ack_any && unit_head) begin")
'

mutate "a wide fetch counts its words off the register pair instead" agnus8367/agnus_sprdma.sv '
s = s.replace("""                    if (sub[n] > 3\x27d1) begin
                        sub[n] <= sub[n] - 3\x27d1;
                    end else begin""",
"""                    if (1\x27b0) begin
                        sub[n] <= sub[n] - 3\x27d1;
                    end else begin""")
'

mutate "the slot is never held, so the extra words go to other clients" agnus8367/agnus_sprdma.sv '
s = s.replace("    assign dma_more = ack_any & (sub[ack_n] > 3\x27d1);",
              "    assign dma_more = 1\x27b0;")
'

mutate "the slot is held for the last word of a fetch too" agnus8367/agnus_sprdma.sv '
s = s.replace("    assign dma_more = ack_any & (sub[ack_n] > 3\x27d1);",
              "    assign dma_more = ack_any & (sub[ack_n] > 3\x27d0);")
'

mutate "the slot is held whether this sprite was granted or not" agnus8367/agnus_sprdma.sv '
s = s.replace("    assign dma_more = ack_any & (sub[ack_n] > 3\x27d1);",
              "    assign dma_more = (sub[ack_n] > 3\x27d1);")
'

mutate "the hold follows sprite 0 whichever sprite was granted" agnus8367/agnus_sprdma.sv '
s = s.replace("    assign dma_more = ack_any & (sub[ack_n] > 3\x27d1);",
              "    assign dma_more = ack_any & (sub[0] > 3\x27d1);")
'

mutate "a VSTART that arrives during its own line is never seen" agnus8367/agnus_sprdma.sv '
s = s.replace("            else if (vprev == vstart[n] && vprev != vstop[n])", "            else if (1\x27b0)")
'

mutate "a mid-line VSTART starts a sprite whose VSTOP is the same line" agnus8367/agnus_sprdma.sv '
s = s.replace("            else if (vprev == vstart[n] && vprev != vstop[n])", "            else if (vprev == vstart[n])")
'

mutate "SSCAN2 is ignored" agnus8367/agnus_sprdma.sv '
s = s.replace("!(sscan2 && dbl[n] && (vpos[0] != vstart[n][0]))", "1\x27b1")
'

mutate "SSCAN2 doubles every sprite, POS bit 7 or not" agnus8367/agnus_sprdma.sv '
s = s.replace("!(sscan2 && dbl[n] && (vpos[0] != vstart[n][0]))", "!(sscan2 && (vpos[0] != vstart[n][0]))")
'

mutate "SSCAN2 fetches on the wrong parity" agnus8367/agnus_sprdma.sv '
s = s.replace("!(sscan2 && dbl[n] && (vpos[0] != vstart[n][0]))", "!(sscan2 && dbl[n] && (vpos[0] == vstart[n][0]))")
'

mut_summary
