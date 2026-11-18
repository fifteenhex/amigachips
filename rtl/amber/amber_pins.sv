// amber_pins.sv - Amber's pads, which are the one case in this project
// where the honest answer is "almost none".
//
// Read doc/pads.md first.
//
// PIN TABLE (68 pins). Source: the Amiga 3000 Rev 9 schematic, sheet 11
// (the video sheet), read off the symbol with tools/sym_pins.py. A copy
// of the schematic is in
// /workspace/files/amigachips-refs/schematics/A3000_R9_schematic.pdf.
//
//     1 B0                   2 B1                   3 B2
//     4 B3                   5 G0                   6 G1
//     7 G2                   8 G3                   9 R0
//    10 R1                  11 R2                  12 R3
//    13 N_RSTR_L            14 N_RSTW_C            15 N_RSTW_D
//    16 FIELD0              17 FIELD1              18 VCC1
//    19 FIELD2              20 R_D3                21 R_D2
//    22 R_D1                23 R_D0                24 G_D3
//    25 G_D2                26 G_D1                27 G_D0
//    28 B_D3                29 B_D2                30 B_D1
//    31 B_D0                32 R_C3                33 R_C2
//    34 R_C1                35 R_C0                36 G_C3
//    37 G_C2                38 G_C1                39 G_C0
//    40 B_C3                41 B_C2                42 B_C1
//    43 B_C0                44 N_HSYCX2            45 N_VSYN_O
//    46 B_O0                47 B_O1                48 B_O2
//    49 B_O3                50 VCC3                51 G_O0
//    52 GND                 53 G_O1                54 VCC2
//    55 G_O2                56 G_O3                57 R_O0
//    58 R_O1                59 R_O2                60 R_O3
//    61 C28M                62 C14M                63 N_VSYNC
//    64 N_HSYNC             65 N_BYPASS            66 MEM_SEL
//    67 N_SCNDBL_N_CSYNC    68 TEST
//
// All 68 pins are present exactly once, which is the extraction's own
// check -- it reports anything it could not find.
//
// WHAT THE TABLE SETTLES, and two of these answer open questions this
// doc had:
//
//   * **BYPASS IS A PIN** (65, N_BYPASS), active low. doc/amber.md
//     asked whether it was a pin, a jumper or automatic; it is a pin,
//     and the board decides what drives it.
//
//   * **THE LINE BUFFERS ARE EXTERNAL, AND THERE ARE TWO.** Pins 20-31
//     are R_D3..B_D0 and 32-43 are R_C3..B_C0 -- twelve bits of buffer
//     "D" and twelve of buffer "C" -- with three reset strobes on 13-15
//     (N_RSTR_L, N_RSTW_C, N_RSTW_D: reset-read and reset-write). So
//     the real chip drives two external 12-bit line stores and this
//     core holds both internally, which is right for an FPGA (they are
//     a block RAM each) and is a RECORDED GAP against the part. The
//     naming also confirms the two-buffer, write-one-read-the-other
//     arrangement this core uses.
//
//   * the video in is 12 bits (1-12: B0-B3, G0-G3, R0-R3) and the video
//     out is 12 bits (46-60, around the supplies: B_O0..R_O3), both
//     digital, which is what doc/amber.md says.
//
//   * **two clocks come in**: C28M (61) and C14M (62). The doubler
//     needs the faster one to write a line out in half the time, and
//     this core takes a pixel-rate enable instead -- the same
//     substitution every chip here makes.
//
//   * **the two line stores are driven now.** Pins 20-31 and 32-43 are
//     their data and 13-15 their reset strobes, and the absence of any
//     ADDRESS pins is what says they are FIFOs: counters the strobes
//     reset and the pixel clock advances. See rtl/amber/amber.sv.
//
//   * FIELD0, FIELD1 and FIELD2 (16, 17, 19) are **blocked**, not
//     unbuilt: three field signals where "which field is this" needs
//     one, and nothing found says what the other two carry. Interlace
//     is the presumption and a presumption is not a source -- see the
//     open question about field weaving in doc/amber.md. Driving three
//     pins on a guess would tell the board's video output something
//     about the field that is not true.
//
//   * MEM_SEL (66), N_SCNDBL_N_CSYNC (67) and TEST (68) have no
//     equivalent here. The middle one is two names on one pin, which
//     usually means a pin whose function changed between revisions.
//
// Package: 68 pins by the symbol's count, so a PLCC-68.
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
    output wire logic        out_second,

    // ---- the two external line stores, pins 13-15 and 20-43 --------------
    //
    // Twelve bits of buffer D (20-31) and twelve of buffer C (32-43),
    // with three reset strobes (13-15). Push-pull, point to point: each
    // store is one device and nothing else drives these.
    //
    // NO ADDRESS PINS, which is the shape of the interface rather than
    // an omission -- the stores are addressed by counters the strobes
    // reset and the pixel clock advances. See rtl/amber/amber.sv.
    output wire logic        rstr_l_n,
    output wire logic        rstw_c_n,
    output wire logic        rstw_d_n,
    output wire logic [11:0] buf_c_out,
    output wire logic [11:0] buf_d_out,
    output wire logic        buf_c_we,
    output wire logic        buf_d_we,
    input  var  logic [11:0] buf_c_in,
    input  var  logic [11:0] buf_d_in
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
        .out_second (out_second),
        .rstr_l_n   (rstr_l_n),
        .rstw_c_n   (rstw_c_n),
        .rstw_d_n   (rstw_d_n),
        .buf_c_out  (buf_c_out),
        .buf_d_out  (buf_d_out),
        .buf_c_we   (buf_c_we),
        .buf_d_we   (buf_d_we),
        .buf_c_in   (buf_c_in),
        .buf_d_in   (buf_d_in)
    );

endmodule

`default_nettype wire
