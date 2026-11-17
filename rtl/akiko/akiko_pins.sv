// akiko_pins.sv - Akiko's pads: the chip bus, /DTACK, and the two
// open-drain wires to the NVRAM.
//
// Read doc/pads.md first. Pin NUMBERS are absent.
//
// Package: 160-pin PQFP in the CD32 (from photographs). Pin numbering:
// ABSENT.
//
// DRIVE TYPES.
//
//   D[15:0]   tri-state. Akiko answers in $B8xxxx and shares the bus
//             with the whole machine. The chunky-to-planar port is read
//             in a tight loop -- it is the hot path of every CD32 3D
//             game -- so this is the bus driver that is exercised
//             hardest of any in the project, and one cycle of overlap
//             with the next master is a collision thousands of times a
//             frame rather than once a boot.
//
//   /DTACK    open drain. Akiko acknowledges its own cycles; so does
//             Gayle, so does Budgie, so does any card in the trapdoor.
//
//   SDA, SCL  open drain, BIDIRECTIONAL -- and here that is not a
//             choice this project made, it is what I2C IS. The two
//             lines are pulled up on the board; a device pulls one low
//             or lets it go, and nothing ever drives one high. A
//             push-pull driver on SDA shorts into the EEPROM's output
//             stage every time the EEPROM acknowledges a byte, which is
//             once per byte of every save game.
//
//             Both lines are read back AS PINS, which is what makes the
//             acknowledgement visible to software. See
//             doc/akiko.md#the-two-wires-to-the-nvram -- the core is
//             built around that distinction and this layer is where it
//             becomes physical.
//
// WHAT IS MISSING. The CD-ROM interface has no pads here because it has
// no core: it is a recorded gap for want of a specification, not for
// want of a wrapper. Its address range is decoded and reads zero, so a
// CD32 build sees a chip with no drive attached.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module akiko_pins #(
    parameter logic [15:0] I2C_OFFSET  = 16'h0030,
    parameter int          I2C_SDA_BIT = 7,
    parameter int          I2C_SCL_BIT = 6
) (
    input  var  logic         clk,
    input  var  logic         rst,

    // ---- the 68020's bus ----
    input  var  logic [23:1]  addr,
    input  var  logic         as_n,
    input  var  logic         rw,
    inout  tri   logic [15:0] d,          // tri-state

    output wire logic         dtack_n,    // open drain

    // ---- the NVRAM ----
    inout  tri   logic        sda,        // open drain, both ways
    inout  tri   logic        scl         // open drain, both ways
);

    logic [15:0] dout;
    logic        dout_oe;
    logic        dtack_pull;
    logic        sda_pull, scl_pull;

    akiko #(
        .I2C_OFFSET  (I2C_OFFSET),
        .I2C_SDA_BIT (I2C_SDA_BIT),
        .I2C_SCL_BIT (I2C_SCL_BIT)
    ) u_akiko (
        .clk        (clk),
        .rst        (rst),
        .addr       (addr),
        .as_n       (as_n),
        .rw         (rw),
        .din        (d),
        .dout       (dout),
        .dout_oe    (dout_oe),
        .dtack_pull (dtack_pull),
        .sda_pull   (sda_pull),
        .scl_pull   (scl_pull),
        // THE PINS, not the drives: a device holding SDA low during its
        // acknowledgement is the whole point of the protocol.
        .sda_in     (sda),
        .scl_in     (scl)
    );

    assign d = dout_oe ? dout : 16'bz;

    // Pull low or let go; never drive high. See doc/pads.md.
    assign dtack_n = dtack_pull ? 1'b0 : 1'bz;
    assign sda     = sda_pull   ? 1'b0 : 1'bz;
    assign scl     = scl_pull   ? 1'b0 : 1'bz;

endmodule

`default_nettype wire
