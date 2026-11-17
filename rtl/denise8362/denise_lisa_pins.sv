// denise_lisa_pins.sv - Lisa's pads, where the video bus is twice as
// wide and the chip bus answers 32 more addresses.
//
// Read doc/pads.md first. Pin NUMBERS are absent.
//
// Package: 160-pin PQFP on the A1200, A4000 and CD32 (from
// photographs). Pin numbering: ABSENT.
//
// Lisa is NOT pin-compatible with anything, which is part of why AGA
// needed a new board rather than new chips: the video bus alone is 24
// pins instead of 12, and that is before the wider fetch.
//
// DRIVE TYPES.
//
//   D[15:0]   tri-state, and Lisa drives it for 36 addresses rather
//             than Denise's three: JOY0DAT, JOY1DAT, CLXDAT, the
//             identification, AND ALL 32 COLOUR REGISTERS. The colour
//             read-back is what a screen-grabber or a palette-saving
//             tool uses, and it is the one address range where an AGA
//             part drives the bus and an ECS part must not. Both suites
//             check that range, from opposite sides.
//
//             With BANK, those 32 addresses reach 256 registers; the
//             bus driver does not care which bank, which is the point
//             of doing the banking inside the chip.
//
//   R[7:0], G[7:0], B[7:0]  push-pull. Eight bits each. The top four
//             of each are what an 8362 would have put out, which is how
//             AGA's compatibility rule works: an OCS-style write of
//             $FFF becomes $FFFFFF rather than $F0F0F0, so white stays
//             white. See doc/denise_lisa.md.
//
//   /ZD       push-pull, as on Super Denise, and the same guess about
//             its drive type -- every ECS genlock feature is still
//             here.
//
// SPRES is reported rather than generated, like SHRES: a sprite's pixel
// rate cannot be decided inside a chip that takes its pixel rate from
// outside.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_lisa_pins (
    input  var  logic        clk,
    input  var  logic        rst,

    // ---- the chip bus ----
    input  var  logic [8:1]  addr,
    input  var  logic        we,
    inout  tri   logic [15:0] d,          // tri-state

    // ---- timing, from Alice ----
    input  var  logic        pix_en,
    input  var  logic [8:0]  hpos,
    input  var  logic        line_start,
    input  var  logic        window,

    // ---- the controller ports ----
    input  var  logic [3:0]  quad_a,
    input  var  logic [3:0]  quad_b,

    // ---- the video pins: 24 bits, push-pull ----
    output wire logic [7:0]  r,
    output wire logic [7:0]  g,
    output wire logic [7:0]  b,
    output wire logic        blank,

    // ---- genlock ----
    output wire logic        zd,
    input  var  logic        ext_blank,

    // ---- what the rest of the machine is told ----
    output wire logic [15:0] bplcon0_out,
    output wire logic        hires,
    output wire logic        shres,
    output wire logic [1:0]  spres
);

    logic [15:0] dout;
    logic        dout_oe;
    logic [23:0] rgb24;

    denise_lisa u_lisa (
        .clk         (clk),
        .rst         (rst),
        .addr        (addr),
        .we          (we),
        .din         (d),
        .dout        (dout),
        .dout_oe     (dout_oe),
        .pix_en      (pix_en),
        .hpos        (hpos),
        .line_start  (line_start),
        .window      (window),
        .quad_a      (quad_a),
        .quad_b      (quad_b),
        // The 12-bit output is what an 8362's pins carry and Lisa has
        // no such pins; the 24-bit one is hers.
        .rgb         (),
        .bplcon0_out (bplcon0_out),
        .hires       (hires),
        .shres       (shres),
        .blank       (blank),
        .rgb24       (rgb24),
        .spres       (spres),
        .zd          (zd),
        .ext_blank   (ext_blank)
    );

    assign d = (dout_oe & ~we) ? dout : 16'bz;

    assign r = rgb24[23:16];
    assign g = rgb24[15:8];
    assign b = rgb24[7:0];

endmodule

`default_nettype wire
