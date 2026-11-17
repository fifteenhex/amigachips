// paula8364_pins.sv - Paula's pads: the chip bus, the three interrupt
// lines to the 68000, the floppy pins and the four pot pins.
//
// Read doc/pads.md first. Pin NUMBERS are absent: no document on this
// machine gives Paula's pinout.
//
// Package: 48-pin DIP (8364 in an A500/A2000). Pin numbering: ABSENT.
//
// DRIVE TYPES.
//
//   D[15:0]   tri-state, and this is the pad that needed a change in
//             the CORE to get right. Paula's read bus is an OR of five
//             blocks that each return zero for an address that is not
//             theirs, so `dout` alone cannot tell "my register reads
//             zero" from "not my register" -- and only the first of
//             those may drive the bus. INTREQR reads zero most of the
//             time, which is exactly the case that makes the wrong
//             version look like it works: the bus would be driven to
//             zero over every address in the chipset, and Agnus's
//             VPOSR would read as zero while the beam was in the top
//             256 lines. So the core now has a `dout_oe`, built from
//             the same `sel_` wires that produce the values, and the
//             integration testbench sweeps all 256 addresses against
//             the Hardware Reference Manual's list of readable
//             registers.
//
//   /IPL2,    OPEN DRAIN in principle and push-pull in this machine,
//   /IPL1,    which is a distinction worth stating rather than
//   /IPL0     silently choosing. The 68000's three /IPL inputs take a
//             priority LEVEL, not a set of requests, so there can only
//             be one driver -- and in an Amiga that driver is Paula,
//             which is why every interrupt in the machine is routed
//             INTO Paula first. Driven push-pull here for that reason.
//             A design that added a second interrupt source outside
//             Paula would have to arbitrate before the pins, not at
//             them.
//
//   POT pins  tri-state, four of them, and they are a genuine
//             bidirectional group: a pot pin is an output while the
//             capacitor is being discharged (POTGO's OUT bits) and an
//             input while it charges, which is how the counter times
//             it. The core emits `pot_out` and `pot_oe` per pin for
//             that reason. A joystick button is read through the same
//             pin with the output off, so a pad layer that drove them
//             always would read back its own drive and report every
//             button as released.
//
//   TXD, the floppy write pins, push-pull. RXD and the floppy read
//             pin are inputs.
//
// WHAT THIS LAYER CANNOT SUPPLY. Paula's DMA request lines to Agnus
// (`aud_dma_req`, `dsk_dma_req` and the data path with them) are real
// pins on the real chip, but which pins, and what the handshake looks
// like in clocks rather than in slots, is in the pinout document. They
// are carried through here as the core's own interface. Likewise the
// audio outputs: on the real part they are ANALOGUE, two current-output
// DACs, and `aud_left`/`aud_right` are the digital samples that feed
// them. See doc/paula8364.md.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module paula8364_pins (
    input  var  logic        clk,
    input  var  logic        rst,
    input  var  logic        cck,
    input  var  logic        hsync_tick,

    // ---- the chip bus ----
    input  var  logic [8:1]  addr,
    input  var  logic        we,
    inout  tri   logic [15:0] d,          // tri-state

    // ---- the interrupt inputs ----
    input  var  logic        int2,
    input  var  logic        int3,
    input  var  logic        int6,
    input  var  logic        vbl,

    // ---- to the 68000 ----
    output wire logic [2:0]  ipl_n,       // push-pull; see above

    // ---- Agnus's side of the DMA ----
    input  var  logic [3:0]  aud_dmaena,
    output wire logic [3:0]  aud_dma_req,
    output wire logic [3:0]  aud_dma_special,
    input  var  logic        strhor,

    // ---- the audio DACs ----
    output wire logic signed [15:0] aud_left,
    output wire logic signed [15:0] aud_right,

    // ---- the floppy ----
    input  var  logic        dsk_rd_data,
    output wire logic        dsk_wr_data,
    output wire logic        dsk_wr_gate,
    output wire logic        dsk_dma_req,
    output wire logic        dsk_dma_wr,
    output wire logic [15:0] dsk_dma_dout,
    input  var  logic [15:0] dsk_dma_din,
    input  var  logic        dsk_dma_ack,

    // ---- the serial port ----
    output wire logic        txd,
    input  var  logic        rxd,

    // ---- the controller ports ----
    inout  tri   logic [3:0] pot          // tri-state, per pin
);

    logic [15:0] dout;
    logic        dout_oe;
    logic [3:0]  pot_out, pot_oe;

    paula8364 u_paula (
        .clk             (clk),
        .rst             (rst),
        .cck             (cck),
        .hsync_tick      (hsync_tick),
        .addr            (addr),
        .we              (we),
        .din             (d),
        .dout            (dout),
        .dout_oe         (dout_oe),
        .int2            (int2),
        .int3            (int3),
        .int6            (int6),
        .vbl             (vbl),
        .ipl_n           (ipl_n),
        .aud_dmaena      (aud_dmaena),
        .aud_dma_req     (aud_dma_req),
        .aud_dma_special (aud_dma_special),
        .aud_left        (aud_left),
        .aud_right       (aud_right),
        .strhor          (strhor),
        .dsk_rd_data     (dsk_rd_data),
        .dsk_wr_data     (dsk_wr_data),
        .dsk_wr_gate     (dsk_wr_gate),
        .dsk_dma_req     (dsk_dma_req),
        .dsk_dma_wr      (dsk_dma_wr),
        .dsk_dma_dout    (dsk_dma_dout),
        .dsk_dma_din     (dsk_dma_din),
        .dsk_dma_ack     (dsk_dma_ack),
        .txd             (txd),
        .rxd             (rxd),
        // THE PINS, not the drives: a joystick button is read through
        // a pot pin with its output off.
        .pot_in          (pot),
        .pot_out         (pot_out),
        .pot_oe          (pot_oe)
    );

    // The bus, driven only while this chip owns the address being read
    // and the cycle is not a write.
    assign d = (dout_oe & ~we) ? dout : 16'bz;

    // Four independent pads, each driven only while its own enable is
    // set.
    for (genvar i = 0; i < 4; i++) begin : g_pot
        assign pot[i] = pot_oe[i] ? pot_out[i] : 1'bz;
    end

endmodule

`default_nettype wire
