#!/usr/bin/env bash
# mutants-agnus_alice.sh - what AGA adds to Agnus.
#
# The one that matters most is the fourth BPU bit: it is BPLCON0 bit 4,
# nowhere near the other three, and a core that reads bits 15..12 as the
# whole field sees "eight planes" as zero and fetches nothing.
#
# Also here: the mutations for the memory-latency stage in agnus8367,
# because this is the testbench that counts the BPLxDAT writes and
# therefore the only one that can tell whether the fetched data ever
# arrives anywhere.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_alice
MUT_TB=tb/tb_agnus_alice.cpp
MUT_SRC="agnus8367/agnus_alice.sv agnus8367/agnus_fat.sv \
         agnus8367/agnus8367.sv \
         agnus8367/agnus_beam.sv agnus8367/agnus_copper.sv \
         agnus8367/agnus_blitter.sv agnus8367/agnus_dma.sv \
         agnus8367/agnus_bpldma.sv agnus8367/agnus_ptrdma.sv"
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
mut_init

# ---- the part itself -----------------------------------------------------

mutate "Alice is built without AGA" agnus8367/agnus_alice.sv '
s = s.replace("        .AGA(1),", "        .AGA(0),")
'

mutate "Alice reports an ECS identification" agnus8367/agnus_alice.sv '
s = s.replace("    parameter logic [6:0] CHIP_ID = 7\x27h22",
              "    parameter logic [6:0] CHIP_ID = 7\x27h20")
'

mutate "Alice has only 1 MB of chip RAM" agnus8367/agnus_alice.sv '
s = s.replace("    parameter int CHIP_RAM_512K = 4,", "    parameter int CHIP_RAM_512K = 2,")
'

# ---- the fourth BPU bit --------------------------------------------------

mutate "the fourth BPU bit is ignored" agnus8367/agnus8367.sv '
s = s.replace("            bpu_q   <= {(AGA != 0) ? reg_din[4] : 1\x27b0, reg_din[14:12]};",
              "            bpu_q   <= {1\x27b0, reg_din[14:12]};")
'

mutate "the fourth BPU bit is taken from the wrong place" agnus8367/agnus8367.sv '
s = s.replace("            bpu_q   <= {(AGA != 0) ? reg_din[4] : 1\x27b0, reg_din[14:12]};",
              "            bpu_q   <= {(AGA != 0) ? reg_din[11] : 1\x27b0, reg_din[14:12]};")
'

mutate "the BPU field is read one bit low" agnus8367/agnus8367.sv '
s = s.replace("            bpu_q   <= {(AGA != 0) ? reg_din[4] : 1\x27b0, reg_din[14:12]};",
              "            bpu_q   <= {(AGA != 0) ? reg_din[4] : 1\x27b0, reg_din[13:11]};")
'

# ---- eight planes --------------------------------------------------------

mutate "only six planes are fetched" agnus8367/agnus8367.sv '
s = s.replace("    agnus_bpldma #(.ECS(ECS), .PLANES((AGA != 0) ? 8 : 6)) u_bpldma (",
              "    agnus_bpldma #(.ECS(ECS), .PLANES(6)) u_bpldma (")
'

mutate "only six pointers are writable" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire       in_ptr  = (ptr_off < 8\x27(2 * PLANES));",
              "    wire       in_ptr  = (ptr_off < 8\x27d12);")
'

mutate "the planes are fetched in ascending order" agnus8367/agnus_bpldma.sv '
s = s.replace("            next_plane <= (bpu == 4\x27d0) ? 3\x27d0 : 3\x27(bpu - 4\x27d1);",
              "            next_plane <= 3\x27d0;")
'

mutate "the modulo misses the top two planes" agnus8367/agnus_bpldma.sv '
s = s.replace("                    if (4\x27(i) < bpu)", "                    if (4\x27(i) < 4\x27d6)")
'

# ---- FMODE's wide fetch --------------------------------------------------

