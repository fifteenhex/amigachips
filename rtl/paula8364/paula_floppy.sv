// paula_floppy.sv - Paula's disk block: the bit shifter, the sync word
// comparator, the DMA engine, and ADKCON.
//
// PAULA DOES NOT DO MFM. This is worth saying first because the chip is
// usually described as "MFM encode/decode" and it is not: Paula shifts
// RAW BITS to and from the drive, and the MFM encoding and decoding are
// done in software by trackdisk.device. That is exactly why the Amiga
// could read and write other machines' disk formats, why a sector could
// be any length, and why disk copiers and custom loaders were so
// inventive. The only format-aware things in here are the sync word
// comparator and the write precompensation.
//
// REGISTERS
//
//   $008 DSKDATR  read   disk DMA data (early read; used by DMA)
//   $010 ADKCONR  read   ADKCON read-back
//   $01A DSKBYTR  read   status and the latest byte
//   $024 DSKLEN   write  DMA enable, direction, length in words
//   $026 DSKDAT   write  disk DMA data
//   $07E DSKSYNC  write  the word to sync on -- $4489 for MFM
//   $09E ADKCON   write  audio and disk control (SET/CLR, bit 15)
//
// DSKPTH/DSKPTL are not here: every DMA pointer in the machine lives in
// Agnus.
//
// ADKCON
//   15 SET/CLR            10 WORDSYNC   wait for DSKSYNC before storing
//   14 PRECOMP1            9 MSBSYNC    sync on the MSB (GCR disks)
//   13 PRECOMP0            8 FAST       2us bit cells, else 4us
//   12 MFMPREC            7..0         audio modulation, see below
//   11 UARTBRK
//
// Bits 7..0 are the audio period/volume modulation controls
// (USE3PN..USE0P1, USE3VN..USE0V1), and bit 11 is the UART's break.
// ADKCON is shared across three of Paula's blocks, so it lives here --
// where most of it belongs -- and the bits the others need are exported.
//
// THE DSKLEN INTERLOCK. Bit 15 must be written SET TWICE IN A ROW before
// DMA starts. That is a deliberate safety interlock: a single stray
// write to DSKLEN cannot start a disk write and destroy a disk. A
// recreation that armed on one write would be dangerous in a way no
// testbench would notice by itself, so it is tested directly.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module paula_floppy #(
    // Colour clocks per bit cell. A DD Amiga disk uses 2 us cells and
    // the colour clock is 3.546895 MHz (PAL), so 2 us is 7.09 colour
    // clocks and 4 us is 14.19.
    //
    // UNVERIFIED: the real chip's divisor is not documented in anything
    // found so far, and these are the nearest integers to the cell times
    // rather than a transcription. They are parameters so that a figure
    // measured from hardware can replace them without touching the
    // logic.
    parameter int CCK_PER_BIT_FAST = 7,

    // Core clocks per 140 ns, which is the smallest of the four
    // precompensation amounts. ZERO disables the compensator and
    // puts the raw bit stream on the pin -- see the note by
    // `wr_data` below, and doc/paula8364.md for why the amounts
    // are parameters at all.
    parameter int PRECOMP_CLOCKS = 0,
    parameter int CCK_PER_BIT_SLOW = 14
) (
    input  var logic        clk,
    input  var logic        rst,
    input  var logic        cck,

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    output var logic        dout_oe,     // this block is answering

    // ---- the drive ----
    input  var logic        rd_data,     // raw bit stream in
    output var logic        wr_data,     // raw bit stream out
    output var logic        wr_gate,     // 1 while writing

    // ---- DMA, serviced by Agnus in its disk slots ----
    output var logic        dma_req,
    output var logic        dma_wr,      // 1 = Paula wants to WRITE to memory
    output var logic [15:0] dma_dout,    // word for memory (disk read)
    input  var logic [15:0] dma_din,     // word from memory (disk write)
    input  var logic        dma_ack,

    // ---- interrupts ----
    output var logic        int_dskblk,  // the block finished
    output var logic        int_dsksyn,  // DSKSYNC matched

    // ---- ADKCON bits other blocks need ----
    output var logic [14:0] adkcon_out
);

    localparam logic [8:0] A_DSKDATR = 9'h008;
    localparam logic [8:0] A_ADKCONR = 9'h010;
    localparam logic [8:0] A_DSKBYTR = 9'h01A;
    localparam logic [8:0] A_DSKLEN  = 9'h024;
    localparam logic [8:0] A_DSKDAT  = 9'h026;
    localparam logic [8:0] A_DSKSYNC = 9'h07E;
    localparam logic [8:0] A_ADKCON  = 9'h09E;

    wire sel_dskdatr = (addr == A_DSKDATR[8:1]);
    wire sel_adkconr = (addr == A_ADKCONR[8:1]);
    wire sel_dskbytr = (addr == A_DSKBYTR[8:1]);
    wire wr_dsklen   = we & (addr == A_DSKLEN[8:1]);
    wire wr_dskdat   = we & (addr == A_DSKDAT[8:1]);
    wire wr_dsksync  = we & (addr == A_DSKSYNC[8:1]);
    wire wr_adkcon   = we & (addr == A_ADKCON[8:1]);

    logic [14:0] adkcon;
    logic [15:0] dsksync, dskdat;
    // DSKLEN's three fields, kept separately: the length is a counter
    // and storing it twice -- once as written and once as counted -- is
    // two things that can disagree.
    logic        dsklen_en;     // bit 15 as last written
    logic        dsklen_write;  // bit 14: 1 = write to the disk
    logic        dmaen;         // armed by the SECOND set write
    logic        wr_primed;     // the first word of a write has arrived

    wire wordsync = adkcon[10];
    wire fastmode = adkcon[8];

    assign adkcon_out = adkcon;

    // ---- ADKCON ---------------------------------------------------------
    always_ff @(posedge clk) begin
        if (rst)
            adkcon <= 15'd0;
        else if (wr_adkcon) begin
            if (din[15])
                adkcon <= adkcon |  din[14:0];
            else
                adkcon <= adkcon & ~din[14:0];
        end
    end

    // ---- DSKSYNC and DSKDAT -----------------------------------------------
    always_ff @(posedge clk) begin
        if (rst) begin
            // Kickstart 1.3 does not initialise DSKSYNC, so the reset
            // value is visible to software. $4489 is the MFM sync word
            // everything uses.
            dsksync <= 16'h4489;
            dskdat  <= 16'h0000;
        end else begin
            if (wr_dsksync) dsksync <= din;
            // DSKDAT is written by the CPU and, during a disk write, by
            // DMA when Agnus acknowledges the request.
            if (wr_dskdat)              dskdat <= din;
            else if (dma_ack && writing) dskdat <= dma_din;
        end
    end

    // ---- DSKLEN and the double-write interlock -----------------------------
    logic len_zero_done;

    always_ff @(posedge clk) begin
        if (rst) begin
            dsklen_en    <= 1'b0;
            dsklen_write <= 1'b0;
            dmaen        <= 1'b0;
        end else if (wr_dsklen) begin
            dsklen_en    <= din[15];
            dsklen_write <= din[14];
            // DMA is armed only when bit 15 is set AND was already set
            // from the previous write. Writing it clear disarms at once.
            dmaen        <= din[15] & dsklen_en;
        end else if (len_zero_done) begin
            // The block finished: DMA stops but DSKLEN's own bits are
            // left for software to read back.
            dmaen <= 1'b0;
        end
    end

    // The DSKLEN write that STARTS a block, taken from the bus cycle rather
    // than from the registers, because the registers do not hold the new
    // value until the edge this is used on.
    wire wr_start          = wr_dsklen & din[15] & dsklen_en;

    wire dma_active = dmaen & dsklen_en;
    wire writing    = dma_active & dsklen_write;

    // The clock the first word of a write arrives on: the shifter takes
    // it, the bit counter restarts, and so does the cell.
    wire wr_prime_load = ~wr_start & dma_ack & writing & ~wr_primed;

    assign wr_gate = writing;

    // ---- the bit clock -----------------------------------------------------
    localparam int CW = (CCK_PER_BIT_SLOW > CCK_PER_BIT_FAST)
                        ? $clog2(CCK_PER_BIT_SLOW + 1)
                        : $clog2(CCK_PER_BIT_FAST + 1);

    logic [CW-1:0] bit_div;
    wire  [CW-1:0] bit_top = fastmode ? CW'(CCK_PER_BIT_FAST - 1)
                                      : CW'(CCK_PER_BIT_SLOW - 1);

    // THE CELL STARTS WITH THE DATA. When the first word of a write
    // arrives the divider is restarted, so the first bit gets a whole
    // cell rather than whatever was left of the one it landed in --
    // which a drive reads as a runt pulse, and is a bit lost off the
    // front of every track written while Agnus happened to be answering
    // late.
    always_ff @(posedge clk) begin
        if (rst)
            bit_div <= '0;
        else if (wr_prime_load)
            bit_div <= '0;
        else if (cck)
            bit_div <= (bit_div >= bit_top) ? '0 : bit_div + 1'b1;
    end

    wire bit_tick = cck & (bit_div >= bit_top);

    // ---- the shifter --------------------------------------------------------
    //
    // One shifter for both directions, as in the real chip: reads shift
    // in from the drive, writes shift out to it, MSB first.
    logic [15:0] shifter;
    logic [4:0]  bit_cnt;
    logic        synced;        // a DSKSYNC match has been seen
    logic        byte_ready;    // DSKBYT: set every 8 bits, cleared by a
                                // read of DSKBYTR
    logic [7:0]  last_byte;

    wire word_equal = (shifter == dsksync);

    // THE WORDS FOR A WRITE ARE QUEUED TOO. Agnus answers in her disk slots,
    // three together near the start of each line, so a request can wait most
    // of a line -- 64 us -- for one; a word is on the wire for 32 us. One
    // word in DSKDAT behind the shifter gave the request 32 us, and half the
    // time the shifter emptied first and sent the last word again: a track
    // written through Agnus's real slots was every second word doubled
    // (found writing a floppy end to end on the A4000 card testbench). Four
    // words wait here and the request is kept up until they do, which is
    // what the real chip's FIFO is for. The shifter still takes DSKDAT when
    // the queue is empty -- the CPU's own writes of it, and an underrun.
    logic [15:0] wq [4];
    logic [1:0]  wq_w, wq_r;
    logic [2:0]  wq_n;
    logic [13:0] wf_rem;       // words of the block not yet fetched

    // A WRITE'S LENGTH COUNTS WORDS THAT REACHED THE WIRE, not words
    // fetched from memory. Counting fetches ends the block while the
    // last word is still in the shifter and the write gate shuts over
    // the top of it -- see the note by `wr_primed`.
    //
    // A WORD IS ONLY SENT ONCE THERE IS ONE: before the first has arrived
    // (it can be a line away, in Agnus's slot) the cell clock runs, and
    // neither those cells nor what the shifter holds count as words -- they
    // ended the block a word early, and went out in front of the data (the
    // pin is held low until the first word is in, below).
    wire word_out_done = bit_tick & writing & wr_primed & (bit_cnt == 5'd15);
    // a fetched word: the first primes the shifter, the rest wait their turn
    wire wr_ack  = dma_ack & writing;
    wire wq_push = wr_ack & wr_primed;
    wire wq_pop  = word_out_done & (wq_n != 3'd0);

    // A read of DSKBYTR clears DSKBYT. Software polls this register to
    // read a track without DMA.
    wire rd_dskbytr_strobe = sel_dskbytr & ~we;

    // THE WORDS FOR MEMORY ARE QUEUED, not taken from the shifter. A disk
    // word is stored in one of Agnus's three disk slots, which sit
    // together near the start of the line -- so a word can wait most of a
    // line, 64 us, for one, and at 2 us a cell that is two more words
    // arriving behind it. Handing Agnus the live shifter wrote a word slid
    // along by however many cells its slot was late, and one holding
    // register would lose a word whenever two arrived between slots.
    // The real chip has a FIFO for the same reason; this one is four
    // deep, and it never takes more than the block still wants.
    logic [15:0] rdq [4];
    logic [1:0]  rdq_w, rdq_r;
    logic [2:0]  rdq_n;
    assign dma_dout = rdq[rdq_r];
    logic [13:0] len_cnt;      // words of the block still to go

    // A read word goes into the queue on the cell that completes it,
    // unless WORDSYNC is on and no sync has been seen yet -- and never
    // more of them than the block still wants.
    wire rdq_push = bit_tick && !writing && bit_cnt == 5'd15 && dma_active &&
                    (!wordsync || synced) && rdq_n != 3'd4 && 14'(rdq_n) < len_cnt;

    always_ff @(posedge clk) begin
        if (rst) begin
            shifter    <= 16'd0;
            rdq_w      <= 2'd0;
            rdq_r      <= 2'd0;
            rdq_n      <= 3'd0;
            bit_cnt    <= 5'd0;
            synced     <= 1'b0;
            wr_primed  <= 1'b0;
            wq_w       <= 2'd0;
            wq_r       <= 2'd0;
            wq_n       <= 3'd0;
            wf_rem     <= 14'd0;
            byte_ready <= 1'b0;
            last_byte  <= 8'd0;
            int_dsksyn <= 1'b0;
            dma_req    <= 1'b0;
        end else begin
            int_dsksyn <= 1'b0;

            if (rd_dskbytr_strobe)
                byte_ready <= 1'b0;

            // Starting a transfer clears the sync state, so each block
            // has to find its own sync word. EVERY write with bit 15 set
            // does, and not only the first after a write that cleared it:
            // DSKLEN's bits stay set when a block finishes, so a loader
            // that retries with two more DSKLEN writes and no DMA-off in
            // between (Cannon Fodder's, Golden Axe's) is starting with
            // `dsklen_en` still set, and the last block's sync would be
            // taken as the new one's (WinUAE clears dma_enable at each
            // DISK_start whenever WORDSYNC is on).
            if (wr_dsklen && din[15]) begin
                synced  <= 1'b0;
                bit_cnt <= 5'd0;
            end

            // A read word taken leaves the queue; the request stays up
            // while there is another behind it.
            if (dma_ack) begin
                dma_req <= 1'b0;
                if (!writing && rdq_n != 3'd0) begin
                    rdq_r <= rdq_r + 2'd1;
                    if (rdq_n != 3'd1) dma_req <= 1'b1;
                end
            end

            // ---- a write is PRIMED before the head is energised ------------
            //
            // The first word has to be in the shifter when the first
            // cell goes by, and the second has to be in DSKDAT by the
            // time the shifter empties -- so the start of a write
            // fetches one word, and the arrival of that word loads the
            // shifter and fetches the next. Without it the shifter
            // starts empty and the whole stream is one word late: the
            // first sixteen cells are whatever the shifter held, every
            // word reaches the disk a word-time after it should, and
            // the last one never gets there at all, because the length
            // has run out and the write gate has shut. A disk written
            // that way is two words short and sixteen cells of nothing
            // long, which is a corrupt track every time.
            if (wr_start)
                wr_primed <= 1'b0;

            if (bit_tick) begin
                if (writing) begin
                    // ---- write: shift out, MSB first. The word comes
                    // from DSKDAT, which is where DMA puts it and where
                    // software puts it for a non-DMA write.
                    bit_cnt <= bit_cnt + 5'd1;
                    if (bit_cnt == 5'd15) begin
                        bit_cnt <= 5'd0;
                        shifter <= (wq_n != 3'd0) ? wq[wq_r] : dskdat;
                    end else begin
                        shifter <= {shifter[14:0], 1'b0};
                    end
                end else begin
                    // ---- read: shift in from the drive
                    shifter <= {shifter[14:0], rd_data};
                    bit_cnt <= bit_cnt + 5'd1;

                    if (bit_cnt[2:0] == 3'd7) begin
                        byte_ready <= 1'b1;
                        last_byte  <= {shifter[6:0], rd_data};
                    end

                    // STORING AND SYNCING ARE TWO THINGS, and they used
                    // to be one: a word that matched DSKSYNC took the
                    // comparator's branch and so was never stored, even
                    // when the sync had been found long before. Every
                    // AmigaDOS sector begins with the sync word TWICE,
                    // so the second one was swallowed and everything
                    // trackdisk read came out a word short of where it
                    // expected -- which looks like a checksum error on
                    // every sector of every disk.
                    if (bit_cnt == 5'd15) begin
                        bit_cnt <= 5'd0;
                        // Store the word, unless WORDSYNC is on and no
                        // sync has been seen yet.
                        if (rdq_push) begin
                            rdq[rdq_w] <= {shifter[14:0], rd_data};
                            rdq_w      <= rdq_w + 2'd1;
                            dma_req    <= 1'b1;
                        end
                    end

                    // The comparator looks at the word AS IT WILL BE
                    // after this bit, so the match is seen on the bit
                    // that completes the sync word rather than one bit
                    // later. It goes AFTER the store so that its
                    // restart of the word boundary wins the clock they
                    // share: the sync word itself is never stored,
                    // because the store is gated on `synced` and this
                    // is the clock that sets it.
                    if ({shifter[14:0], rd_data} == dsksync) begin
                        int_dsksyn <= 1'b1;
                        synced     <= 1'b1;
                        // Restart the word boundary AFTER the sync word,
                        // on EVERY match and not only the first of a
                        // block (WinUAE). A loader reading several sectors
                        // in one DMA, or a read crossing the end of the
                        // track, would otherwise carry on misaligned from
                        // the second sync. The first sync word itself is
                        // not stored (the store is gated on `synced`); a
                        // later one is stored, as the sector data it is.
                        if (wordsync) bit_cnt <= 5'd0;
                        else if (!synced) bit_cnt <= 5'd0;
                    end
                end
            end

            // THE PRIMING LOAD GOES LAST, so that it beats the cell's
            // own shift in the clock they share. A cell that ticks
            // while the first word is arriving has nothing to shift --
            // the shifter is empty, which is the whole reason for
            // priming -- and letting it win costs the word, which puts
            // the entire stream a word late and loses the last one off
            // the end of the block.
            if (wr_prime_load) begin
                wr_primed <= 1'b1;
                shifter   <= dma_din;
                bit_cnt   <= 5'd0;
            end

            // KEEP THE QUEUE FULL, and never ask for a word past the end of
            // the block, which would fetch somebody else's memory and leave
            // DSKPT one word too far along. The state after this clock: the
            // words still to fetch, those waiting, and whether a request
            // is still out.
            if (writing && !wr_start &&
                wf_rem - 14'(wr_ack) != 14'd0 &&
                !(dma_req && !dma_ack) &&
                wq_n + 3'(wq_push) - 3'(wq_pop) < 3'd4)
                dma_req <= 1'b1;

            // A DSKLEN write that stops a transfer or starts a new one
            // drops the request the old one left for Agnus. Otherwise
            // she grants it at the next disk slot, the old word lands at
            // the NEW DSKPT and is counted against the new length: a
            // loader that aborts on a bad header and restarts at once
            // reads [stale][sync]...
            // The second write of a WRITE block has DSKLEN enabled
            // already, so its own priming request is untouched.
            if (wr_dsklen && (!din[15] || !dsklen_en)) dma_req <= 1'b0;

            // the write queue: a fetched word goes in behind the others, the
            // shifter takes the oldest at a word boundary; any DSKLEN write
            // starts it empty with the block's length to fetch
            if (wq_push) begin
                wq[wq_w] <= dma_din;
                wq_w     <= wq_w + 2'd1;
            end
            if (wq_pop)
                wq_r <= wq_r + 2'd1;
            wq_n   <= wq_n + 3'(wq_push) - 3'(wq_pop);
            wf_rem <= wf_rem - 14'(wr_ack);
            if (wr_dsklen) begin
                wq_n   <= 3'd0;
                wq_w   <= 2'd0;
                wq_r   <= 2'd0;
                wf_rem <= din[13:0];
            end

            // The queue's count, after this clock's push and pop. A new
            // block starts it empty (so the queue needs no flush on an
            // abort: no restart reaches the transfer without one).
            if (wr_dsklen && din[15] && !dsklen_en) begin
                rdq_n <= 3'd0;
                rdq_w <= rdq_r;
            end else
                rdq_n <= rdq_n + 3'(rdq_push)
                       - 3'(dma_ack && !writing && rdq_n != 3'd0);
        end
    end

    assign dma_wr = ~dsklen_write;   // reading a disk writes to memory

    // ---- the length counter -------------------------------------------------
    //
    // Counted in WORDS, decremented as each one is transferred.
    // (len_cnt is declared with the read queue, which uses it first)

    always_ff @(posedge clk) begin
        if (rst) begin
            len_cnt       <= 14'd0;
            len_zero_done <= 1'b0;
            int_dskblk    <= 1'b0;
        end else begin
            len_zero_done <= 1'b0;
            int_dskblk    <= 1'b0;

            if (wr_dsklen)
                len_cnt <= din[13:0];
            else if (dma_active && (dsklen_write ? word_out_done : dma_ack))
            begin
                if (len_cnt <= 14'd1) begin
                    len_cnt       <= 14'd0;
                    len_zero_done <= 1'b1;
                    int_dskblk    <= 1'b1;
                end else begin
                    len_cnt <= len_cnt - 14'd1;
                end
            end
            // A BLOCK OF LENGTH ZERO finishes at once -- or, reading with
            // WORDSYNC, on the sync match -- and moves nothing. WinUAE
            // (DSKLEN, and again at the sync) and minimig both raise
            // DSKBLK for it; Rob Northen Copylock starts its DMA that way
            // and waits for the interrupt, so without it the game hangs.
            else if (dma_active && len_cnt == 14'd0 && !len_zero_done &&
                     (dsklen_write || !wordsync || synced)) begin
                len_zero_done <= 1'b1;
                int_dskblk    <= 1'b1;
            end
        end
    end

    // ---- the drive's write pin -----------------------------------------------
    //
    // WRITE PRECOMPENSATION, ADKCON bits 14..13. This used to be a
    // recorded gap with the reason "it is a sub-bit-cell ANALOGUE
    // timing adjustment, so it has no digital behaviour to model" --
    // whose first half is true and whose second half does not follow.
    // A core clock far faster than a bit cell can express a fraction
    // of a cell as a whole number of clocks, which is what
    // rtl/paula8364/paula_precomp.sv does.
    //
    // PRECOMP_CLOCKS says whether to use it. Zero -- the default --
    // leaves the raw stream on the pin, which is what an emulated
    // drive wants and what every testbench here assumes. Non-zero
    // builds the compensator, for a recreation that writes to real
    // media on inner tracks.
    if (PRECOMP_CLOCKS == 0) begin : g_raw
        assign wr_data = writing & wr_primed & shifter[15];
    end else begin : g_precomp
        paula_precomp #(
            .SHIFT1  (PRECOMP_CLOCKS),
            .SHIFT2  (2 * PRECOMP_CLOCKS),
            .SHIFT3  (4 * PRECOMP_CLOCKS),
            .NOMINAL (8 * PRECOMP_CLOCKS),
            .CELL    (16 * PRECOMP_CLOCKS)
        ) u_precomp (
            .clk     (clk),
            .rst     (rst),
            .cell_en (bit_tick),
            .bit_in  (shifter[15]),
            .precomp (adkcon[14:13]),
            .writing (writing),
            .wr_data (wr_data)
        );
    end

    // ---- reads -----------------------------------------------------------------
    always_comb begin
        if (sel_adkconr)
            dout = {1'b0, adkcon};
        else if (sel_dskbytr)
            // 15 DSKBYT, 14 DMAON, 13 DISKWRITE, 12 WORDEQUAL,
            // 11..8 unused, 7..0 the latest byte.
            dout = {byte_ready, dma_active, dsklen_write, word_equal,
                    4'b0000, last_byte};
        else if (sel_dskdatr)
            dout = shifter;
        else
            dout = 16'h0000;
    end

    assign dout_oe = sel_adkconr | sel_dskbytr | sel_dskdatr;

endmodule

`default_nettype wire
