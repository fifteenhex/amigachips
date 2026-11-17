// paula8364_pins.sv - Paula's pads: the chip bus, the three interrupt
// lines to the 68000, the floppy pins and the four pot pins.
//
// Read doc/pads.md first.
//
// PIN TABLE (DIP-48). Source: the *Amiga Hardware Reference Manual*,
// Appendix J, "Custom Chip Pin Allocation List" -- the Paula table.
// Fetched with Daniel's permission; a copy is in
// /workspace/files/amigachips-refs/pinouts/.
//
//   01-07  D8-D2       data bus 8..2        I/O  <- `d[8:2]`
//   08     VSS         ground
//   09-10  D1-D0       data bus 1, 0        I/O  <- `d[1:0]`
//   11     RES*        system reset         I    <- `rst`
//   12     DMAL        DMA request          O    <- the request lines
//   13-15  IPL0*-IPL2* interrupt to the CPU O    <- `ipl_n`
//   16     INT2*       interrupt level 2    I    <- `int2`
//   17     INT3*       interrupt level 3    I    <- `int3`
//   18     INT6*       interrupt level 6    I    <- `int6`
//   19-26  RGA8-RGA1   register address bus I    <- `addr`
//   27     VCC         +5 V
//   28     CCK         colour clock         I    <- `cck`
//   29     CCKQ        colour clock delay   I
//   30     AUDB        right audio          O    <- `aud_right`, as a DAC
//   31     AUDA        left audio           O    <- `aud_left`
//   32     POT0X       pot 0 X              I/O  <- `pot[0]`
//   33     POT0Y       pot 0 Y              I/O  <- `pot[1]`
//   34     VSSANA      analogue ground
//   35     POT1X       pot 1 X              I/O  <- `pot[2]`
//   36     POT1Y       pot 1 Y              I/O  <- `pot[3]`
//   37     DKRD*       disk read data       I    <- `dsk_rd_data`
//   38     DKWD*       disk write data      O    <- `dsk_wr_data`
//   39     DKWE        disk write enable    O    <- `dsk_wr_gate`
//   40     TXD         serial transmit      O    <- `txd`
//   41     RXD         serial receive       I    <- `rxd`
//   42-48  D15-D9      data bus 15..9       I/O  <- `d[15:9]`
//
// THREE THINGS THE TABLE SETTLES.
//
// **There is ONE DMAL pin**, not a request per channel: pin 12, "DMA
// request line", an output. So the four audio requests and the disk
// request are multiplexed onto one wire, and which channel is asking is
// implied by the DMA SLOT the request lands in -- Agnus knows whose
// turn it is, and Paula has to answer in the right one. That is
// `paula_dmal.sv`, and the pin is here.
//
// **The audio outputs are analogue**: AUDA and AUDB are one pin each,
// and the real part has current-output DACs behind them. `aud_left` and
// `aud_right` here are the digital samples that would feed them.
//
// **The interrupt inputs are pins.** INT2*, INT3* and INT6* arrive from
// the CIAs and the blitter, so an Amiga's whole interrupt structure
// really does funnel through this chip -- which is why /IPL can be
// push-pull (below).
//
// Package: 48-pin DIP (8364). Later machines have it in a 52-pin PLCC
// (the A600's 8364R7), whose numbering this table does not give.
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
// DMAL IS IMPLEMENTED, in `rtl/paula8364/paula_dmal.sv`: the five
// requests multiplexed into the slot each belongs to, because Agnus
// services a fixed slot per channel and samples one wire. The slot
// positions are parameters shared with Agnus -- they are the chipset's
// numbers, not either chip's -- and the mechanism is inferred, with the
// reasoning written out in that file. The per-channel lines are brought
// out here as well, for an FPGA design that would rather have them.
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
    //
    // DMAL is pin 12 and is the real interface: one request line, with
    // the five requests multiplexed into the slot each belongs to. The
    // per-channel lines are brought out as well because an FPGA design
    // wants them without the slot alignment, but DMAL is the pin.
    output wire logic        dmal,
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
        .dmal            (dmal),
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