mutate "FMODE does not widen the fetch" agnus8367/agnus_bpldma.sv '
s = s.replace("""            unique case (fmode[1:0])
                2\x27b00: words = 3\x27d1;""",
"""            unique case (fmode[1:0])
                2\x27b00: words = 3\x27d1;
                default: words = 3\x27d1;""").replace("""                2\x27b01: words = 3\x27d2;   // both codes are a 32-bit
                2\x27b10: words = 3\x27d2;   // bitplane fetch
                2\x27b11: words = 3\x27d4;
""", "")
'

mutate "a 64-bit fetch is read as 32-bit" agnus8367/agnus_bpldma.sv '
s = s.replace("                2\x27b11: words = 3\x27d4;", "                2\x27b11: words = 3\x27d2;")
'

mutate "the words of a fetch go to different planes" agnus8367/agnus_bpldma.sv '
s = s.replace("""                if (last_word) begin
                    wcnt       <= 3\x27d0;
                    next_plane <= (next_plane == 3\x27d0) ? 3\x27(bpu - 4\x27d1)
                                                       : next_plane - 3\x27d1;
                end else begin
                    wcnt <= wcnt + 3\x27d1;
                end""",
"""                wcnt       <= last_word ? 3\x27d0 : wcnt + 3\x27d1;
                next_plane <= (next_plane == 3\x27d0) ? 3\x27(bpu - 4\x27d1)
                                                   : next_plane - 3\x27d1;""")
'

mutate "the memory is released part way through a fetch" agnus8367/agnus_bpldma.sv '
s = s.replace("    assign dma_more = ~last_word;", "    assign dma_more = 1\x27b0;")
'

mutate "the memory is never released" agnus8367/agnus_bpldma.sv '
s = s.replace("    assign dma_more = ~last_word;", "    assign dma_more = 1\x27b1;")
'

# NOT MUTATED, AND IT USED TO BE: "a fetch interrupted by the window
# closing never finishes", which qualified the engine's `if (dma_ack)`
# with `display_window`. It stopped being observable when the fetch
# window was corrected to close at the end of DDFSTOP's GROUP rather
# than on DDFSTOP itself (see agnus_bpldma.sv), because a slot is
# granted by its RANK within the group and the ranks that reach the
# group's last colour clock are the seventh and eighth -- so with the
# two to six planes this model can feed, the last slot of the window
# comes several colour clocks before the window shuts and every fetch
# granted inside it finishes inside it.
#
# The configuration that would reach it is EIGHT lores planes with
# 64-bit fetches, where the eighth rank is granted on the window's
# last colour clock. This model cannot run that without reporting
# `mem_overrun`: its memory interface is 16 bits where Alice's is 32,
# so a wide fetch spills into the following slot and the allocator
# grants that slot to the next plane. The bus width is a property of
# the PINS, which this project has deferred -- the same deferral the
# FMODE tests are written around. It is recorded here rather than left
# as an uncovered mutation, which would say the testbench was weak
# when what is missing is the bus.
#
# NOT MUTATED: there is no "keep asking until the fetch finishes" term
# in the request, because the chip level already holds the memory
# selected for the whole of a wide fetch -- `c_bpl & bpl_dma_more` --
# and the two mutations above cover that. A term in the request as well
# would be the same decision twice and no mutation could contradict it.
# The property is tested instead, in tb_agnus_alice.cpp.

mutate "the chip level ignores dma_more" agnus8367/agnus8367.sv '
s = s.replace("            c_bpl <= c_bpl & bpl_dma_more;", "            c_bpl <= 1\x27b0;")
'

mutate "the chip level holds the bitplane client for ever" agnus8367/agnus8367.sv '
s = s.replace("            c_bpl <= c_bpl & bpl_dma_more;", "            c_bpl <= c_bpl;")
'

