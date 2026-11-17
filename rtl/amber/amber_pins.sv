// amber_pins.sv - Amber's pads, which are the one case in this project
// where the honest answer is "almost none".
//
// Read doc/pads.md first. Pin NUMBERS are absent.
//
// Package: 100-pin PQFP on the A3000 (from photographs). Pin numbering:
// ABSENT.
//
// Amber is a line doubler sitting between Denise and the monitor: video
// in, video out, and a static RAM for the line store. It has NO
// bidirectional pins at all on the video side -- a video output is a
// push-pull driver and a video input is an input -- so there is no
// drive-type question to get wrong, and this wrapper exists for
// completeness and for the two things that are worth saying:
//
// 1. THE LINE STORE IS EXTERNAL on the real part, and it is not
//    modelled here. The core holds a line in a `MAX_PIXELS`-deep array,
//    which on an FPGA is a block RAM and is exactly right; a drop-in
//    replacement needs the static RAM's address, data and strobes
//    instead, and that interface is not documented anywhere on this
//    machine. It is a recorded gap in doc/amber.md rather than an
//    invented pin group.
//
// 2. THE 12-BIT VIDEO BUS IS DENISE'S, not a monitor's. R, G and B are
//    four bits each, the same digital signals Denise puts out, and the
//    DAC is elsewhere on the board. Amber doubles digitally and the
//    analogue stage never sees the difference.
//
// BYPASS is a pin, not a register: the A3000 brings it out to the
// board's video mode switching, which is how a 15 kHz display still
// works on a machine with a doubler in it.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module amber_pins #(
    parameter int MAX_PIXELS = 1024
) (
    input  var  logic        clk,
    input  var  logic        rst,

    // ---- from Denise ----
    input  var  logic        in_pix_en,
    input  var  logic [11:0] in_rgb,
    input  var  logic        in_line,
    input  var  logic        in_vsync,
    input  var  logic        in_hsync,

    input  var  logic        bypass,

    // ---- to the DAC, all push-pull ----
    output wire logic [11:0] out_rgb,
    output wire logic        out_hsync,
    output wire logic        out_vsync,
    output wire logic        out_pix_en,
    output wire logic        out_second
);

    amber #(.MAX_PIXELS(MAX_PIXELS)) u_amber (
        .clk        (clk),
        .rst        (rst),
        .in_pix_en  (in_pix_en),
        .in_rgb     (in_rgb),
        .in_line    (in_line),
        .in_vsync   (in_vsync),
        .in_hsync   (in_hsync),
        .bypass     (bypass),
        .out_rgb    (out_rgb),
        .out_hsync  (out_hsync),
        .out_vsync  (out_vsync),
        .out_pix_en (out_pix_en),
        .out_second (out_second)
    );

endmodule

`default_nettype wire
