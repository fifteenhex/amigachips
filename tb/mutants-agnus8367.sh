#!/usr/bin/env bash
# mutants-agnus8367.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus8367
MUT_TB=tb/tb_agnus8367.cpp
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
MUT_SRC="agnus8367/agnus8367.sv agnus8367/agnus_beam.sv \
         agnus8367/agnus_copper.sv agnus8367/agnus_blitter.sv \
         agnus8367/agnus_dma.sv agnus8367/agnus_bpldma.sv \
         agnus8367/agnus_ptrdma.sv"
mut_init

mutate "the sprite engine decides a line on the line before" agnus8367/agnus8367.sv '
s = s.replace(".vpos(vpos[8:0]), .line_start(spr_line_first),",
              ".vpos(vpos[8:0]), .line_start(line_start),")
'

mutate "copper writes do not reach Agnus's own registers" agnus8367/agnus8367.sv '
s = s.replace("    wire        reg_we   = cpu_wr | dma_we;",
              "    wire        reg_we   = cpu_wr | bpl_we | spr_rga_we;")
'

mutate "the register read address follows whoever is writing" agnus8367/agnus8367.sv '
s = s.replace("""    wire [8:1]  reg_addr = cop_we     ? cop_addr
                         : bpl_we     ? bpl_addr
                         : spr_rga_we ? spr_rga_addr
                         : cpu_wr     ? cpu_wa : cpu_addr;""",
"""    wire [8:1]  reg_addr = cpu_we     ? cpu_addr
                         : bpl_we     ? bpl_addr
                         : spr_rga_we ? spr_rga_addr : cop_addr;""")
'

mutate "copper MOVEs are not passed to the chipset" agnus8367/agnus8367.sv '
s = s.replace("    assign rga_we   = cop_we | bpl_we | spr_rga_we;",
              "    assign rga_we   = bpl_we | spr_rga_we;")
'

mutate "bitplane data is not written to BPLxDAT" agnus8367/agnus8367.sv '
s = s.replace("    assign rga_we   = cop_we | bpl_we | spr_rga_we;",
              "    assign rga_we   = cop_we | spr_rga_we;")
'

mutate "bitplane data goes to the wrong BPLxDAT" agnus8367/agnus8367.sv '
s = s.replace("                bpl_addr <= 8\x27(9\x27h110 >> 1) + 8\x27({5\x27b0, fetch_plane});",
              "                bpl_addr <= 8\x27(9\x27h110 >> 1);")
'

mutate "Agnus does not watch BPLCON0 go past" agnus8367/agnus8367.sv '
s = s.replace("        end else if (reg_we && reg_addr == 8\x27(9\x27h100 >> 1)) begin",
              "        end else if (1\x27b0) begin")
'

mutate "VERTB is not raised at the start of a frame" agnus8367/agnus8367.sv '
s = s.replace("    assign int_vertb = frame_start;", "    assign int_vertb = 1\x27b0;")
'

mutate "the memory bus ignores the bitplane grant" agnus8367/agnus8367.sv '
s = s.replace("""        if (s_bpl) begin
            mem_req  = 1\x27b1;
            mem_addr = bpl_dma_addr;""",
"""        if (1\x27b0) begin
            mem_req  = 1\x27b1;
            mem_addr = bpl_dma_addr;""")
'

mutate "the read bus leaves out the beam counters" agnus8367/agnus8367.sv '
s = s.replace("    assign dout = dout_beam | dout_dma;", "    assign dout = dout_dma;")
'

mutate "the read bus leaves out DMACONR" agnus8367/agnus8367.sv '
s = s.replace("    assign dout = dout_beam | dout_dma;", "    assign dout = dout_beam;")
'
# ---- the sprite engine ---------------------------------------------------
#
# Agnus runs the sprites: it walks each one's list in memory and writes
# the words into Denise's registers. Every mutation here produces a
# machine whose sprites are somewhere else, or nowhere.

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

mutate "nothing is written to Denise at all" agnus8367/agnus_sprdma.sv '
s = s.replace("            if (ack_any && (unit_head || !ctl_line[ack_n])) begin",
              "            if (1\x27b0) begin")
'