# ---- FMODE 3..2: the WIDE SPRITE FETCH -----------------------------------
#
# The sprites have their own width field, and every mutation here is a
# machine whose sprites fetch the wrong amount of data: too little and
# three quarters of a wide sprite is missing, too much and the fetch
# runs into the next entry of the sprite list.

mutate "the sprite fetch is always one word" agnus8367/agnus_bpldma.sv '
s = s.replace("""            unique case (fmode[3:2])
                2\x27b00: spr_words = 3\x27d1;""",
"""            unique case (fmode[3:2])
                2\x27b00: spr_words = 3\x27d1;
                default: spr_words = 3\x27d1;""").replace("""                2\x27b01: spr_words = 3\x27d2;   // both codes are a 32-bit
                2\x27b10: spr_words = 3\x27d2;   // sprite fetch
                2\x27b11: spr_words = 3\x27d4;
""", "")
'

mutate "a 64-bit sprite fetch is read as 32-bit" agnus8367/agnus_bpldma.sv '
s = s.replace("                2\x27b11: spr_words = 3\x27d4;",
              "                2\x27b11: spr_words = 3\x27d2;")
'

# The two halves of FMODE are separate fields. A core that took the
# sprite width from the bitplane bits looks right whenever software sets
# both the same -- which is most of the time, and not all of it.
mutate "the sprites take the bitplane width field" agnus8367/agnus_bpldma.sv '
s = s.replace("            unique case (fmode[3:2])", "            unique case (fmode[1:0])")
'

mutate "the chip level does not hold the slot for a wide sprite fetch" agnus8367/agnus8367.sv '
s = s.replace("            c_spr <= spr_dma_more ? c_spr : 8\x27d0;",
              "            c_spr <= 8\x27d0;")
'

mutate "the chip level holds the sprite client for ever" agnus8367/agnus8367.sv '
s = s.replace("            c_spr <= spr_dma_more ? c_spr : 8\x27d0;",
              "            c_spr <= c_spr;")
'

# NOT MUTATED: the grant-cycle branch, `c_spr <= (mem_ack &&
# !spr_dma_more) ? 8\x27d0 : g_spr`. Dropping the `!spr_dma_more` test
# there can only matter for a memory that answers IN THE CYCLE THE SLOT
# IS GRANTED and a sprite fetch that is wider than one word, and no
# build in this project has both: Alice has the wide fetch and a DRAM
# controller that needs several clocks, and the external-memory ECS part
# has a zero-latency testbench memory and no wide fetch at all. The
# equivalent bitplane line has no mutation for the same reason. The
# branch is written the careful way round regardless, because a build
# with both is a parameter change and not a redesign.

# ---- FMODE ---------------------------------------------------------------

mutate "FMODE is not writable" agnus8367/agnus_alice.sv '
s = s.replace("        else if (cpu_we && cpu_addr == A_FMODE[8:1])", "        else if (1\x27b0)")
'

mutate "the fetch does not see FMODE at all" agnus8367/agnus_bpldma.sv '
s = s.replace("                if (PLANES >= 8 && addr == A_FMODE[8:1]) fmode <= din;", "")
'

mutate "FMODE answers at the wrong address" agnus8367/agnus_alice.sv '
s = s.replace("    localparam logic [8:0] A_FMODE = 9\x27h1FC;",
              "    localparam logic [8:0] A_FMODE = 9\x27h1FE;")
'

mutate "FMODE swallows every read" agnus8367/agnus_alice.sv '
s = s.replace("        if (~cpu_we && cpu_addr == A_FMODE[8:1])", "        if (~cpu_we)")
'

# ---- the memory latency stage -------------------------------------------
#
# This is the testbench that counts the BPLxDAT writes, so it is the one
# that can see whether a fetch's data ever arrives.

mutate "the data is captured at the grant, not at the memory answer" agnus8367/agnus8367.sv '
s = s.replace("    assign bpl_dma_ack = s_bpl & mem_ack;", "    assign bpl_dma_ack = s_bpl;")
'

