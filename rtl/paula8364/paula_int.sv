// paula_int.sv - Paula's interrupt controller: the whole Amiga's
// interrupt system.
//
// Every interrupt in the machine arrives here and leaves as three pins.
// Paula collects fourteen sources, masks them, encodes the highest
// pending one into a 68000 interrupt level, and drives /IPL0../IPL2.
// Nothing else in the Amiga does any part of that -- the CIAs each have
// their own /IRQ, but those are two of the fourteen inputs to this
// block, not a route to the CPU.
//
// REGISTERS (byte offsets in the custom chip space at $DFF000; the RGA
// bus carries bits 8..1, which is what `addr` is here)
//
//   $01C INTENAR  read   the enable register
//   $01E INTREQR  read   the request register
//   $09A INTENA   write  set or clear enable bits
//   $09C INTREQ   write  set or clear request bits
//
// Both writes use the chipset's usual convention: bit 15 is SET/CLR.
// Written with bit 15 set, the 1 bits in 14..0 are SET; written with it
// clear, they are CLEARED. Bits written as 0 are untouched either way,
// so software never has to read-modify-write.
//
// THE BITS, and the 68000 level each maps to
//
//   bit  name     source                                   level
//   ---  -------  ---------------------------------------  -----
//    0   TBE      serial transmit buffer empty               1
//    1   DSKBLK   disk DMA block finished                    1
//    2   SOFT     software interrupt (nothing drives it)     1
//    3   PORTS    CIA-A /IRQ -- keyboard, mouse buttons      2
//    4   COPER    copper (raised by the copper writing here) 3
//    5   VERTB    start of vertical blank, from Agnus        3
//    6   BLIT     blitter finished, from Agnus               3
//    7   AUD0     audio channel 0 wants more data            4
//    8   AUD1                                                4
//    9   AUD2                                                4
//   10   AUD3                                                4
//   11   RBF      serial receive buffer full                  5
//   12   DSKSYN   disk data matched DSKSYNC                   5
//   13   EXTER    CIA-B /IRQ -- the external interrupt        6
//   14   INTEN    master enable (in INTENA), undocumented
//                 request bit (in INTREQ)                     6
//
// LEVEL-HELD VERSUS PULSED SOURCES. This is the part that catches
// people, and it is real hardware behaviour rather than a simplifying
// choice. PORTS, BLIT and EXTER are driven by a LEVEL -- the CIA's /IRQ
// pin stays low until its ICR is read -- and the sources are OR'd into
// INTREQ continuously. So clearing PORTS in INTREQ while CIA-A still
// has an interrupt pending does nothing at all: the bit is set again on
// the next clock. An Amiga interrupt handler has to clear the CIA
// first and INTREQ second, and a core that latched these on an edge
// instead would let software get away with the wrong order and then
// behave differently from the real machine.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module paula_int (
    input  var logic        clk,
    input  var logic        rst,        // synchronous, active high

    // ---- chipset register bus ----
    input  var logic [8:1]  addr,       // RGA bits 8..1
    input  var logic        we,         // register write strobe
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    // Whether this block is answering at all, for the pad layer: a
    // register that reads zero and an address that is not ours look
    // identical in `dout`, and only one of them may drive the bus.
    output var logic        dout_oe,

    // ---- level-held sources ----
    input  var logic        int2,       // CIA-A /IRQ      -> PORTS
    input  var logic        int3,       // blitter done    -> BLIT
    input  var logic        int6,       // CIA-B /IRQ      -> EXTER

    // ---- pulsed sources ----
    input  var logic        vbl,        // -> VERTB
    input  var logic        tbe,        // -> TBE
    input  var logic        rbf,        // -> RBF
    input  var logic        dskblk,     // -> DSKBLK
    input  var logic        dsksyn,     // -> DSKSYN
    input  var logic [3:0]  aud,        // -> AUD0..AUD3

    // ---- outputs ----
    output var logic [2:0]  ipl_n,      // /IPL2../IPL0 to the 68000
    output var logic [3:0]  aud_pending,// AUD3..AUD0 still pending, for
                                        // the audio channels
    output var logic        rbf_mirror  // RBF, for SERDATR bit 14
);

    localparam logic [8:0] A_INTENAR = 9'h01C;
    localparam logic [8:0] A_INTREQR = 9'h01E;
    localparam logic [8:0] A_INTENA  = 9'h09A;
    localparam logic [8:0] A_INTREQ  = 9'h09C;

    wire sel_intenar = (addr == A_INTENAR[8:1]);
    wire sel_intreqr = (addr == A_INTREQR[8:1]);
    wire sel_intena  = (addr == A_INTENA[8:1]);
    wire sel_intreq  = (addr == A_INTREQ[8:1]);

    logic [14:0] intena;
    logic [14:0] intreq;

    // The audio channels need to know whether their own interrupt is
    // still pending: that is what tells a CPU-driven channel whether
    // the CPU has kept up. INTREQ bits 10..7 are AUD3..AUD0.
    assign aud_pending = intreq[10:7];
    assign rbf_mirror  = intreq[11];

    // ---- INTENA ---------------------------------------------------------
    always_ff @(posedge clk) begin
        if (rst) begin
            intena <= 15'd0;
        end else if (we && sel_intena) begin
            if (din[15])
                intena <= intena |  din[14:0];
            else
                intena <= intena & ~din[14:0];
        end
    end

    // ---- INTREQ ---------------------------------------------------------
    //
    // The software write and the hardware sources are combined in one
    // place, with the sources OR'd in AFTER the write has been applied.
    // That ordering is what makes a still-asserted level source
    // impossible to clear, as described above -- and it is also what
    // stops a write losing a source that arrives in the same cycle.
    logic [14:0] after_write;

    always_comb begin
        if (we && sel_intreq) begin
            if (din[15])
                after_write = intreq |  din[14:0];
            else
                after_write = intreq & ~din[14:0];
        end else begin
            after_write = intreq;
        end
    end

    wire [14:0] sources = {
        1'b0,        // 14  no hardware source; software only
        int6,        // 13  EXTER   level
        dsksyn,      // 12  DSKSYN  pulse
        rbf,         // 11  RBF     pulse
        aud[3],      // 10  AUD3    pulse
        aud[2],      //  9
        aud[1],      //  8
        aud[0],      //  7
        int3,        //  6  BLIT    level
        vbl,         //  5  VERTB   pulse
        1'b0,        //  4  COPER   raised by the copper writing INTREQ
        int2,        //  3  PORTS   level
        1'b0,        //  2  SOFT    software only
        dskblk,      //  1  DSKBLK  pulse
        tbe          //  0  TBE     pulse
    };

    always_ff @(posedge clk) begin
        if (rst)
            intreq <= 15'd0;
        else
            intreq <= after_write | sources;
    end

    // ---- reads ----------------------------------------------------------
    //
    // Only the two read addresses answer. Bit 15 reads 0 in both: it is
    // the SET/CLR control on the way in and is not a stored bit.
    always_comb begin
        if (sel_intenar)
            dout = {1'b0, intena};
        else if (sel_intreqr)
            dout = {1'b0, intreq};
        else
            dout = 16'h0000;
    end

    assign dout_oe = sel_intenar | sel_intreqr;

    // ---- priority encoder -----------------------------------------------
    //
    // INTEN (bit 14 of INTENA) is the master enable: with it clear,
    // nothing reaches the CPU at all, however the individual bits are
    // set. Note it gates the OUTPUT only -- requests still latch in
    // INTREQ while interrupts are disabled, which is what lets software
    // disable interrupts, do something, and then find out what happened.
    wire [14:0] pending = intena[14] ? (intreq & intena) : 15'd0;

    logic [2:0] level;

    // Later assignments win, so this resolves to the HIGHEST pending
    // level. Written as six range tests rather than a fifteen-line
    // priority table because the grouping is the thing worth reading.
    always_comb begin
        level = 3'd0;
        if (|pending[2:0])   level = 3'd1;   // TBE, DSKBLK, SOFT
        if ( pending[3])     level = 3'd2;   // PORTS
        if (|pending[6:4])   level = 3'd3;   // COPER, VERTB, BLIT
        if (|pending[10:7])  level = 3'd4;   // AUD0..AUD3
        if (|pending[12:11]) level = 3'd5;   // RBF, DSKSYN
        if (|pending[14:13]) level = 3'd6;   // EXTER, and bit 14
    end

    // Registered, so the three pins never show an intermediate level
    // while the encoder settles. The 68000 samples /IPL asynchronously
    // and latches it over two successive clocks; a glitch to a higher
    // level between two valid ones could be taken as a real interrupt
    // at a level nothing is pending for, which the CPU answers by
    // reading a vector for an interrupt that no longer exists.
    always_ff @(posedge clk) begin
        if (rst)
            ipl_n <= 3'b111;
        else
            ipl_n <= ~level;
    end

endmodule

`default_nettype wire