mutate "the sprite engine asks for no slots" agnus8367/agnus_sprdma.sv '
s = s.replace("            dma_req[n] = (words[n] != 2\x27d0);",
              "            dma_req[n] = 1\x27b0;")
'

# SPREN is checked TWICE -- here and in the slot allocator, which will
# not grant a sprite slot without it -- so a mutation that removes one
# of them cannot fail. Both go, which is the statement that matters:
# with sprite DMA off nothing is fetched and nothing is written,
# however the lists are set up, and that is what lets software take the
# slots back for bitplanes.
mutate "the sprite engine ignores SPREN" agnus8367/agnus_sprdma.sv '
s = s.replace("                    words[n] <= (dma_ena && (next_ctl[n] ||",
              "                    words[n] <= ((next_ctl[n] ||")
' agnus8367/agnus_dma.sv '
s = s.replace("        end else if (is_sprite && spren && spr_req[spr_n]) begin",
              "        end else if (is_sprite && spr_req[spr_n]) begin")
'

mutate "three words a line instead of two" agnus8367/agnus_sprdma.sv '
s = s.replace("                              ? 2\x27d2 : 2\x27d0;",
              "                              ? 2\x27d3 : 2\x27d0;")
'

mutate "VSTART and VSTOP swap" agnus8367/agnus_sprdma.sv '
s = s.replace("""                            vstop[n][7:0] <= dma_din[15:8];
                            vstart[n][8]  <= dma_din[2];
                            vstop[n][8]   <= dma_din[1];""",
"""                            vstart[n][7:0] <= dma_din[15:8];
                            vstop[n][8]    <= dma_din[2];
                            vstart[n][8]   <= dma_din[1];""")
'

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

mutate "vertical blank does not stop the sprites" agnus8367/agnus_sprdma.sv '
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

mutate "a sprite stays on after VSTOP" agnus8367/agnus_sprdma.sv '
s = s.replace("""            else
                next_active[n] = active[n];""",
"""            else
                next_active[n] = 1\x27b1;""")
'

mutate "the sprites all write sprite 0\x27s registers" agnus8367/agnus_sprdma.sv '
s = s.replace("                rga_addr <= A_SPR0POS[8:1] + 8\x27({ack_n, reg_sel});",
              "                rga_addr <= A_SPR0POS[8:1] + 8\x27({3\x27d0, reg_sel});")
'

# ---- which addresses the chip answers ----------------------------------------

mutate "the chip answers every address" agnus8367/agnus8367.sv '
s = s.replace("    assign dout_oe = oe_beam | oe_dma;", "    assign dout_oe = 1\x27b1;")
'

mutate "the chip never answers at all" agnus8367/agnus8367.sv '
s = s.replace("    assign dout_oe = oe_beam | oe_dma;", "    assign dout_oe = 1\x27b0;")
'

mutate "the beam counters are left out of the answer" agnus8367/agnus8367.sv '
s = s.replace("    assign dout_oe = oe_beam | oe_dma;", "    assign dout_oe = oe_dma;")
'

mutate "DMACONR is left out of the answer" agnus8367/agnus8367.sv '
s = s.replace("    assign dout_oe = oe_beam | oe_dma;", "    assign dout_oe = oe_beam;")
'

mutate "the answer is derived from the value, not the decode" agnus8367/agnus8367.sv '
s = s.replace("    assign dout_oe = oe_beam | oe_dma;",
              "    assign dout_oe = (dout != 16\x27h0000);")
'

# Against the addresses and not against `wr_vpos`/`wr_con`, which
# carry `we`: a read sweep would never see those, and a mutation
# nothing can see is reported NOT COVERED -- rightly.
mutate "the beam block answers the write addresses too" agnus8367/agnus_beam.sv '
s = s.replace("    assign dout_oe = sel_vposr | sel_vhposr;",
              "    assign dout_oe = sel_vposr | sel_vhposr | (addr == A_VPOS[8:1]);")
'

mutate "DMACON answers as well as DMACONR" agnus8367/agnus_dma.sv '
s = s.replace("    assign dout_oe = sel_conr;",
              "    assign dout_oe = sel_conr | (addr == A_DMACON[8:1]);")
'

