#!/usr/bin/env bash
# mutants-dmac.sh - SCSI DMA for the A590, A2091 and A3000.
#
# Two of these were real bugs here, both of the kind that produce a disk
# with scrambled data rather than a controller that fails:
#
#   * the FIFO count moved in two separate assignments, so a push and a
#     pop on the same clock lost one of them;
#   * the flush of an odd trailing byte popped a FIFO word that was
#     never there, and the count underflowed into writing the whole FIFO
#     out again, repeatedly.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=dmac
MUT_TB=tb/tb_dmac.cpp
MUT_SRC="dmac/dmac.sv"
MUT_INC="dmac"
trap mut_cleanup EXIT
mut_init

# ---- the register map ----------------------------------------------------

mutate "the A3000 register map is used" dmac/dmac.sv '
s = s.replace("    parameter int A3000 = 0,", "    parameter int A3000 = 1,")
'

mutate "ACR high and low halves swap" dmac/dmac.sv '
s = s.replace("""                if (addr == A_ACR_HI) acr[31:16] <= din;
                if (addr == A_ACR_LO) acr[15:0]  <= din;""",
"""                if (addr == A_ACR_HI) acr[15:0]  <= din;
                if (addr == A_ACR_LO) acr[31:16] <= din;""")
'

mutate "the SCSI chip is reached without /LDS" dmac/dmac.sv '
s = s.replace("""    wire sel_sasr = sel & ~lds_n &
                    ((A3000 != 0) ? (scsi_window & ~addr[1])
                                  : (addr == A_SASR));""",
"""    wire sel_sasr = sel &
                    ((A3000 != 0) ? (scsi_window & ~addr[1])
                                  : (addr == A_SASR));""")
'

mutate "SASR and SCMD are the same register" dmac/dmac.sv '
s = s.replace("    assign scsi_reg  = sel_scmd;", "    assign scsi_reg  = 1\x27b0;")
'

mutate "the SCSI chip is selected all the time" dmac/dmac.sv '
s = s.replace("    assign scsi_cs   = sel_sasr | sel_scmd;", "    assign scsi_cs   = 1\x27b1;")
'

# ---- CNTR ----------------------------------------------------------------

mutate "the CNTR bit positions are the A3000 ones" dmac/dmac.sv '
s = s.replace("    localparam int CNTR_SHIFT = (A3000 != 0) ? 1 : 3;",
              "    localparam int CNTR_SHIFT = 1;")
'

mutate "PREST is a pulse rather than a level" dmac/dmac.sv '
s = s.replace("    assign scsi_res = prest;", "    assign scsi_res = prest & wr_reg;")
'

mutate "PDMD does not gate the transfer" dmac/dmac.sv '
s = s.replace("""    wire can_take = dma_active & pdmd & ~ddir & ~fifo_full;
    wire can_give = dma_active & pdmd &  ddir & out_valid;""",
"""    wire can_take = dma_active & ~ddir & ~fifo_full;
    wire can_give = dma_active &  ddir & out_valid;""")
'

mutate "ST_DMA is not needed to start" dmac/dmac.sv '
s = s.replace("""                if (addr == A_ST_DMA) begin
                    dma_active <= 1\x27b1;""",
"""                if (1\x27b1) begin
                    dma_active <= 1\x27b1;""")
'

mutate "SP_DMA does not stop it" dmac/dmac.sv '
s = s.replace("""                if (addr == A_SP_DMA) begin
                    dma_active <= 1\x27b0;
                end""", "")
'

mutate "DDIR is inverted" dmac/dmac.sv '
s = s.replace("    wire ddir  = cntr[CNTR_SHIFT + 0];", "    wire ddir  = ~cntr[CNTR_SHIFT + 0];")
'

# ---- the data path -------------------------------------------------------

mutate "the bytes go into the wrong halves of the word" dmac/dmac.sv '
s = s.replace("                            fifo[fifo_wr] <= {byte_hold, drq_din};",
              "                            fifo[fifo_wr] <= {drq_din, byte_hold};")
'

mutate "the low byte is offered to the device first" dmac/dmac.sv '
s = s.replace("    assign drq_dout = byte_phase ? out_word[7:0] : out_word[15:8];",
              "    assign drq_dout = byte_phase ? out_word[15:8] : out_word[7:0];")
'

mutate "ACR advances by one instead of two" dmac/dmac.sv '
s = s.replace("                    acr   <= acr + 32\x27d2;", "                    acr   <= acr + 32\x27d1;")
'

mutate "ACR does not advance at all" dmac/dmac.sv '
s = s.replace("                    acr   <= acr + 32\x27d2;", "                    acr   <= acr;")
'

mutate "the FIFO count is updated in two places again" dmac/dmac.sv '
s = s.replace("""            if (fifo_push & ~fifo_pop)
                fifo_count <= fifo_count + 1\x27b1;
            else if (fifo_pop & ~fifo_push)
                fifo_count <= fifo_count - 1\x27b1;""",
"""            if (fifo_push) fifo_count <= fifo_count + 1\x27b1;
            if (fifo_pop)  fifo_count <= fifo_count - 1\x27b1;""")
