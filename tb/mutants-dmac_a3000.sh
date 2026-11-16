#!/usr/bin/env bash
# mutants-dmac_a3000.sh - the DMAC as the A3000 wires it.
#
# The data path is mutated by mutants-dmac.sh; what matters here is the
# map and the CNTR bit positions, because the only source for either is
# drivers/scsi/a3000.h and the two maps do not overlap at all.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=dmac_a3000
MUT_TB=tb/tb_dmac_a3000.cpp
MUT_SRC="dmac/dmac_a3000.sv dmac/dmac.sv"
MUT_INC="dmac"
trap mut_cleanup EXIT
mut_init

mutate "the A3000 part is built with the A2091 map" dmac/dmac_a3000.sv '
s = s.replace("    dmac #(.A3000(1)) u_dmac (", "    dmac #(.A3000(0)) u_dmac (")
'

mutate "the CNTR bits stay in the A2091 positions" dmac/dmac.sv '
s = s.replace("    localparam int CNTR_SHIFT = (A3000 != 0) ? 1 : 3;",
              "    localparam int CNTR_SHIFT = 3;")
'

mutate "ST_DMA and SP_DMA keep their A2091 addresses" dmac/dmac.sv '
s = s.replace("""    localparam logic [7:0] A_ST_DMA = (A3000 != 0) ? 8\x27h0E : 8\x27hE0;
    localparam logic [7:0] A_SP_DMA = (A3000 != 0) ? 8\x27h32 : 8\x27hE2;""",
"""    localparam logic [7:0] A_ST_DMA = 8\x27hE0;
    localparam logic [7:0] A_SP_DMA = 8\x27hE2;""")
'

mutate "ISTR keeps its A2091 address" dmac/dmac.sv '
s = s.replace("    localparam logic [7:0] A_ISTR   = (A3000 != 0) ? 8\x27h10 : 8\x27h40;",
              "    localparam logic [7:0] A_ISTR   = 8\x27h40;")
'

mutate "FLUSH and CINT swap" dmac/dmac.sv '
s = s.replace("""    localparam logic [7:0] A_CINT   = (A3000 != 0) ? 8\x27h12 : 8\x27hE4;
    localparam logic [7:0] A_FLUSH  = (A3000 != 0) ? 8\x27h16 : 8\x27hE8;""",
"""    localparam logic [7:0] A_CINT   = (A3000 != 0) ? 8\x27h16 : 8\x27hE8;
    localparam logic [7:0] A_FLUSH  = (A3000 != 0) ? 8\x27h12 : 8\x27hE4;""")
'

mutate "ACR and WTC swap" dmac/dmac.sv '
s = s.replace("""    localparam logic [7:0] A_WTC_HI = (A3000 != 0) ? 8\x27h02 : 8\x27h80;
    localparam logic [7:0] A_WTC_LO = (A3000 != 0) ? 8\x27h04 : 8\x27h82;
    localparam logic [7:0] A_ACR_HI = (A3000 != 0) ? 8\x27h0A : 8\x27h84;
    localparam logic [7:0] A_ACR_LO = (A3000 != 0) ? 8\x27h0C : 8\x27h86;""",
"""    localparam logic [7:0] A_WTC_HI = (A3000 != 0) ? 8\x27h0A : 8\x27h84;
    localparam logic [7:0] A_WTC_LO = (A3000 != 0) ? 8\x27h0C : 8\x27h86;
    localparam logic [7:0] A_ACR_HI = (A3000 != 0) ? 8\x27h02 : 8\x27h80;
    localparam logic [7:0] A_ACR_LO = (A3000 != 0) ? 8\x27h04 : 8\x27h82;""")
'

mut_summary