# ---- the hardware fetch limits, on a chip with no BEAMCON0 ---------------
#
# An 8367 has no BEAMCON0, so HARDDIS cannot be set and the limits
# stand. A core that let the register exist anyway would let a program
# on an A500 steal the slots refresh, the disk, the audio and the
# sprites need.

# BOTH GATES AT ONCE, which is the honest shape of this one: the ECS
# test on the harddis output and the ECS test on the register write are
# belt and braces, so removing either alone cannot change anything and
# would be reported as uncovered however good the testbench is. See
# tb/mutate-lib.sh on mutations that have to remove two statements.
mutate "an OCS part has BEAMCON0 and HARDDIS after all" agnus8367/agnus_beam.sv '
s = s.replace("    assign harddis = (ECS != 0) & (harddis_b | varbeamen | varvben);",
              "    assign harddis = (harddis_b | varbeamen | varvben);")
s = s.replace("        end else if (we && ECS != 0) begin",
              "        end else if (we) begin")
'

mutate "the hardware limits are never applied" agnus8367/agnus_bpldma.sv '
s = s.replace("""                          & (hard_start_in | hard_disable)
                          & (hard_stop_in | hard_stop_open)
""", "")
'

mutate "a disk read never writes memory" agnus8367/agnus8367.sv '
s = s.replace("            mem_wr   = dsk_wr;\n            mem_addr = dsk_addr;",
              "            mem_wr   = 1\x27b0;\n            mem_addr = dsk_addr;")
'

mutate "a disk read writes zeros, not Paula\x27s word" agnus8367/agnus8367.sv '
s = s.replace("            mem_dout = dsk_dout;", "            mem_dout = 16\x27d0;")
'

mutate "the disk slot always writes" agnus8367/agnus8367.sv '
s = s.replace("            mem_wr   = dsk_wr;\n            mem_addr = dsk_addr;",
              "            mem_wr   = 1\x27b1;\n            mem_addr = dsk_addr;")
'

mutate "a CPU write in the clock of a DMA write is dropped" agnus8367/agnus8367.sv '
s = s.replace("    wire        hq_push  = cpu_we & (dma_we | (hq_n != 3\x27d0))",
              "    wire        hq_push  = 1\x27b0 & (dma_we | (hq_n != 3\x27d0))")
'

mutate "a CPU write in the clock of a DMA write wins it" agnus8367/agnus8367.sv '
s = s.replace("    wire        cpu_wr   = ~dma_we & ((hq_n != 3\x27d0) | cpu_we);",
              "    wire        cpu_wr   = (hq_n != 3\x27d0) | cpu_we;")
'

mutate "a write offered while one waits overtakes it" agnus8367/agnus8367.sv '
s = s.replace("    wire        hq_push  = cpu_we & (dma_we | (hq_n != 3\x27d0))",
              "    wire        hq_push  = cpu_we & dma_we")
s = s.replace("    wire        cpu_wr   = ~dma_we & ((hq_n != 3\x27d0) | cpu_we);\n    wire [8:1]  cpu_wa   = (hq_n != 3\x27d0) ? hq_addr[0] : cpu_addr;\n    wire [15:0] cpu_wd   = (hq_n != 3\x27d0) ? hq_din[0]  : cpu_din;",
              "    wire        cpu_wr   = ~dma_we & ((hq_n != 3\x27d0) | cpu_we);\n    wire [8:1]  cpu_wa   = cpu_we ? cpu_addr : hq_addr[0];\n    wire [15:0] cpu_wd   = cpu_we ? cpu_din : hq_din[0];")
'

mutate "a waiting write goes in with the offered write\x27s data" agnus8367/agnus8367.sv '
s = s.replace("    wire [15:0] cpu_wd   = (hq_n != 3\x27d0) ? hq_din[0]  : cpu_din;",
              "    wire [15:0] cpu_wd   = cpu_din;")
'

mutate "the blitter's want is not given to the allocator" agnus8367/agnus8367.sv '
old = ".blt_req(blt_dma_req), .blt_want(blt_want),"
assert old in s
s = s.replace(old, ".blt_req(blt_dma_req), .blt_want(1\x27b0),")
'

mut_summary
