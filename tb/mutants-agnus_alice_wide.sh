#!/usr/bin/env bash
# mutants-agnus_alice_wide.sh - Alice built with WIDE_MEM.
#
# Only what WIDE_MEM adds: the early row, the burst from the latched
# block, and mem_more, the signal that says a fetch wants its next word.
# Each is a way the wide fetch either overruns its slot or hands Agnus a
# word from the wrong place.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_alice
MUT_GFLAGS=-GWIDE_MEM=1
MUT_TB=tb/tb_agnus_alice_wide.cpp
MUT_SRC="agnus8367/agnus_alice.sv agnus8367/agnus_fat.sv agnus8367/agnus8367.sv \
         agnus8367/agnus_beam.sv agnus8367/agnus_copper.sv \
         agnus8367/agnus_blitter.sv agnus8367/agnus_dma.sv \
         agnus8367/agnus_bpldma.sv agnus8367/agnus_ptrdma.sv \
         agnus8367/agnus_sprdma.sv"
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
mut_init

mutate "the row is not presented early: a wide fetch overruns" agnus8367/agnus_fat.sv '
s = s.replace("""                    if (WIDE_MEM != 0) begin
                        // The row goes""", """                    if (1\x27b0) begin
                        // The row goes""")
'

mutate "no burst at all: every word is a full cycle" agnus8367/agnus_fat.sv '
s = s.replace("if (WIDE_MEM != 0 && mem_more && addr_q[2:1] != 2\x27d3) begin",
              "if (1\x27b0) begin")
'

mutate "the burst starts on the word just answered" agnus8367/agnus_fat.sv '
s = s.replace("                    w_ix    <= addr_q[2:1] + 2\x27d1;",
              "                    w_ix    <= addr_q[2:1];")
'

mutate "the burst does not advance through the block" agnus8367/agnus_fat.sv '
s = s.replace("""                if (mem_more && w_ix != 2\x27d3) begin
                    w_ix    <= w_ix + 2\x27d1;""", """                if (mem_more && w_ix != 2\x27d3) begin
                    w_ix    <= w_ix;""")
'

mutate "the block is taken a clock late" agnus8367/agnus_fat.sv '
s = s.replace("                    w_blk   <= mem_din_w;",
              "                    w_blk   <= w_blk;")
'

mutate "the burst words come from the live bus, not the block" agnus8367/agnus_fat.sv '
s = s.replace("                  ? w_blk[16 * (32\x27d3 - 32\x27(w_ix)) +: 16] : mem_din;",
              "                  ? mem_din : mem_din;")
'

mutate "the block words are taken in the wrong order" agnus8367/agnus_fat.sv '
s = s.replace("                  ? w_blk[16 * (32\x27d3 - 32\x27(w_ix)) +: 16] : mem_din;",
              "                  ? w_blk[16 * 32\x27(w_ix) +: 16] : mem_din;")
'

mutate "a burst wraps round its block" agnus8367/agnus_fat.sv '
s = s.replace("if (WIDE_MEM != 0 && mem_more && addr_q[2:1] != 2\x27d3) begin",
              "if (WIDE_MEM != 0 && mem_more) begin")
s = s.replace("                if (mem_more && w_ix != 2\x27d3) begin",
              "                if (mem_more) begin")
'

mutate "mem_more forgets the bitplanes" agnus8367/agnus8367.sv '
s = s.replace("    assign mem_more = (s_bpl & bpl_dma_more) | ((|s_spr) & spr_dma_more);",
              "    assign mem_more = ((|s_spr) & spr_dma_more);")
'

mutate "mem_more forgets the sprites" agnus8367/agnus8367.sv '
s = s.replace("    assign mem_more = (s_bpl & bpl_dma_more) | ((|s_spr) & spr_dma_more);",
              "    assign mem_more = (s_bpl & bpl_dma_more);")
'

# NOT MUTATED, and why: "the burst ignores mem_more and always runs to the
# end of its block" and "mem_more is raised for every client" are both
# EQUIVALENT at this timing. Either one only adds acknowledgements after
# the client that asked has had its last word, and an acknowledgement
# with no client selected is dropped (agnus8367's c_* are clear); the
# burst still ends by clock 7 of the slot, before the next grant can
# arrive. Both were run and survived for exactly that reason.

mutate "a DDFSTOP inside a block rounds down" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [8:0] ddf_lim = ddf_stop + fetch_unit - 9\x27d1;", "    wire [8:0] ddf_lim = ddf_stop;")
'

mutate "the fetch runs a block past an aligned DDFSTOP" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [8:0] ddf_lim = ddf_stop + fetch_unit - 9\x27d1;", "    wire [8:0] ddf_lim = ddf_stop + fetch_unit;")
'

mutate "the hard limit leaves out the block starting on it" agnus8367/agnus_bpldma.sv '
s = s.replace("(block_base <= HARD_DDF_STOP + fetch_unit - 9\x27d1)", "(block_base < HARD_DDF_STOP)")
'

mutate "the fetch unit is the word period, not at least eight clocks" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [3:0] fu_sh      = (unit_sh > 4\x27d3) ? unit_sh : 4\x27d3;",
              "    wire [3:0] fu_sh      = unit_sh;")
'

mutate "super-hires has the hires word period" agnus8367/agnus_bpldma.sv '
s = s.replace("(shres ? 4\x27d1 : hires ? 4\x27d2 : 4\x27d3)", "(hires ? 4\x27d2 : 4\x27d3)")
'

mutate "Agnus does not see SHRES" agnus8367/agnus8367.sv '
s = s.replace("            shres_q <= (ECS != 0) && reg_din[6];", "            shres_q <= 1\x27b0;")
'

mutate "the fetch window is counted in words, not fetches" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [3:0] unit_sh = 4\x27(word_sh) + (shres ? 4\x27d1 : hires ? 4\x27d2 : 4\x27d3);",
              "    wire [3:0] unit_sh = (shres ? 4\x27d1 : hires ? 4\x27d2 : 4\x27d3);")
'

mutate "a full write queue refuses a write even as one leaves" agnus8367/agnus8367.sv '
s = s.replace("                         & ((hq_n != 3\x27d4) | hq_pop);",
              "                         & (hq_n != 3\x27d4);")
'

mutate "a write queue that does not move up" agnus8367/agnus8367.sv '
s = s.replace("                    hq_din[i]  <= hq_din[i + 1];", "                    hq_din[i]  <= hq_din[i];")
'

mut_summary
