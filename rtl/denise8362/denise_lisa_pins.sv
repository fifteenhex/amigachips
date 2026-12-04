// denise_lisa_pins.sv - Lisa's pads, where the video bus is twice as
// wide and the chip bus answers 32 more addresses.
//
// Read doc/pads.md first.
//
// PIN TABLE (PLCC-84). Source: the Amiga 4000 Rev B schematic, sheet
// 10 ("LISA"), read off the symbol with tools/sym_pins.py: 84 of 84
// pins, each exactly once.
//
//     1 VSS0       2 D6         3 D5
//     4 D4         5 D3         6 D2
//     7 D1         8 D0         9 _CAS
//    10 CCK       11 WIDE      12 RGA8
//    13 RGA7      14 RGA6      15 RGA5
//    16 RGA4      17 RGA3      18 RGA2
//    19 RGA1      20 MDAT      21 _MLD
//    22 SCLK      23 C14O      24 _RST
//    25 C28M      26 SOG       27 BLANK
//    28 ZD        29 B0        30 VDD0
//    31 B1        32 B2        33 VSS1
//    34 B3        35 B4        36 B5
//    37 B6        38 B7        39 G0
//    40 G1        41 G2        42 G3
//    43 C28O      44 G4        45 G5
//    46 G6        47 G7        48 R0
//    49 R1        50 R2        51 R3
//    52 R4        53 VSS2      54 R5
//    55 R6        56 VDD1      57 R7
//    58 _BURST    59 D31       60 D30
//    61 D29       62 D28       63 D27
//    64 D26       65 D25       66 D24
//    67 D23       68 D22       69 D21
//    70 D20       71 D19       72 D18
//    73 D17       74 D16       75 D15
//    76 D14       77 D13       78 D12
//    79 D11       80 D10       81 D9
//    82 D8        83 VDD2      84 D7
//
// THE DATA BUS IS 32 BITS WIDE -- D0-D31, pins 2-8, 59-82 and 84 --
// and that is the most important thing in the table. AGA's wide fetch
// is not only more cycles per slot: the path from chip RAM to Lisa is
// twice as wide as Denise's. This core takes a 16-bit `d` like every
// other chip here, so a 64-bit FMODE fetch arrives as four writes
// rather than two. RECORDED GAP, and a large one for a replacement:
// see doc/denise_lisa.md.
//
// WHAT ELSE IT CONFIRMS:
//
//   * **ZD is pin 28 and BLANK is pin 27**, both outputs. This project
//     implemented /ZD from inference and the genlock bits with the
//     semantics labelled as guessed; the pin is real, it is on Lisa as
//     well as on Super Denise, and the video slot's /PIXELSW is where
//     it goes (see doc/denise_super.md).
//   * **24 bits of video out**: R0-R7 (48-57), G0-G7 (39-47), B0-B7
//     (29-38), which is `rgb24`.
//   * RGA1-RGA8 (12-19), /CAS (9), CCK (10) -- the chip bus side.
//
// AND WHAT IT ADDS -- all four implemented now, and two of them were
// read wrong here until the A4000 schematic was asked where the nets
// go:
//
//   **WIDE** (11)    the 32-bit bus strap. Implemented: the bitplane
//                    shifters take two words at a time.
//
//   **_BURST** (58)  **THE COLOUR BURST**, not a memory burst, which
//                    is what this file used to say. On A4000 sheet 10
//                    the net is in a group with BLANK, ZD, _HSYNC,
//                    _XCLKEN, ABLUE and _BCSYNC -- every one of them a
//                    video signal going to the encoder. Burst in a
//                    video context is the reference a receiver
//                    phase-locks its subcarrier to, sent on the back
//                    porch of every line.
//
//   **MDAT** (20),   a serial read of the BOARD'S OPTION STRAPS, with
//   **_MLD** (21)    SCLK (22) as its clock. On sheet 16 MDAT comes
//                    from the QH pin of U976, a **74HCT166**
//                    parallel-in serial-out shift register, whose
//                    parallel inputs are SOPT(7:0) from **J975, a
//                    jumper block labelled OPTIONS**. So MDAT is an
//                    INPUT and the other two are outputs, and a
//                    74HCT166 can only be used one way round.
//
// Both are in rtl/denise8362/denise_burst.sv. SOG (26) is
// sync-on-green, C14O (23), C28M (25) and C28O (43) are the other
// clocks, and _RST (24) the reset.
//
// Package: PLCC-84 by the symbol's pin count, not the 160-pin PQFP
// this file guessed from photographs.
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
    // D0-D31, pins 2-8, 59-82 and 84. The low half carries a register
    // write as on every other chip here; both halves carry a bitplane
    // fetch, which is what makes AGA's wide fetch two writes rather
    // than four.
    inout  tri   logic [15:0] d,          // tri-state
    input  var  logic [15:0]  d_hi,       // D31-D16
    input  var  logic         wide,       // pin 11: the bus is 32 bits

    // ---- timing, from Alice ----
    input  var  logic        pix_en,
    input  var  logic        fast_en,      // one per super-hires pixel, for SPRES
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

    // ---- the colour burst, pin 58 ----
    //
    // Push-pull: it goes to the encoder and to nothing else. _BURST is
    // active low on the pin, so the core's active-high gate is
    // inverted here -- which is the pad layer's job and not the
    // core's.
    input  var  logic        vsync,
    output wire logic        burst_n,

    // ---- the option straps, pins 20, 21 and 22 ----
    //
    // _MLD and SCLK are push-pull outputs into one 74HCT166; MDAT is
    // an input and is read AS A PIN, which here is not a distinction
    // with any subtlety -- this chip never drives it.
    output wire logic        mld_n,
    output wire logic        sclk,
    input  var  logic        mdat,
    output wire logic [7:0]  opts,
    output wire logic        opts_valid,

    // ---- what the rest of the machine is told ----
    output wire logic [15:0] bplcon0_out,
    output wire logic        hires,
    output wire logic        shres,
    output wire logic [1:0]  spres
);

    logic [15:0] dout;
    logic        dout_oe;
    logic [23:0] rgb24;
    logic        burst_core, mld_core;

    denise_lisa u_lisa (
        .clk         (clk),
        .rst         (rst),
        .addr        (addr),
        .we          (we),
        .din         (d),
        .din_hi      (d_hi),
        .wide        (wide),
        .dout        (dout),
        .dout_oe     (dout_oe),
        .pix_en      (pix_en),
        .fast_en     (fast_en),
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
        .ext_blank   (ext_blank),
        .vsync       (vsync),
        .burst       (burst_core),
        .mld         (mld_core),
        .sclk        (sclk),
        .mdat        (mdat),
        .opts        (opts),
        .opts_valid  (opts_valid)
    );

    // Both pins are active low and the core speaks active high.
    assign burst_n = ~burst_core;
    assign mld_n   = ~mld_core;

    assign d = (dout_oe & ~we) ? dout : 16'bz;

    assign r = rgb24[23:16];
    assign g = rgb24[15:8];
    assign b = rgb24[7:0];

endmodule

`default_nettype wire
