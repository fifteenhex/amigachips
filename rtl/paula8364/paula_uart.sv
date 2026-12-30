// paula_uart.sv - Paula's serial port.
//
// REGISTERS
//
//   $018 SERDATR  read   status, and the received word
//   $030 SERDAT   write  the word to transmit
//   $032 SERPER   write  bit 15 LONG (9 data bits), bits 14..0 period
//
// The baud rate is one bit every SERPER[14:0] + 1 colour clocks, so on a
// PAL machine 3546895 / (SERPER+1) bits per second. That is why Amiga
// baud rates are the odd numbers they are, and why a PAL machine and an
// NTSC one disagree about what 9600 baud is.
//
// SERDATR:
//   15 OVRUN  a word arrived while the last one was still unread
//   14 RBF    receive buffer full (mirrored from INTREQ -- see below)
//   13 TBE    transmit buffer empty
//   12 TSRE   transmit shift register empty
//   11 RXD    the live state of the RXD pin
//   8..0      the received word
//
// THE TRANSMITTER'S STOP BIT IS SOFTWARE'S JOB. This is the part that
// surprises people. SERDAT is not "the byte to send": the shift register
// shifts RIGHT and transmission ends when it reads zero, so the stop bit
// is whatever highest set bit software put there. To send 8-bit data you
// write $100 | byte; the $100 is the stop bit, and without it the
// transmitter stops as soon as the last 1 bit has gone and the line is
// left in the wrong state. A core that counted bits instead would accept
// a plain byte and then behave differently from the real chip for every
// program that does it properly.
//
// RBF comes from the interrupt controller rather than from here. It is
// INTREQ bit 11, which is why paula_int exports rbf_mirror: the flag is
// cleared by clearing the interrupt, not by reading SERDATR.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module paula_uart (
    input  var logic        clk,
    input  var logic        rst,
    input  var logic        cck,         // colour clock enable

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    output var logic        dout_oe,     // this block is answering

    input  var logic        uartbrk,     // ADKCON bit 11: force TXD low
    input  var logic        rbf_mirror,  // INTREQ bit 11, from paula_int

    output var logic        txint,       // -> INTREQ TBE
    output var logic        rxint,       // -> INTREQ RBF

    output var logic        txd,
    input  var logic        rxd
);

    localparam logic [8:0] A_SERDATR = 9'h018;
    localparam logic [8:0] A_SERDAT  = 9'h030;
    localparam logic [8:0] A_SERPER  = 9'h032;

    wire sel_datr = (addr == A_SERDATR[8:1]);
    wire wr_dat   = we & (addr == A_SERDAT[8:1]);
    wire wr_per   = we & (addr == A_SERPER[8:1]);

    logic [15:0] serper, serdat;
    wire         longmode = serper[15];
    wire [15:0]  bitper   = {1'b0, serper[14:0]} + 16'd1;

    always_ff @(posedge clk) begin
        if (rst) begin
            serper <= 16'd0;
            serdat <= 16'd0;
        end else begin
            if (wr_per) serper <= din;
            if (wr_dat) serdat <= din;
        end
    end

    // ---- RXD synchroniser -------------------------------------------------
    logic rxd_m1, rxd_m2;

    always_ff @(posedge clk) begin
        rxd_m1 <= rxd;
        rxd_m2 <= rxd_m1;
    end

    wire rxds = rxd_m2;

    // ---- transmitter -------------------------------------------------------
    logic [15:0] tx_shift, tx_cnt;
    logic        tx_busy, tx_start_bit;
    logic        tbe, tsre;
    logic        tx_pending;    // SERDAT written, not yet picked up

    always_ff @(posedge clk) begin
        if (rst)
            tx_pending <= 1'b0;
        else if (wr_dat)
            tx_pending <= 1'b1;
        else if (cck && !tx_busy && tx_pending)
            tx_pending <= 1'b0;
    end

    always_ff @(posedge clk) begin
        if (rst) begin
            tx_shift     <= 16'd0;
            tx_cnt       <= 16'd0;
            tx_busy      <= 1'b0;
            tx_start_bit <= 1'b0;
            tbe          <= 1'b1;
            tsre         <= 1'b1;
            txint        <= 1'b0;
        end else begin
            txint <= 1'b0;

            if (cck) begin
                if (!tx_busy) begin
                    if (tx_pending) begin
                        // Start: the start bit goes out first, then the
                        // word shifted right until it is empty.
                        tx_shift     <= serdat;
                        tx_cnt       <= bitper;
                        tx_busy      <= 1'b1;
                        tx_start_bit <= 1'b1;
                        tsre         <= 1'b0;
                        tbe          <= 1'b1;
                        txint        <= 1'b1;   // TBE: send me another
                    end
                end else if (tx_cnt == 16'd1) begin
                    tx_cnt <= bitper;
                    if (tx_start_bit) begin
                        tx_start_bit <= 1'b0;
                    end else if (tx_shift[15:1] == 15'd0) begin
                        // The bit that just went out was the last one:
                        // the highest set bit, the stop bit software
                        // appended (or no bit at all for a zero word).
                        // The line is back at rest and TSRE sets with
                        // that bit's end, not a bit time later: a real
                        // A4000 sends start + nine bits of SERDAT in
                        // 10.1 bit times (acct uart.frame).
                        tx_busy <= 1'b0;
                        tsre    <= 1'b1;
                    end else begin
                        tx_shift <= {1'b0, tx_shift[15:1]};
                    end
                end else begin
                    tx_cnt <= tx_cnt - 16'd1;
                end
            end

            // A SERDAT write fills the buffer: TBE reads 0 until the
            // shifter takes the word (above). Last, so a write in the
            // clock the shifter takes the previous word leaves it 0 --
            // the new word is pending. It used to be set and never
            // cleared, so a polled writer (exec's RawPutChar, Linux's
            // amiserial console) wrote over a word still waiting.
            if (wr_dat) tbe <= 1'b0;
        end
    end

    // Idle high; the start bit and then the shift register's low bit.
    // uartbrk forces a break condition, which is a continuous low.
    always_comb begin
        if (uartbrk)
            txd = 1'b0;
        else if (!tx_busy)
            txd = 1'b1;
        else if (tx_start_bit)
            txd = 1'b0;
        else if (tx_shift == 16'd0)
            txd = 1'b1;
        else
            txd = tx_shift[0];
    end

    // ---- receiver ------------------------------------------------------------
    logic [15:0] rx_cnt;
    logic [8:0]  rx_shift;
    logic [3:0]  rx_bits;
    logic        rx_busy;
    logic [8:0]  rx_data;
    logic        ovrun;
    logic        rx_taken;    // a word completed this clock

    wire [3:0] rx_want = longmode ? 4'd9 : 4'd8;

    // WHERE THE FIRST DATA SAMPLE GOES.
    //
    // Data bit k should be sampled in the middle of its own bit, which
    // is 1.5 bit periods into the frame for bit 0. The start of the
    // frame is not what this module sees, though: RXD goes through two
    // synchroniser flops, so the start bit is noticed two colour clocks
    // after it actually arrived. The wait is therefore 1.5 periods LESS
    // those two clocks.
    //
    // Waiting only half a period -- the obvious thing, and what this
    // did first -- lands the first sample in the middle of the START
    // bit, which is then shifted in as data. Every byte came out shifted
    // up by one with a zero in the bottom, which looks like an endianness
    // problem and is not.
    wire [15:0] rx_first_full = bitper + {1'b0, bitper[15:1]};
    wire [15:0] rx_first = (rx_first_full > 16'd3) ? rx_first_full - 16'd2
                                                  : 16'd1;

    always_ff @(posedge clk) begin
        if (rst) begin
            rx_cnt   <= 16'd0;
            rx_shift <= 9'd0;
            rx_bits  <= 4'd0;
            rx_busy  <= 1'b0;
            rx_data  <= 9'd0;
            rxint    <= 1'b0;
            rx_taken <= 1'b0;
        end else begin
            rxint    <= 1'b0;
            rx_taken <= 1'b0;

            if (cck) begin
                if (!rx_busy) begin
                    // A start bit is RXD low. Wait half a bit period so
                    // every later sample lands in the middle of its bit.
                    if (!rxds) begin
                        rx_busy <= 1'b1;
                        rx_bits <= 4'd0;
                        rx_cnt  <= rx_first;
                    end
                end else if (rx_cnt == 16'd1) begin
                    rx_cnt <= bitper;
                    if (rx_bits == rx_want) begin
                        // The stop bit position: take the word.
                        rx_busy  <= 1'b0;
                        rx_data  <= rx_shift;
                        rxint    <= 1'b1;
                        rx_taken <= 1'b1;
                    end else begin
                        // LSB first, so the word fills from the top.
                        rx_shift <= {rxds, rx_shift[8:1]};
                        rx_bits  <= rx_bits + 4'd1;
                    end
                end else begin
                    rx_cnt <= rx_cnt - 16'd1;
                end
            end

        end
    end

    // ---- OVRUN ---------------------------------------------------------
    //
    // A word arrived while the previous one was still unread, and it
    // stays set until software clears RBF. ONE decision, with the clear
    // first: "software has read it" and "software has not read it" are
    // exact complements, so a set guarded by rbf_mirror AND a clear
    // guarded by its negation is one condition written twice. It used to
    // be written twice, in the same always_ff, and the later assignment
    // silently won -- which made the guard dead logic and meant no
    // mutation of it could ever be observed. See tb/mutants-paula-uart.sh.
    always_ff @(posedge clk) begin
        if (rst)
            ovrun <= 1'b0;
        else if (!rbf_mirror)
            ovrun <= 1'b0;
        else if (rx_taken)
            ovrun <= 1'b1;
    end

    // In 8-bit mode the word filled from bit 8 down, so it sits one bit
    // high; shift it so the byte reads in bits 7..0.
    wire [8:0] rx_aligned = longmode ? rx_data : {1'b0, rx_data[8:1]};

    // ---- reads ----------------------------------------------------------------
    always_comb begin
        if (sel_datr)
            dout = {ovrun, rbf_mirror, tbe, tsre, rxds, 2'b00, rx_aligned};
        else
            dout = 16'h0000;
    end

    assign dout_oe = sel_datr;

endmodule

`default_nettype wire
