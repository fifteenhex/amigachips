// akiko_pins.sv - Akiko's pads: the chip bus, /DTACK, and the two
// open-drain wires to the NVRAM.
//
// Read doc/pads.md first.
//
// PIN TABLE: **PARTIAL, 49 of 160 pins.** Source: the CD32 Rev 4
// schematic, U5 ("AKIKO"), sheet 3, read off the symbol with
// tools/sym_pins.py. The symbol's highest pin is 159, so the part is a
// 160-pin package, and it is drawn across five sheets (2, 3, 4, 7 and
// 11) -- only sheet 3's fragment has been read. Fetched with Daniel's
// permission; the schematic is in
// /workspace/files/amigachips-refs/schematics/CD32_R4.pdf.
//
//    58 _SCANEN      61 CPUCLK       73 _ROMEN
//    84 _INT2        85 _INT3        86 _INT6
//    92 _LED         93 _MUTE        95 _FIRE_0
//    96 _FIRE_1      97 _KB_CLOCK    98 _KB_DATA
//   101 _BR         102 _BG         104 _BEER
//   105 _AS         106 _DS         107 R_W
//   108 SIZE_0      109 SIZE_1      110 _DSACK0
//   111 _DSACK1     113 A(23)       114 A(22)
//   115 A(21)       116 A(20)       117 A(19)
//   118 A(18)       119 A(17)       120 A(16)
//   122 _PUNT       123 A(15)       124 A(14)
//   125 A(13)       126 A(12)       127 A(11)
//   128 A(10)       129 A(9)        130 A(8)
//   132 A(7)        133 A(6)        134 A(5)
//   135 A(4)        136 A(3)        137 A(2)
//   138 A(1)        139 A(0)        158 _CPU
//   159 _RESET
//
// Even this much is worth having, and it says something this project
// did not know: **Akiko is also the CD32's I/O chip.** _FIRE_0 and
// _FIRE_1 (95, 96), _KB_CLOCK and _KB_DATA (97, 98), _LED (92), _MUTE
// (93) and the three interrupt lines _INT2, _INT3, _INT6 (84-86) are
// all on it, alongside the 68020 bus (A(0)-A(23), SIZE_0/1, _DSACK0/1,
// _AS, _DS, R_W, _BR, _BG, _BEER) and _ROMEN, _PUNT, _CPU and
// _SCANEN. So a CD32 without Akiko has no joystick buttons and no
// keyboard either, not merely no CD and no chunky-to-planar.
//
// None of that is modelled: this core is the C2P converter, the two
// NVRAM wires and the identification. The CD interface still has no
// public specification (see doc/akiko.md) -- a pinout is not a
// protocol -- but it is the first evidence of what the protocol is
// made of.
//
// Package: 160 pins by the symbol's numbering.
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
