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
s = s.replace("""    localparam logic [7:0] A_ST_DMA = (A3000 != 0) ? 8\x27h12 : 8\x27hE0;
    localparam logic [7:0] A_SP_DMA = (A3000 != 0) ? 8\x27h3E : 8\x27hE2;""",
"""    localparam logic [7:0] A_ST_DMA = 8\x27hE0;
    localparam logic [7:0] A_SP_DMA = 8\x27hE2;""")
'

mutate "ISTR keeps its A2091 address" dmac/dmac.sv '
s = s.replace("    localparam logic [7:0] A_ISTR   = (A3000 != 0) ? 8\x27h1E : 8\x27h40;",
              "    localparam logic [7:0] A_ISTR   = 8\x27h40;")
'

mutate "FLUSH and CINT swap" dmac/dmac.sv '
s = s.replace("""    localparam logic [7:0] A_CINT   = (A3000 != 0) ? 8\x27h1A : 8\x27hE4;
    localparam logic [7:0] A_FLUSH  = (A3000 != 0) ? 8\x27h16 : 8\x27hE8;""",
"""    localparam logic [7:0] A_CINT   = (A3000 != 0) ? 8\x27h16 : 8\x27hE8;
    localparam logic [7:0] A_FLUSH  = (A3000 != 0) ? 8\x27h1A : 8\x27hE4;""")
'

mutate "ACR and WTC swap" dmac/dmac.sv '
s = s.replace("""    localparam logic [7:0] A_WTC_HI = (A3000 != 0) ? 8\x27h04 : 8\x27h80;
    localparam logic [7:0] A_WTC_LO = (A3000 != 0) ? 8\x27h06 : 8\x27h82;
    localparam logic [7:0] A_ACR_HI = (A3000 != 0) ? 8\x27h0C : 8\x27h84;
    localparam logic [7:0] A_ACR_LO = (A3000 != 0) ? 8\x27h0E : 8\x27h86;""",
"""    localparam logic [7:0] A_WTC_HI = (A3000 != 0) ? 8\x27h0C : 8\x27h84;
    localparam logic [7:0] A_WTC_LO = (A3000 != 0) ? 8\x27h0E : 8\x27h86;
    localparam logic [7:0] A_ACR_HI = (A3000 != 0) ? 8\x27h04 : 8\x27h80;
    localparam logic [7:0] A_ACR_LO = (A3000 != 0) ? 8\x27h06 : 8\x27h82;""")
'

mutate "the register sits in the bottom half of the bus" dmac/dmac_a3000.sv '
s = s.replace("    assign d_out = {reg_dout, 16\x27h0000};",
              "    assign d_out = {16\x27h0000, reg_dout};")
'

mutate "the register is mirrored onto both halves" dmac/dmac_a3000.sv '
s = s.replace("    assign d_out = {reg_dout, 16\x27h0000};",
              "    assign d_out = {reg_dout, reg_dout};")
'

mutate "a write is taken from the bottom half" dmac/dmac_a3000.sv '
s = s.replace("        .din(d_in[31:16]),", "        .din(d_in[15:0]),")
'

mutate "the port is acknowledged as eight bits" dmac/dmac_a3000.sv '
s = s.replace("    assign dsack_n = acc ? 2\x27b10 : 2\x27b11;",
              "    assign dsack_n = acc ? 2\x27b01 : 2\x27b11;")
'

mutate "the port is acknowledged as thirty-two bits" dmac/dmac_a3000.sv '
s = s.replace("    assign dsack_n = acc ? 2\x27b10 : 2\x27b11;",
              "    assign dsack_n = acc ? 2\x27b00 : 2\x27b11;")
'

mutate "every cycle is acknowledged, ours or not" dmac/dmac_a3000.sv '
s = s.replace("    assign dsack_n = acc ? 2\x27b10 : 2\x27b11;",
              "    assign dsack_n = 2\x27b10;")
'

mutate "/STERM is asserted as well as /DSACK" dmac/dmac_a3000.sv '
s = s.replace("    assign sterm_n = 1\x27b1;", "    assign sterm_n = ~acc;")
'

mutate "the bus is driven on a write too" dmac/dmac_a3000.sv '
s = s.replace("    assign d_oe  = acc & rw;", "    assign d_oe  = acc;")
'

mutate "the bus is driven for another board address" dmac/dmac_a3000.sv '
s = s.replace("    assign d_oe  = acc & rw;", "    assign d_oe  = rw;")
'

mutate "a cycle does not need the data phase" dmac/dmac_a3000.sv '
s = s.replace("    wire acc = cs & ~as_n & ~ds_n;", "    wire acc = cs & ~as_n;")
'

# THE SCSI WINDOW. The A3000's package has A2-A6 and no A1, so the chip
# selects the WD33C93 for the upper half of its window and the board
# wires A1 to that chip's register select. Kickstart writes SASR at $49.
# Each of these is a machine that waits for ever for an interrupt it
# cannot acknowledge.
mutate "the SCSI registers are decoded exactly" dmac/dmac.sv '
s = s.replace("    wire scsi_window = (A3000 != 0) & (addr[7:6] == 2\x27b01) & addr[0];",
              "    wire scsi_window = (A3000 != 0) & (addr == 8\x27h41 | addr == 8\x27h43);")
'

mutate "the window ignores the byte strobe" dmac/dmac.sv '
s = s.replace("    wire scsi_window = (A3000 != 0) & (addr[7:6] == 2\x27b01) & addr[0];",
              "    wire scsi_window = (A3000 != 0) & (addr[7:6] == 2\x27b01);")
'

mutate "SASR and SCMD swap inside the window" dmac/dmac.sv '
s = s.replace("""    wire sel_sasr = sel & ~lds_n &
                    ((A3000 != 0) ? (scsi_window & ~addr[1])
                                  : (addr == A_SASR));
    wire sel_scmd = sel & ~lds_n &
                    ((A3000 != 0) ? (scsi_window &  addr[1])
                                  : (addr == A_SCMD));""",
"""    wire sel_sasr = sel & ~lds_n &
                    ((A3000 != 0) ? (scsi_window &  addr[1])
                                  : (addr == A_SASR));
    wire sel_scmd = sel & ~lds_n &
                    ((A3000 != 0) ? (scsi_window & ~addr[1])
                                  : (addr == A_SCMD));""")
'

mutate "the window swallows the whole upper half" dmac/dmac.sv '
s = s.replace("    wire scsi_window = (A3000 != 0) & (addr[7:6] == 2\x27b01) & addr[0];",
              "    wire scsi_window = (A3000 != 0) & addr[7] & addr[0];")
'

mut_summary