'

mutate "the trailing byte flush pops a FIFO word that was never there" dmac/dmac.sv '
s = s.replace("""                            req_from_fifo <= 1\x27b0;
                            req_data      <= {byte_hold, 8\x27h00};""",
"""                            req_from_fifo <= 1\x27b1;
                            req_data      <= {byte_hold, 8\x27h00};""")
'

mutate "an odd trailing byte is dropped" dmac/dmac.sv '
s = s.replace("                        if (byte_phase) begin", "                        if (1\x27b0) begin")
'

mutate "the trailing byte is written in the low half" dmac/dmac.sv '
s = s.replace("                            req_data      <= {byte_hold, 8\x27h00};",
              "                            req_data      <= {8\x27h00, byte_hold};")
'

# ---- FLUSH and FE_FLG ----------------------------------------------------

mutate "FE_FLG is just an empty FIFO, not a finished flush" dmac/dmac.sv '
s = s.replace("    wire fe_flg = fifo_empty & ~flushing;", "    wire fe_flg = fifo_empty;")
'

mutate "FLUSH does nothing" dmac/dmac.sv '
s = s.replace("""                if (addr == A_FLUSH) begin""",
"""                if (1\x27b0) begin""")
'

# ---- terminal count and interrupts --------------------------------------

mutate "WTC counts down whether or not TCEN is set" dmac/dmac.sv '
s = s.replace("                    if (tcen && wtc != 32\x27d0) begin",
              "                    if (wtc != 32\x27d0) begin")
'

mutate "the end-of-process interrupt is one word early" dmac/dmac.sv '
s = s.replace("                        if (wtc == 32\x27d1)", "                        if (wtc == 32\x27d2)")
'

mutate "CINT does not clear the end-of-process interrupt" dmac/dmac.sv '
s = s.replace("""                if (addr == A_CINT) begin
                    e_int  <= 1\x27b0;""",
"""                if (addr == A_CINT) begin
                    e_int  <= e_int;""")
'

mutate "CINT clears the SCSI chip\x27s interrupt too" dmac/dmac.sv '
s = s.replace("    wire int_p = scsi_int | e_int | oe_int | ue_int | intx;",
              "    wire int_p = e_int | oe_int | ue_int | intx;")
'

mutate "INTEN does not gate the pin" dmac/dmac.sv '
s = s.replace("    wire int_f = int_p & inten;", "    wire int_f = int_p;")
'

mutate "the interrupt pin is not inverted" dmac/dmac.sv '
s = s.replace("    assign int_n = ~int_f;", "    assign int_n = int_f;")
'

mutate "the XT controller cannot interrupt" dmac/dmac.sv '
s = s.replace("    wire int_p = scsi_int | e_int | oe_int | ue_int | intx;",
              "    wire int_p = scsi_int | e_int | oe_int | ue_int;")
'

mutate "ISTR reports its bits in the wrong places" dmac/dmac.sv '
s = s.replace("""    wire [15:0] istr = {7\x27b0, intx, int_f, scsi_int, e_int, int_p,
                        ue_int, oe_int, ff_flg, fe_flg};""",
"""    wire [15:0] istr = {7\x27b0, intx, int_f, scsi_int, int_p, e_int,
                        ue_int, oe_int, fe_flg, ff_flg};""")
'

mutate "DAWR is ignored: every acknowledgement is one clock" dmac/dmac.sv '
s = s.replace("    assign dack = dack_now | (dack_hold != 16\x27d0);",
              "    assign dack = dack_now;")
'

mutate "the stretched pulse is one clock short" dmac/dmac.sv '
s = s.replace("                                         : dawr * 16\x27(DAWR_UNIT) + 16\x27d1;",
              "                                         : dawr * 16\x27(DAWR_UNIT);")
'

mutate "the stretched pulse is one clock long" dmac/dmac.sv '
s = s.replace("                                         : dawr * 16\x27(DAWR_UNIT) + 16\x27d1;",
              "                                         : dawr * 16\x27(DAWR_UNIT) + 16\x27d2;")
'

mutate "DAWR zero engages the hold after all" dmac/dmac.sv '
s = s.replace("            dack_hold <= (dawr == 16\x27d0) ? 16\x27d0",
              "            dack_hold <= (dawr == 16\x27hFFFF) ? 16\x27d0")
'

mutate "the hold never counts down" dmac/dmac.sv '
s = s.replace("            dack_hold <= dack_hold - 16\x27d1;",
              "            dack_hold <= dack_hold;")
'

mutate "the byte moves on every clock of a wide acknowledgement" dmac/dmac.sv '
s = s.replace("            if (dack_now) begin", "            if (dack) begin")
s = s.replace("    wire fifo_push = dack_now & ~ddir & byte_phase & ~fifo_full;",
              "    wire fifo_push = dack & ~ddir & byte_phase & ~fifo_full;")
'

mutate "a device waiting on a fetch is an under-run (the A3000 write hang)" dmac/dmac.sv '
s = s.replace("            if (dack_now & ddir & ~out_valid)",
              "            if (drq & dma_active & pdmd & ddir & ~out_valid)")
'

mut_summary
