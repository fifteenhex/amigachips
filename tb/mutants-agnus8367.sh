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

mutate "copper writes do not reach Agnus's own registers" agnus8367/agnus8367.sv '
s = s.replace("    wire        reg_we   = cpu_we | cop_we | bpl_we;",
              "    wire        reg_we   = cpu_we | bpl_we;")
'

mutate "the register read address follows whoever is writing" agnus8367/agnus8367.sv '
s = s.replace("    wire [8:1]  reg_addr = cop_we ? cop_addr : (bpl_we ? bpl_addr : cpu_addr);",
              "    wire [8:1]  reg_addr = cpu_we ? cpu_addr : (cop_we ? cop_addr : bpl_addr);")
'

mutate "copper MOVEs are not passed to the chipset" agnus8367/agnus8367.sv '
s = s.replace("    assign rga_we   = cop_we | bpl_we;", "    assign rga_we   = bpl_we;")
'

mutate "bitplane data is not written to BPLxDAT" agnus8367/agnus8367.sv '
s = s.replace("    assign rga_we   = cop_we | bpl_we;", "    assign rga_we   = cop_we;")
'

mutate "bitplane data goes to the wrong BPLxDAT" agnus8367/agnus8367.sv '
s = s.replace("                bpl_addr <= 8\x27(9\x27h110 >> 1) + 8\x27({5\x27b0, fetch_plane});",
              "                bpl_addr <= 8\x27(9\x27h110 >> 1);")
'

mutate "Agnus does not watch BPLCON0 go past" agnus8367/agnus8367.sv '
s = s.replace("        else if (reg_we && reg_addr == 8\x27(9\x27h100 >> 1))",
              "        else if (1\x27b0)")
'

mutate "VERTB is not raised at the start of a frame" agnus8367/agnus8367.sv '
s = s.replace("    assign int_vertb = frame_start;", "    assign int_vertb = 1\x27b0;")
'

mutate "the memory bus ignores the bitplane grant" agnus8367/agnus8367.sv '
s = s.replace("""        if (bpl_dma_ack) begin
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
mut_summary