mutate "the grant is not latched, so a late answer finds nobody" agnus8367/agnus8367.sv '
s = s.replace("""    wire       s_bpl = grant_any ? g_bpl : c_bpl;""",
"""    wire       s_bpl = g_bpl;""")
'

mutate "the outstanding request is never cleared" agnus8367/agnus8367.sv '
s = s.replace("        end else if (mem_ack) begin", "        end else if (1\x27b0) begin")
'

mutate "an overrun is not reported" agnus8367/agnus8367.sv '
s = s.replace("    assign mem_overrun = grant_any & cur_any;", "    assign mem_overrun = 1\x27b0;")
'

# NOT MUTATED. Reordering the address mux's arms changes nothing: the
# allocator grants exactly one client per slot, so at most one select is
# ever set and the arms are mutually exclusive. The order is a style
# choice and a mutation of it cannot fail -- which is the test that says
# so.

# ---- BSCAN2 --------------------------------------------------------------

mutate "BSCAN2 does nothing" agnus8367/agnus_bpldma.sv '
s = s.replace("        if ((PLANES >= 8) && fmode[14])",
              "        if (1\x27b0)")
'

mutate "BSCAN2 is always on" agnus8367/agnus_bpldma.sv '
s = s.replace("        if ((PLANES >= 8) && fmode[14])",
              "        if (PLANES >= 8)")
'

mutate "BSCAN2 is the wrong bit of FMODE" agnus8367/agnus_bpldma.sv '
s = s.replace("        if ((PLANES >= 8) && fmode[14])",
              "        if ((PLANES >= 8) && fmode[15])")
'

mutate "BSCAN2 picks its modulo by plane anyway" agnus8367/agnus_bpldma.sv '
s = s.replace("            mod_for = ((diw_vstart[0] ^ vpos[0]) != 1\x27b0) ? mod2 : mod1;",
              "            mod_for = (i % 2 == 0) ? mod1 : mod2;")
'

# ---- FMODE is one more address this part answers at ---------------------------

mutate "FMODE answers without driving the bus" agnus8367/agnus_alice.sv '
s = s.replace("    assign dout_oe = agnus_oe | (~cpu_we & (cpu_addr == A_FMODE[8:1]));",
              "    assign dout_oe = agnus_oe;")
'

mutate "Alice drives the bus for every address" agnus8367/agnus_alice.sv '
s = s.replace("    assign dout_oe = agnus_oe | (~cpu_we & (cpu_addr == A_FMODE[8:1]));",
              "    assign dout_oe = 1\x27b1;")
'

# THE BUG THIS SUITE FOUND, reinjected. Deciding about paging in the
# precharge state instead of a cycle later sees the request that was
# just satisfied still asserted, and pages a second strobe to the
# same column: five for a four-word fetch. Caught by comparing the
# column-strobe count against the unpaged one.
mutate "paging is decided a cycle too early" agnus8367/agnus_fat.sv '
s = s.replace("""                end else if (mem_page) begin
                    // Hold the row and decide next cycle, when the
                    // client'"'"'s next request is real. /RAS stays LOW.
                    dstate <= D_HELD;""",
"""                end else if (page_now) begin
                    addr_q <= wrapped_addr;
                    dstate <= D_COL;
                end else if (mem_page) begin
                    dstate <= D_HELD;""")
'

# And the row must actually be CLOSED when a different one is wanted.
mutate "a held row is never closed for a different row" agnus8367/agnus_fat.sv '
s = s.replace("""                end else if (mem_req || !mem_page) begin""",
"""                end else if (1'"'"'b0) begin""")
'

