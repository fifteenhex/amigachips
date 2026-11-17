// paula8364.sv - Paula: ports, audio, UART, interrupts.
//
// The five blocks wired together into the chip. Paula is unchanged from
// OCS through AGA, so this one module covers every Amiga ever made.
//
//   paula_int      the whole machine's interrupt system
//   paula_audio    four DMA audio channels and the mixer
//   paula_floppy   the disk bit shifter, sync comparator, and ADKCON
//   paula_uart     the serial port
//   paula_pots     POTGO, the paddle counters, the extra buttons
//
// Three signals cross between blocks, and they are the reason a
// chip-level module exists at all rather than five independent ones:
//
//   * ADKCON lives in the floppy block (most of its bits are disk
//     controls) but bit 11 is the UART's break and bits 7..0 are the
//     audio modulation controls. It is exported and fanned out here.
//   * RBF is INTREQ bit 11, and the UART reports it in SERDATR bit 14.
//     The UART does not own the flag -- clearing the interrupt clears
//     it -- so paula_int exports a mirror and the UART reads it.
//   * every block's interrupt lands in paula_int, which is the only
//     route to the CPU. The CIAs' /IRQ pins are two more inputs here,
//     not a route of their own.
//
// NOT HERE: every DMA pointer in the machine. AUDxLCH/AUDxLCL,
// DSKPTH/DSKPTL and the rest live in Agnus, which owns all DMA
// addressing. Paula asks for a word and Agnus decides where it comes
// from.
//
// THERE IS NO PIN WRAPPER YET. Paula's real interface is the RGA
// register-address bus from Agnus plus a shared 16-bit data bus, and
// building that needs Agnus's side settled first. See
// doc/paula8364.md.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module paula8364 (
    input  var logic        clk,
    input  var logic        rst,
    input  var logic        cck,         // colour clock enable
    input  var logic        hsync_tick,  // one per scanline, for the pots

    // ---- chipset register bus (RGA bits 8..1 from Agnus) ----
    input  var logic [8:1]  addr,
    input  var logic        we,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    // WHETHER THIS CHIP IS ANSWERING. The read bus below is an OR of
    // blocks that return zero for an address that is not theirs, so
    // `dout` alone cannot tell "my register reads zero" from "not my
    // register" -- and only the first of those may drive the chip bus.
    // The pad layer needs the difference; see doc/pads.md.
    output var logic        dout_oe,

    // ---- interrupt inputs from elsewhere in the machine ----
    input  var logic        int2,        // CIA-A /IRQ   -> PORTS
    input  var logic        int3,        // blitter done -> BLIT
    input  var logic        int6,        // CIA-B /IRQ   -> EXTER
    input  var logic        vbl,         // from Agnus   -> VERTB

    output var logic [2:0]  ipl_n,       // /IPL2../IPL0 to the 68000

    // ---- audio ----
    input  var logic [3:0]  aud_dmaena,  // from DMACON, via Agnus
    output var logic [3:0]  aud_dma_req,
    output var logic [3:0]  aud_dma_special,
    output var logic signed [15:0] aud_left,
    output var logic signed [15:0] aud_right,
    input  var logic        strhor,      // horizontal strobe

    // ---- the floppy drive ----
    input  var logic        dsk_rd_data,
    output var logic        dsk_wr_data,
    output var logic        dsk_wr_gate,
    output var logic        dsk_dma_req,
    output var logic        dsk_dma_wr,
    output var logic [15:0] dsk_dma_dout,
    input  var logic [15:0] dsk_dma_din,
    input  var logic        dsk_dma_ack,

    // ---- serial port ----
    output var logic        txd,
    input  var logic        rxd,

    // ---- controller ports ----
    input  var logic [3:0]  pot_in,
    output var logic [3:0]  pot_out,
    output var logic [3:0]  pot_oe
);

    logic [15:0] dout_int, dout_audio, dout_floppy, dout_uart, dout_pots;
    logic        oe_int, oe_audio, oe_floppy, oe_uart, oe_pots;
    logic [14:0] adkcon;
    logic [3:0]  aud_pending;
    logic        rbf_mirror;
    logic [3:0]  aud_int;
    logic        int_dskblk, int_dsksyn, txint, rxint;

    // ---- interrupts ------------------------------------------------------
    paula_int u_int (
        .clk(clk), .rst(rst),
        .addr(addr), .we(we), .din(din), .dout(dout_int),
        .dout_oe(oe_int),
        .int2(int2), .int3(int3), .int6(int6),
        .vbl(vbl), .tbe(txint), .rbf(rxint),
        .dskblk(int_dskblk), .dsksyn(int_dsksyn), .aud(aud_int),
        .ipl_n(ipl_n), .aud_pending(aud_pending), .rbf_mirror(rbf_mirror)
    );

    // ---- audio -----------------------------------------------------------
    paula_audio u_audio (
        .clk(clk), .rst(rst), .cck(cck),
        .addr(addr), .we(we), .din(din),
        .adkcon_mod(adkcon[7:0]),
        .dmaena(aud_dmaena), .int_pending(aud_pending), .strhor(strhor),
        .int_req(aud_int), .dma_req(aud_dma_req),
        .dma_special(aud_dma_special),
        .left(aud_left), .right(aud_right)
    );

    assign dout_audio = 16'h0000;   // the audio registers are write-only
    assign oe_audio   = 1'b0;       // ...so the chip never answers there

    // ---- floppy, which also owns ADKCON -----------------------------------
    paula_floppy u_floppy (
        .clk(clk), .rst(rst), .cck(cck),
        .addr(addr), .we(we), .din(din), .dout(dout_floppy),
        .dout_oe(oe_floppy),
        .rd_data(dsk_rd_data), .wr_data(dsk_wr_data), .wr_gate(dsk_wr_gate),
        .dma_req(dsk_dma_req), .dma_wr(dsk_dma_wr),
        .dma_dout(dsk_dma_dout), .dma_din(dsk_dma_din),
        .dma_ack(dsk_dma_ack),
        .int_dskblk(int_dskblk), .int_dsksyn(int_dsksyn),
        .adkcon_out(adkcon)
    );

    // ---- serial port --------------------------------------------------------
    paula_uart u_uart (
        .clk(clk), .rst(rst), .cck(cck),
        .addr(addr), .we(we), .din(din), .dout(dout_uart),
        .dout_oe(oe_uart),
        .uartbrk(adkcon[11]), .rbf_mirror(rbf_mirror),
        .txint(txint), .rxint(rxint),
        .txd(txd), .rxd(rxd)
    );

    // ---- pots ---------------------------------------------------------------
    paula_pots u_pots (
        .clk(clk), .rst(rst),
        .addr(addr), .we(we), .din(din), .dout(dout_pots),
        .dout_oe(oe_pots),
        .hsync_tick(hsync_tick),
        .pot_in(pot_in), .pot_out(pot_out), .pot_oe(pot_oe)
    );

    // ---- the read bus --------------------------------------------------------
    //
    // Every block returns zero for an address that is not its own, so an
    // OR is a mux. That holds only while the address maps are disjoint,
    // which the integration testbench checks directly rather than
    // assuming.
    assign dout = dout_int | dout_audio | dout_floppy | dout_uart | dout_pots;

    // The same OR over the answers, which is the set of addresses this
    // chip owns a READABLE register at. It comes from the same `sel_`
    // wires that produce the values, one block along, so a block that
    // gains a readable register gains it here too -- a second decode at
    // this level would drift from the first the moment one changed.
    assign dout_oe = oe_int | oe_audio | oe_floppy | oe_uart | oe_pots;

endmodule

`default_nettype wire
