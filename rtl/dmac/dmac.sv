// dmac.sv - the DMAC: SCSI DMA for the A590, A2091 and A3000.
//
// Commodore's DMA controller, sitting between a WD33C93 SCSI chip and
// the Amiga bus. The SCSI chip can only hand over one byte at a time on
// request; the Amiga bus wants words and would rather have them in
// bursts. The DMAC is the thing in between: a FIFO, an address counter
// that walks through memory on its own, and the bus mastering to get
// there. Without it the CPU would have to copy every byte, which is
// what the A590's XT side does and why it is so much slower.
//
// REGISTERS. Byte offsets from the board's base address. The two Linux
// drivers for this chip (drivers/scsi/a2091.h and a3000.h) give TWO
// different maps and two different sets of CNTR bit positions, so both
// are here and `A3000` selects between them. See "open questions".
//
//   A2091/A590            A3000
//   --------------------  --------------------
//   $40  ISTR   read      $1E  ISTR   read
//   $42  CNTR   r/w       $0A  CNTR   r/w
//   $80  WTC    r/w (32)  $04  WTC    r/w (32)   word transfer count
//   $84  ACR    r/w (32)  $0C  ACR    r/w (32)   address count
//   $8E  DAWR   write     $02  DAWR   write      DACK width
//   $91  SASR   r/w (8)   $41  SASR   r/w (8)    the WD33C93, both
//   $93  SCMD   r/w (8)   $43  SCMD   r/w (8)    registers
//   $E0  ST_DMA write     $12  ST_DMA write      start
//   $E2  SP_DMA write     $3E  SP_DMA write      stop
//   $E4  CINT   write     $1A  CINT   write      clear interrupt
//   $E8  FLUSH  write     $16  FLUSH  write      empty the FIFO
//
// THE A3000 COLUMN IS COUNTED OUT OF THE STRUCT, not transcribed from
// it, because transcribing it is what went wrong the first time: nine
// of the twelve offsets were too low, by two or four or fourteen, and
// the core and the testbench agreed about every one of them. The
// struct is drivers/scsi/a3000.h and it is padding all the way down:
//
//   pad1[2]   $00  DAWR u16  $02  WTC u32   $04  pad2[2]  $08
//   CNTR u16  $0A  ACR u32   $0C  pad3[2]   $10  ST_DMA   $12
//   pad4[2]   $14  FLUSH     $16  pad5[2]   $18  CINT     $1A
//   pad6[2]   $1C  ISTR      $1E  pad7[30]  $20  SP_DMA   $3E
//   pad8      $40  SASR u8   $41  pad9      $42  SCMD u8  $43
//
// The A2091 column was right, and counting its struct out the same way
// says so: pad1[64] then ISTR $40 and CNTR $42; pad2[60] then WTC $80
// and ACR $84; pad3[6] then DAWR $8E; SASR $91, SCMD $93; pad6[76]
// then ST_DMA $E0, SP_DMA $E2, CINT $E4, pad7[2], FLUSH $E8.
//
// CNTR. The A2091 driver has TCEN at bit 7, PREST 6, PDMD 5, INTEN 4
// and DDIR 3; the A3000 driver has the same five fields at bits 5..1
// with IO_DX at bit 0.
//
//   TCEN   terminal count enable: interrupt when WTC reaches zero
//   PREST  peripheral reset -- resets the SCSI chip
//   PDMD   peripheral DMA mode
//   INTEN  interrupt enable, which gates the board's /INT2
//   DDIR   direction: 1 = memory to device, 0 = device to memory
//   IO_DX  A3000 only
//
// ISTR, the interrupt status register, same in both:
//
//   bit 8  INTX     the A590's XT hard disk controller
//   bit 7  INT_F    the state of the board's interrupt output
//   bit 6  INTS     the SCSI chip's own interrupt
//   bit 5  E_INT    end of process: WTC reached zero with TCEN set
//   bit 4  INT_P    an interrupt is pending
//   bit 3  UE_INT   under-run
//   bit 2  OE_INT   over-run
//   bit 1  FF_FLG   the FIFO is full
//   bit 0  FE_FLG   the FIFO is empty
//
// THE SEQUENCE THE DRIVER USES, which is the specification this follows
// because it is what has to work:
//
//   start:  CNTR = PDMD | INTEN (| DDIR to write)
//           ACR  = the physical address
//           ST_DMA = 1
//
//   stop:   CNTR = PDMD (| DDIR)     -- interrupts off
//           if reading:  FLUSH = 1; wait for ISTR FE_FLG
//           CINT = 1
//           SP_DMA = 1
//           CNTR = PDMD | INTEN
//
// FLUSH AND FE_FLG ARE A HANDSHAKE, and that is the one piece of this
// chip's behaviour the driver positively depends on: it spins on FE_FLG
// after writing FLUSH. A core where FE_FLG is simply "the FIFO happens
// to be empty" rather than "the flush has finished" lets the driver
// through early on the occasions when the FIFO was already empty, and
// the last words of a transfer are then missing from memory -- which
// looks like a disk with a few corrupt blocks rather than a broken
// controller.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module dmac #(
    // 0 = A590/A2091 register map and CNTR bits, 1 = A3000's.
    parameter int A3000 = 0,

    // The real FIFO's depth is not documented anywhere found so far.
    // It only has to be deep enough to cover the bus latency; the
    // behaviour does not otherwise depend on it.
    parameter int FIFO_WORDS = 16,

    // CLOCKS PER UNIT OF DAWR. The register sets the /DACK pulse width
    // "in some unit of the bus clock" that no document on hand states,
    // so the unit is a parameter rather than a guess dressed as a fact.
    //
    // ONE is the natural reading and is harmless as a default: DAWR
    // resets to zero, so a machine that never writes it gets the
    // single-clock pulse this core has always had. The stretch happens
    // only when software asks for it.
    parameter int DAWR_UNIT = 1
) (
    input  var logic         clk,
    input  var logic         rst,

    // ---- the CPU's register accesses ----
    input  var logic         cs,          // the board is selected
    input  var logic         we,
    input  var logic [7:0]   addr,        // byte offset within the board
    input  var logic         uds_n,       // upper data strobe: D15..D8
    input  var logic         lds_n,       // lower: D7..D0
    input  var logic [15:0]  din,
    output var logic [15:0]  dout,

    // ---- bus mastering: where the data goes ----
    output var logic         mem_req,
    output var logic         mem_wr,
    output var logic [23:1]  mem_addr,
    output var logic [15:0]  mem_dout,
    input  var logic [15:0]  mem_din,
    input  var logic         mem_ack,

    // ---- the WD33C93, register side ----
    output var logic         scsi_cs,
    output var logic         scsi_we,
    output var logic         scsi_reg,    // 0 = SASR, 1 = SCMD
    output var logic [7:0]   scsi_dout,
    input  var logic [7:0]   scsi_din,
    input  var logic         scsi_int,    // its /INT pin, active high here
    output var logic         scsi_res,    // PREST: reset the SCSI chip

    // ---- the WD33C93, DMA side ----
    input  var logic         drq,         // it wants a byte moved
    output var logic         dack,
    input  var logic [7:0]   drq_din,     // from the device
    output var logic [7:0]   drq_dout,    // to the device

    // ---- the A590's XT controller ----
    input  var logic         intx,

    // ---- the board's interrupt ----
    output var logic         int_n        // open collector: /INT2
);

    // ---- the register map ---------------------------------------------------
    //
    // Chosen by the parameter, so there is one decode and not two.
    localparam logic [7:0] A_ISTR   = (A3000 != 0) ? 8'h1E : 8'h40;
    localparam logic [7:0] A_CNTR   = (A3000 != 0) ? 8'h0A : 8'h42;
    localparam logic [7:0] A_WTC_HI = (A3000 != 0) ? 8'h04 : 8'h80;
    localparam logic [7:0] A_WTC_LO = (A3000 != 0) ? 8'h06 : 8'h82;
    localparam logic [7:0] A_ACR_HI = (A3000 != 0) ? 8'h0C : 8'h84;
    localparam logic [7:0] A_ACR_LO = (A3000 != 0) ? 8'h0E : 8'h86;
    localparam logic [7:0] A_DAWR   = (A3000 != 0) ? 8'h02 : 8'h8E;
    // The A3000 column here is the CANONICAL address of each -- the one
    // the driver's struct names. That part decodes the window and not
    // the address; see the note by sel_sasr.
    localparam logic [7:0] A_SASR   = (A3000 != 0) ? 8'h41 : 8'h91;
    localparam logic [7:0] A_SCMD   = (A3000 != 0) ? 8'h43 : 8'h93;
    localparam logic [7:0] A_ST_DMA = (A3000 != 0) ? 8'h12 : 8'hE0;
    localparam logic [7:0] A_SP_DMA = (A3000 != 0) ? 8'h3E : 8'hE2;
    localparam logic [7:0] A_CINT   = (A3000 != 0) ? 8'h1A : 8'hE4;
    localparam logic [7:0] A_FLUSH  = (A3000 != 0) ? 8'h16 : 8'hE8;

    // CNTR's bits move with the map, which is the part nothing on hand
    // explains -- see "open questions" in doc/dmac.md.
    localparam int CNTR_SHIFT = (A3000 != 0) ? 1 : 3;

    wire sel = cs;

    wire sel_istr   = sel & (addr == A_ISTR);
    wire sel_cntr   = sel & (addr == A_CNTR);
    wire sel_wtc_hi = sel & (addr == A_WTC_HI);
    wire sel_wtc_lo = sel & (addr == A_WTC_LO);
    wire sel_acr_hi = sel & (addr == A_ACR_HI);
    wire sel_acr_lo = sel & (addr == A_ACR_LO);

    // The WD33C93's two registers are BYTE wide and at ODD addresses,
    // so they live on the low half of a 16-bit bus and an access to
    // them has /LDS low. That is not decoration: a word access that
    // strobes both halves is addressing something else, and a core
    // that ignores the strobes would hand the SCSI chip the high byte
    // of an unrelated word.
    //
    // AND THE A3000'S PART DECODES THEM PARTIALLY, which is the pin
    // table's doing rather than a convenience: its package has A2-A6
    // and NO A1 (rtl/dmac/dmac_pins.sv, 84 of 84 pins). It cannot tell
    // $41 from $43. What it has is /CSS, /IOR and /IOW -- it selects
    // the SCSI chip for the upper half of its window and the BOARD
    // wires A1 to that chip's own register select. So every odd
    // address from $41 to $7F reaches one of the two registers,
    // and Kickstart's scsi.device uses that: it writes SASR at $49
    // and its interrupt handler reads it there. A decode of $41
    // exactly answers nothing the ROM asks, and the machine hangs
    // waiting for an interrupt that cannot be acknowledged.
    //
    // `addr[1]` below is the board's wire and `addr[0]` the byte
    // strobe; neither is a pin of this package, and both are the
    // model's way of saying what the board does with them.
    wire scsi_window = (A3000 != 0) & (addr[7:6] == 2'b01) & addr[0];

    wire sel_sasr = sel & ~lds_n &
                    ((A3000 != 0) ? (scsi_window & ~addr[1])
                                  : (addr == A_SASR));
    wire sel_scmd = sel & ~lds_n &
                    ((A3000 != 0) ? (scsi_window &  addr[1])
                                  : (addr == A_SCMD));

    assign scsi_cs   = sel_sasr | sel_scmd;
    assign scsi_we   = (sel_sasr | sel_scmd) & we;
    assign scsi_reg  = sel_scmd;
    assign scsi_dout = din[7:0];

    // Every other register is 16 or 32 bits wide and lives on both
    // halves, so a register write needs both strobes. The CPU writes
    // them as words -- the drivers do, and the chip is wired for it.
    wire wr_reg = sel & we & ~uds_n & ~lds_n;

    // ---- the registers -------------------------------------------------------
    logic [15:0] cntr;
    logic [31:0] wtc;
    logic [31:0] acr;
    logic [15:0] dawr;

    wire tcen  = cntr[CNTR_SHIFT + 4];
    wire prest = cntr[CNTR_SHIFT + 3];
    wire pdmd  = cntr[CNTR_SHIFT + 2];
    wire inten = cntr[CNTR_SHIFT + 1];
    wire ddir  = cntr[CNTR_SHIFT + 0];

    // PREST resets the SCSI chip for as long as it is set. It is not a
    // pulse: the driver sets it, waits, and clears it.
    assign scsi_res = prest;

    // ---- the FIFO -------------------------------------------------------------
    //
    // Words, because that is what the bus moves. The SCSI side packs
    // and unpacks bytes around it.
    localparam int AW = $clog2(FIFO_WORDS);

    logic [15:0]   fifo [FIFO_WORDS];
    logic [AW:0]   fifo_count;
    logic [AW-1:0] fifo_rd, fifo_wr;

    wire fifo_empty = (fifo_count == 0);
    wire fifo_full  = (fifo_count == (AW+1)'(FIFO_WORDS));

    // ---- the DMA engine -------------------------------------------------------
    logic dma_active;
    logic flushing;           // a FLUSH is in progress
    logic e_int, oe_int, ue_int;

    // The byte-packing side. A device-to-memory transfer takes two
    // bytes and makes a word; memory-to-device splits a word.
    logic        byte_phase;  // 0 = first (high) byte of the word
    logic [7:0]  byte_hold;
    logic [15:0] out_word;
    logic        out_valid;

    // One access at a time: mem_req goes up and stays up until the
    // memory acknowledges.
    logic        req_q;
    logic        req_wr;
    logic        req_from_fifo;  // this write is a FIFO word, so the
                                 // acknowledgement pops one
    logic [15:0] req_data;

    assign mem_req  = req_q;
    assign mem_wr   = req_wr;
    assign mem_dout = req_data;
    assign mem_addr = acr[23:1];

    // DACK answers DRQ. The BYTE MOVES on its first clock, and DAWR
    // then holds it asserted for longer.
    wire can_take = dma_active & pdmd & ~ddir & ~fifo_full;
    wire can_give = dma_active & pdmd &  ddir & out_valid;
    wire dack_now = drq & (can_take | can_give);

    // ---- DAWR: how wide /DACK is ---------------------------------------------
    //
    // The register sets the width of the acknowledgement pulse, and a
    // slower peripheral needs a longer one. This core used to store it
    // and act on nothing, on the grounds that a pulse width is "a
    // timing property rather than a behaviour" -- which is the same
    // argument Paula's write precompensation was excused with, and no
    // better here: a clock is a clock, and holding a signal for N of
    // them is as expressible as holding it for one.
    //
    // THE UNIT IS A PARAMETER, because that is the part no document on
    // hand gives. DAWR's value times DAWR_UNIT is the extra clocks;
    // zero means the single-clock pulse this core always had, which is
    // what every existing test expects.
    //
    // The byte still moves on the FIRST clock. A peripheral that saw
    // the data move again on each clock of a wide acknowledgement would
    // transfer the same byte several times, which is why `dack_now` and
    // not `dack` is what the FIFO is driven from below.
    logic [15:0] dack_hold;

    always_ff @(posedge clk) begin
        if (rst)
            dack_hold <= 16'd0;
        else if (dack_now)
            // DAWR ZERO ENGAGES NOTHING, which matters more than it
            // looks: with the hold loaded even to one, the
            // acknowledgement outlasts the request by a clock and
            // anything watching `dack` to decide when to hand over the
            // next byte sees an extra one. So a machine that never
            // writes DAWR gets exactly the single-clock pulse this
            // core always had, bit for bit.
            //
            // Otherwise, plus one: the clock that loads this counter is
            // also the clock the acknowledgement is already asserted
            // on, so the counter has to OUTLAST it rather than count
            // it. A pulse one clock short of what DAWR asked for is
            // exactly what a slow peripheral would notice.
            dack_hold <= (dawr == 16'd0) ? 16'd0
                                         : dawr * 16'(DAWR_UNIT) + 16'd1;
        else if (dack_hold != 16'd0)
            dack_hold <= dack_hold - 16'd1;
    end

    assign dack = dack_now | (dack_hold != 16'd0);

    assign drq_dout = byte_phase ? out_word[7:0] : out_word[15:8];

    // A PUSH and a POP can land on the same clock -- the device hands
    // over a byte while the memory acknowledges a word -- and they are
    // one register between them. Written as two separate assignments
    // the later one wins and the other movement is simply lost, which
    // shows up as a transfer that is short by about half. So the count
    // is decided ONCE from both.
    wire fifo_push = dack_now & ~ddir & byte_phase & ~fifo_full;
    wire fifo_pop  = req_q & mem_ack & req_wr & req_from_fifo;

    always_ff @(posedge clk) begin
        if (rst) begin
            cntr       <= 16'd0;
            wtc        <= 32'd0;
            acr        <= 32'd0;
            dawr       <= 16'd0;
            dma_active <= 1'b0;
            flushing   <= 1'b0;
            e_int      <= 1'b0;
            oe_int     <= 1'b0;
            ue_int     <= 1'b0;
            fifo_count <= '0;
            fifo_rd    <= '0;
            fifo_wr    <= '0;
            byte_phase <= 1'b0;
            byte_hold  <= 8'd0;
            out_word   <= 16'd0;
            out_valid  <= 1'b0;
            req_q         <= 1'b0;
            req_wr        <= 1'b0;
            req_from_fifo <= 1'b0;
            req_data      <= 16'd0;
        end else begin
            // ---- register writes ------------------------------------------
            if (wr_reg) begin
                if (addr == A_CNTR)   cntr <= din;
                if (addr == A_DAWR)   dawr <= din;
                if (addr == A_WTC_HI) wtc[31:16] <= din;
                if (addr == A_WTC_LO) wtc[15:0]  <= din;
                if (addr == A_ACR_HI) acr[31:16] <= din;
                if (addr == A_ACR_LO) acr[15:0]  <= din;

                // The four strobe registers. A write of any value does
                // it: the driver writes 1, but the chip does not look.
                if (addr == A_ST_DMA) begin
                    dma_active <= 1'b1;
                    byte_phase <= 1'b0;
                    out_valid  <= 1'b0;
                end
                if (addr == A_SP_DMA) begin
                    dma_active <= 1'b0;
                end
                if (addr == A_CINT) begin
                    e_int  <= 1'b0;
                    oe_int <= 1'b0;
                    ue_int <= 1'b0;
                end
                if (addr == A_FLUSH) begin
                    // FLUSH is not "empty the FIFO now" -- it is "write
                    // what is in the FIFO out to memory and tell me
                    // when you are done", and FE_FLG is the answer.
                    flushing <= 1'b1;
                end
            end

            // ---- the SCSI side: one byte per DACK ---------------------------
            if (dack_now) begin
                if (~ddir) begin
                    // Device to memory. The high byte comes first --
                    // this is a big-endian machine and a word in memory
                    // is the first byte in its top half.
                    if (~byte_phase) begin
                        byte_hold  <= drq_din;
                        byte_phase <= 1'b1;
                    end else begin
                        byte_phase <= 1'b0;
                        if (!fifo_full) begin
                            fifo[fifo_wr] <= {byte_hold, drq_din};
                            fifo_wr       <= fifo_wr + 1'b1;
                        end else begin
                            // Nowhere to put it: an over-run, which is
                            // what OE_INT is for.
                            oe_int <= 1'b1;
                        end
                    end
                end else begin
                    // Memory to device.
                    if (~byte_phase) begin
                        byte_phase <= 1'b1;
                    end else begin
                        byte_phase <= 1'b0;
                        out_valid  <= 1'b0;
                    end
                end
            end

            // An under-run is a byte GIVEN that was not there, the mirror
            // of the over-run above -- and like it, DACK is withheld
            // until there is a word (can_give), so it cannot happen here.
            // It used to be "DRQ up while the next word is still being
            // fetched", which is every memory-to-device transfer: the
            // SCSI chip raises DRQ the moment it wants a byte, and the
            // fetch takes a memory cycle. That made UE_INT, and so INT_P
            // and the board's /INT2, rise on every write; Kickstart's
            // interrupt server finds no INTS, does not claim it, and the
            // CPU never leaves level 2 -- every scsi.device WRITE hung
            // (found on the A3000 on a card, smol68k).
            if (dack_now & ddir & ~out_valid)
                ue_int <= 1'b1;

            // ---- the FIFO count, decided once ------------------------------
            if (fifo_push & ~fifo_pop)
                fifo_count <= fifo_count + 1'b1;
            else if (fifo_pop & ~fifo_push)
                fifo_count <= fifo_count - 1'b1;

            // ---- the memory side -------------------------------------------
            if (req_q) begin
                if (mem_ack) begin
                    req_q <= 1'b0;
                    acr   <= acr + 32'd2;
                    if (tcen && wtc != 32'd0) begin
                        wtc <= wtc - 32'd1;
                        if (wtc == 32'd1)
                            e_int <= 1'b1;
                    end
                    if (req_from_fifo) begin
                        // A word left the FIFO.
                        fifo_rd <= fifo_rd + 1'b1;
                    end
                    if (!req_wr) begin
                        out_word  <= mem_din;
                        out_valid <= 1'b1;
                    end
                end
            end else begin
                if (~ddir) begin
                    // Device to memory: write whenever there is a word
                    // to write, whether or not a flush asked for it.
                    if (!fifo_empty) begin
                        req_q         <= 1'b1;
                        req_wr        <= 1'b1;
                        req_from_fifo <= 1'b1;
                        req_data      <= fifo[fifo_rd];
                    end else if (flushing) begin
                        // Nothing left, so the flush is finished. An
                        // odd trailing byte is written with its low
                        // half undefined on the real chip; here it is
                        // zero, and the SCSI chip's own count is what
                        // tells software how much was real.
                        if (byte_phase) begin
                            // NOT from the FIFO: the acknowledgement
                            // must not pop a word that was never
                            // there. It did once, and the count
                            // underflowed into writing the whole FIFO
                            // out again, over and over.
                            req_q         <= 1'b1;
                            req_wr        <= 1'b1;
                            req_from_fifo <= 1'b0;
                            req_data      <= {byte_hold, 8'h00};
                            byte_phase    <= 1'b0;
                        end else begin
                            flushing <= 1'b0;
                        end
                    end
                end else begin
                    // Memory to device: keep a word ready.
                    if (dma_active && pdmd && !out_valid) begin
                        req_q         <= 1'b1;
                        req_wr        <= 1'b0;
                        req_from_fifo <= 1'b0;
                    end
                    if (flushing)
                        flushing <= 1'b0;   // nothing to flush this way
                end
            end
        end
    end

    // ---- ISTR ------------------------------------------------------------------
    //
    // FE_FLG is the flush handshake's answer, so it is "empty AND not
    // flushing" rather than just "empty".
    wire fe_flg = fifo_empty & ~flushing;
    wire ff_flg = fifo_full;

    // An interrupt is pending if any source is up. INT_F is the state
    // of the pin, so it is the pending state gated by INTEN -- which is
    // why the driver can test either and get a sensible answer.
    wire int_p = scsi_int | e_int | oe_int | ue_int | intx;
    wire int_f = int_p & inten;

    assign int_n = ~int_f;

    wire [15:0] istr = {7'b0, intx, int_f, scsi_int, e_int, int_p,
                        ue_int, oe_int, ff_flg, fe_flg};

    always_comb begin
        if (sel_istr)
            dout = istr;
        else if (sel_cntr)
            dout = cntr;
        else if (sel_wtc_hi)
            dout = wtc[31:16];
        else if (sel_wtc_lo)
            dout = wtc[15:0];
        else if (sel_acr_hi)
            dout = acr[31:16];
        else if (sel_acr_lo)
            dout = acr[15:0];
        else if (sel_sasr | sel_scmd)
            dout = {8'h00, scsi_din};
        else
            dout = 16'h0000;
    end

endmodule

`default_nettype wire
