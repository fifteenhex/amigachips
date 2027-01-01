#!/usr/bin/env bash
# mutants-paula_floppy.sh - Paula's disk block.
#
# The first one is the one that matters: DSKLEN's bit 15 must be written
# set TWICE IN A ROW before DMA starts, so one stray write cannot begin
# a disk write and destroy a disk. A recreation that armed on a single
# write would pass every functional test anyone would think to write.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=paula_floppy
MUT_TB=tb/tb_paula_floppy.cpp
MUT_SRC="paula8364/paula_floppy.sv"
MUT_INC="common paula8364"
trap mut_cleanup EXIT
mut_init

# ---- the interlock -----------------------------------------------------

mutate "DSKLEN arms DMA on a SINGLE write" paula8364/paula_floppy.sv '
s = s.replace("            dmaen        <= din[15] & dsklen_en;",
              "            dmaen        <= din[15];")
'

mutate "DSKLEN cannot be disarmed" paula8364/paula_floppy.sv '
s = s.replace("            dmaen        <= din[15] & dsklen_en;",
              "            dmaen        <= dmaen | (din[15] & dsklen_en);")
'

# ---- the sync comparator -----------------------------------------------

mutate "sync compares against a constant, not DSKSYNC" paula8364/paula_floppy.sv '
s = s.replace("                    if ({shifter[14:0], rd_data} == dsksync) begin",
              "                    if ({shifter[14:0], rd_data} == 16\x27h4489) begin")
'

mutate "sync match does not set the word boundary" paula8364/paula_floppy.sv '
s = s.replace("""                        if (wordsync) bit_cnt <= 5\x27d0;
                        else if (!synced) bit_cnt <= 5\x27d0;""", "")
'

mutate "sync compares the PREVIOUS word, one bit late" paula8364/paula_floppy.sv '
s = s.replace("                    if ({shifter[14:0], rd_data} == dsksync) begin",
              "                    if (shifter == dsksync) begin")
'

mutate "WORDSYNC ignored: everything is stored" paula8364/paula_floppy.sv '
s = s.replace("dma_active &&\n                    (!wordsync || synced) &&",
              "dma_active &&\n                    1\x27b1 &&")
'

mutate "no sync interrupt" paula8364/paula_floppy.sv '
s = s.replace("                        int_dsksyn <= 1\x27b1;", "                        int_dsksyn <= 1\x27b0;")
'

# ---- the shifter and word assembly --------------------------------------

mutate "read shifts LSB first" paula8364/paula_floppy.sv '
s = s.replace("                    shifter <= {shifter[14:0], rd_data};",
              "                    shifter <= {rd_data, shifter[15:1]};")
'

mutate "words assembled from 15 bits" paula8364/paula_floppy.sv '
s = s.replace("""                    if (bit_cnt == 5\x27d15) begin
                        bit_cnt <= 5\x27d0;
                        // Store the word, unless WORDSYNC is on and no
                        // sync has been seen yet.""",
"""                    if (bit_cnt == 5\x27d14) begin
                        bit_cnt <= 5\x27d0;
                        // Store the word, unless WORDSYNC is on and no
                        // sync has been seen yet.""")
'

mutate "write shifts LSB first" paula8364/paula_floppy.sv '
s = s.replace("                        shifter <= {shifter[14:0], 1\x27b0};",
              "                        shifter <= {1\x27b0, shifter[15:1]};")
'

mutate "WRDATA takes the wrong end of the shifter" paula8364/paula_floppy.sv '
s = s.replace("    assign wr_data = writing & wr_primed & shifter[15];",
              "    assign wr_data = writing & wr_primed & shifter[0];")
'

mutate "WRDATA driven when not writing" paula8364/paula_floppy.sv '
s = s.replace("    assign wr_data = writing & wr_primed & shifter[15];",
              "    assign wr_data = wr_primed & shifter[15];")
'

mutate "the write gate never opens" paula8364/paula_floppy.sv '
s = s.replace("    assign wr_gate = writing;", "    assign wr_gate = 1\x27b0;")
'

# ---- the length counter ---------------------------------------------------

# "The block never finishes" (the last-word test disabled) became an
# equivalent mutant when a length-zero block learned to finish: the
# counter then runs on to zero and that branch ends the block a clock
# later. A block that ends a word early is the off-by-one that remains.
mutate "the block finishes a word early" paula8364/paula_floppy.sv '
s = s.replace("                if (len_cnt <= 14\x27d1) begin",
              "                if (len_cnt <= 14\x27d2) begin")