mutate "BPAGEM is ignored: every word addresses its row" agnus8367/agnus_fat.sv '
s = s.replace("    wire       page_now = mem_page & mem_req & same_row;",
              "    wire       page_now = 1'"'"'b0;")
'

mutate "page mode is on whatever FMODE says" agnus8367/agnus_fat.sv '
s = s.replace("    wire       page_now = mem_page & mem_req & same_row;",
              "    wire       page_now = mem_req & same_row;")
s = s.replace("                end else if (mem_page) begin", "                end else if (1'"'"'b1) begin")
'

mutate "page mode does not check the row" agnus8367/agnus_fat.sv '
s = s.replace("    wire       page_now = mem_page & mem_req & same_row;",
              "    wire       page_now = mem_page & mem_req;")
'

mutate "a paged access skips the column as well as the row" agnus8367/agnus_fat.sv '
s = s.replace("""                if (page_now) begin
                    // Another word in the same row: straight to its
                    // column, which is three states saved out of six.
                    addr_q <= wrapped_addr;
                    dstate <= D_COL;""",
"""                if (page_now) begin
                    addr_q <= wrapped_addr;
                    dstate <= D_CAS;""")
'

# NOT "page mode is granted to the copper too". It is not granted,
# and granting it cannot be observed: the copper fetches ONE word per
# slot, so there is no second word in the same row to page to, and
# whatever takes the next slot may not page and closes the row on its
# way through. The only difference is one cycle more of /RAS being
# low, which no counter here can see. The positive check is in the
# testbench instead -- a copper-only display, where every fetch must
# address its row.

mutate "BPAGEM is read from the bitplane width bits" agnus8367/agnus_bpldma.sv '
s = s.replace("    assign bpagem = (PLANES >= 8) & fmode[15];",
              "    assign bpagem = (PLANES >= 8) & fmode[0];")
'

mutate "BPAGEM is always set" agnus8367/agnus_bpldma.sv '
s = s.replace("    assign bpagem = (PLANES >= 8) & fmode[15];", "    assign bpagem = 1'"'"'b1;")
'

# ---- the fetch window in units of the fetch -------------------------------
#
# The counts these defend are two real screens': an AGA Workbench is
# 44 words a plane and a CD32's animation 48, which is what their
# modulos expect. See tb_agnus_alice.cpp.

mutate "the fetch window is counted in words, not fetches" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [3:0] unit_sh = 4\x27(word_sh) + (hires ? 4\x27d2 : 4\x27d3);",
              "    wire [3:0] unit_sh = (hires ? 4\x27d2 : 4\x27d3);")
'

mutate "a wide fetch gets the extra hires group as well" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [8:0] ddf_extra = (hires && words == 3\x27d1) ? unit_len : 9\x27d0;",
              "    wire [8:0] ddf_extra = hires ? unit_len : 9\x27d0;")
'

mutate "DDFSTOP ends the fetch rather than the last one that started" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire ddf_in = (hpos >= ddf_start) & (unit_base <= ddf_stop + ddf_extra);",
              "    wire ddf_in = (hpos >= ddf_start) & (hpos <= ddf_stop + ddf_extra);")
'

mutate "the hard limit cuts a fetch unit in half" agnus8367/agnus_bpldma.sv '
s = s.replace("""    wire hard_in = (hpos >= HARD_DDF_START)
                 & (unit_base <= HARD_DDF_STOP + ddf_extra);""",
"""    wire hard_in = (hpos >= HARD_DDF_START)
                 & (hpos <= HARD_DDF_STOP + ddf_extra);""")
'

mutate "the units are counted from the line and not the window" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [8:0] unit_off  = hpos - win_start;",
              "    wire [8:0] unit_off  = hpos;")
'

mutate "the allocator is not told how wide a fetch is" agnus8367/agnus_bpldma.sv '
s = s.replace("    assign bpl_words = words;", "    assign bpl_words = 3\x27d1;")
'

mutate "the allocator is not told where the window starts" agnus8367/agnus_bpldma.sv '
s = s.replace("    assign bpl_start = win_start[4:0];", "    assign bpl_start = 5\x27d0;")
'

mut_summary