'

mutate "DMA is not turned off at the end of a block" paula8364/paula_floppy.sv '
s = s.replace("""        end else if (len_zero_done) begin
            // The block finished: DMA stops but DSKLEN\x27s own bits are
            // left for software to read back.
            dmaen <= 1\x27b0;""",
"""        end else if (1\x27b0) begin
            dmaen <= 1\x27b0;""")
'

mutate "no block-finished interrupt" paula8364/paula_floppy.sv '
s = s.replace("                    int_dskblk    <= 1\x27b1;", "                    int_dskblk    <= 1\x27b0;")
'

# ---- DSKBYTR and ADKCON -----------------------------------------------------

mutate "DSKBYT hardwired set, as in minimig" paula8364/paula_floppy.sv '
s = s.replace("            dout = {byte_ready, dma_active, dsklen_write, word_equal,",
              "            dout = {1\x27b1, dma_active, dsklen_write, word_equal,")
'

mutate "WORDEQUAL hardwired set, as in minimig" paula8364/paula_floppy.sv '
s = s.replace("            dout = {byte_ready, dma_active, dsklen_write, word_equal,",
              "            dout = {byte_ready, dma_active, dsklen_write, 1\x27b1,")
'

mutate "DSKBYT not cleared by reading DSKBYTR" paula8364/paula_floppy.sv '
s = s.replace("""            if (rd_dskbytr_strobe)
                byte_ready <= 1\x27b0;""",
"""            if (1\x27b0)
                byte_ready <= 1\x27b0;""")
'

mutate "DISKWRITE and DMAON swapped in DSKBYTR" paula8364/paula_floppy.sv '
s = s.replace("            dout = {byte_ready, dma_active, dsklen_write, word_equal,",
              "            dout = {byte_ready, dsklen_write, dma_active, word_equal,")
'

mutate "ADKCON write replaces instead of set/clear" paula8364/paula_floppy.sv '
s = s.replace("""            if (din[15])
                adkcon <= adkcon |  din[14:0];
            else
                adkcon <= adkcon & ~din[14:0];""",
"""            adkcon <= din[14:0];""")
'

mutate "ADKCON bit 15 stored and read back" paula8364/paula_floppy.sv '
s = s.replace("            dout = {1\x27b0, adkcon};", "            dout = {1\x27b1, adkcon};")
'

mutate "FAST ignored: one bit rate only" paula8364/paula_floppy.sv '
s = s.replace("    wire  [CW-1:0] bit_top = fastmode ? CW\x27(CCK_PER_BIT_FAST - 1)",
              "    wire  [CW-1:0] bit_top = 1\x27b1 ? CW\x27(CCK_PER_BIT_FAST - 1)")
'

mutate "DSKDAT is not the source for writes" paula8364/paula_floppy.sv '
s = s.replace("shifter <= (wq_n != 3\x27d0) ? wq[wq_r] : dskdat;", "shifter <= (wq_n != 3\x27d0) ? wq[wq_r] : 16\x27d0;")
'

# THE WRITE PATH'S PRIMING. The first word has to be in the shifter when
# the first cell goes by and the last has to reach the wire before the
# block ends. Each of these writes a corrupt track: the first sixteen
# cells stale, every word a word-time late, the last one never written.
mutate "the write queue is never filled" paula8364/paula_floppy.sv '
s = s.replace("wq_n + 3\x27(wq_push) - 3\x27(wq_pop) < 3\x27d4)", "1\x27b0)")
'

mutate "the priming load loses its clock to the cell" paula8364/paula_floppy.sv '
s = s.replace("            if (wr_prime_load) begin",
              "            if (wr_prime_load && !bit_tick) begin")
'

mutate "a write counts words fetched, not words written" paula8364/paula_floppy.sv '
s = s.replace("            else if (dma_active && (dsklen_write ? word_out_done : dma_ack))",
              "            else if (dma_active && dma_ack)")
'

# THE STREAM STARTS WITH THE DATA. Agnus answers in the disk slot, so
# the first word can arrive anywhere in a cell; a core that shifts
# before it has the word, or that lets the cell it landed in finish,
# loses a bit off the front of every track it writes.

mutate "the cell is not restarted with the data" paula8364/paula_floppy.sv '
s = s.replace("""        else if (wr_prime_load)
            bit_div <= \x270;""",
"""        else if (1\x27b0)
            bit_div <= \x270;""")
'

# A SYNC WORD IN THE DATA IS STILL DATA. Every AmigaDOS sector starts
# with two of them, so a core that swallows the second reads every
# sector a word short of where trackdisk expects it.
mutate "a word matching DSKSYNC is never stored" paula8364/paula_floppy.sv '
s = s.replace("rdq_n != 3\x27d4 && 14\x27(rdq_n) < len_cnt;",
              "rdq_n != 3\x27d4 && 14\x27(rdq_n) < len_cnt &&\n                    {shifter[14:0], rd_data} != dsksync;")
'

mutate "the word for memory is the live shifter" paula8364/paula_floppy.sv '
s = s.replace("    assign dma_dout = rdq[rdq_r];", "    assign dma_dout = shifter;")
'

mutate "the read queue is one word deep" paula8364/paula_floppy.sv '
s = s.replace("rdq_n != 3\x27d4 && 14\x27(rdq_n) < len_cnt;", "rdq_n == 3\x27d0 && 14\x27(rdq_n) < len_cnt;")
'

mutate "the queue takes more words than the block wants" paula8364/paula_floppy.sv '
s = s.replace("rdq_n != 3\x27d4 && 14\x27(rdq_n) < len_cnt;", "rdq_n != 3\x27d4;")
'

mutate "the request drops with words still queued" paula8364/paula_floppy.sv '
s = s.replace("                    if (rdq_n != 3\x27d1) dma_req <= 1\x27b1;", "")
'

mutate "a taken word does not leave the queue" paula8364/paula_floppy.sv '
s = s.replace("                    rdq_r <= rdq_r + 2\x27d1;", "")
'

mutate "a block of length zero never finishes" paula8364/paula_floppy.sv '
s = s.replace("            else if (dma_active && len_cnt == 14\x27d0 && !len_zero_done &&", "            else if (1\x27b0 &&")
'

mutate "a length-zero read ignores WORDSYNC" paula8364/paula_floppy.sv '
s = s.replace("                     (dsklen_write || !wordsync || synced)) begin", "                     1\x27b1) begin")
'

mutate "WORDSYNC re-aligns only on the first sync of a block" paula8364/paula_floppy.sv '
s = s.replace("                        if (wordsync) bit_cnt <= 5\x27d0;", "                        if (wordsync && !synced) bit_cnt <= 5\x27d0;")
'

# ---- an abort drops what the old block left queued --------------------

mutate "a DSKLEN abort keeps the stale DMA request" paula8364/paula_floppy.sv '
s = s.replace("            if (wr_dsklen && (!din[15] || !dsklen_en)) dma_req <= 1\x27b0;", "")
'

# ---- a write at Agnus's pace: the queue behind the shifter ------------

mutate "the write queue holds one word" paula8364/paula_floppy.sv '
s = s.replace("wq_n + 3\x27(wq_push) - 3\x27(wq_pop) < 3\x27d4)", "wq_n + 3\x27(wq_push) - 3\x27(wq_pop) < 3\x27d1)")
'

mutate "a sent word stays at the head of the write queue" paula8364/paula_floppy.sv '
s = s.replace("                wq_r <= wq_r + 2\x27d1;", "")
'

mutate "the shifter never takes from the write queue" paula8364/paula_floppy.sv '
s = s.replace("shifter <= (wq_n != 3\x27d0) ? wq[wq_r] : dskdat;", "shifter <= dskdat;")
'

mutate "a write fetches past the end of its block" paula8364/paula_floppy.sv '
s = s.replace("wf_rem - 14\x27(wr_ack) != 14\x27d0 &&", "")
'

mutate "DSKLEN leaves the write queue as it was" paula8364/paula_floppy.sv '
s = s.replace("""                wq_n   <= 3\x27d0;
                wq_w   <= 2\x27d0;
                wq_r   <= 2\x27d0;
""", "")
'

mutate "cells before the first word count as words sent" paula8364/paula_floppy.sv '
s = s.replace("bit_tick & writing & wr_primed & (bit_cnt", "bit_tick & writing & (bit_cnt")
'

mutate "WRDATA carries the shifter before the first word arrives" paula8364/paula_floppy.sv '
s = s.replace("assign wr_data = writing & wr_primed & shifter[15];", "assign wr_data = writing & shifter[15];")
'

mutate "a restart with DSKLEN still armed keeps the last block's sync" paula8364/paula_floppy.sv '
old = "            if (wr_dsklen && din[15]) begin"
assert old in s
s = s.replace(old, "            if (wr_dsklen && din[15] && !dsklen_en) begin")
'

mut_summary
