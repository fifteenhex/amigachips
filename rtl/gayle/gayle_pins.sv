// gayle_pins.sv - Gayle's pads: the chip bus, /DTACK, /INT2, and the
// IDE strobes.
//
// Read doc/pads.md first. Pin NUMBERS are absent: no document on this
// machine gives Gayle's pinout.
//
// Package: 144-pin PQFP on the A600 and A1200 (from photographs). Pin
// numbering: ABSENT.
//
// Gayle is Gary's job plus IDE, PCMCIA and ROM mapping, so its pad
// layer is Gary's with a data bus added -- and the data bus is the
// difference that matters, because Gary has none and therefore has no
// way to get the hardest part wrong.
//
// DRIVE TYPES.
//
//   D[15:0]   tri-state, WORD-wide. Gayle's own registers ($DExxxx:
//             the ID register, the IDE interrupt and status) are
//             byte-wide at odd addresses, and the core answers on the
//             whole bus with the byte duplicated or placed per the
//             strobes. Driven only while answering a read of one of
//             them, which is `dout_oe`.
//
//   /DTACK    open drain. Shared with Gary's job on this machine --
//             which is to say with Gayle's own other answers -- and
//             with every expansion that answers its own cycles,
//             including a PCMCIA card. A trapdoor RAM card on an A600
//             drives it too.
//
//   /INT2     open drain, and this is the one with two drivers that are
//             both inside the machine: CIA-A's /INT2 and the IDE
//             drive's interrupt arrive on the same line into Paula.
//             Driving it high holds off the CIA's interrupts, which
//             presents as a keyboard that stops working the moment the
//             hard disk is touched.
//
//   the selects and the IDE strobes, push-pull. /IDECS1, /IDECS2 and
//             the three ATA register bits go to the drive's connector
//             and nowhere else. IDE_SLOW reports the 8-bit speed
//             region, for the board to stretch the cycle with.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module gayle_pins (
    input  var  logic         clk,
    input  var  logic         rst,

    // ---- the 68000's bus ----
    input  var  logic [23:1]  addr,
    input  var  logic         as_n,
    input  var  logic         uds_n,
    input  var  logic         lds_n,
    input  var  logic         rw,
    inout  tri   logic [15:0] d,          // tri-state

    input  var  logic         ovl,

    // ---- the IDE drive and the card slot ----
    input  var  logic         ide_intrq,
    input  var  logic         cc_present,

    // ---- selects ----
    output wire logic         rame_n,
    output wire logic         rome_n,
    output wire logic         rgae_n,
    output wire logic         vpa_n,
    output wire logic         ide_cs1_n,
    output wire logic         ide_cs2_n,
    output wire logic [2:0]   ide_reg,
    output wire logic         ide_slow,

    // ---- the shared lines ----
    output wire logic         dtack_n,    // open drain
    output wire logic         int2_n      // open drain
);

    logic [15:0] dout;
    logic        dout_oe;
    logic        dtack_pull, int2_pull;

    gayle u_gayle (
        .clk        (clk),
        .rst        (rst),
        .addr       (addr),
        .as_n       (as_n),
        .uds_n      (uds_n),
        .lds_n      (lds_n),
        .rw         (rw),
        .din        (d),
        .dout       (dout),
        .dout_oe    (dout_oe),
        .ovl        (ovl),
        .ide_intrq  (ide_intrq),
        .cc_present (cc_present),
        .rame_n     (rame_n),
        .rome_n     (rome_n),
        .rgae_n     (rgae_n),
        .vpa_n      (vpa_n),
        .dtack_pull (dtack_pull),
        .ide_cs1_n  (ide_cs1_n),
        .ide_cs2_n  (ide_cs2_n),
        .ide_reg    (ide_reg),
        .ide_slow   (ide_slow),
        .int2_pull  (int2_pull)
    );

    assign d = dout_oe ? dout : 16'bz;

    // Pull low or let go; never drive high. See doc/pads.md.
    assign dtack_n = dtack_pull ? 1'b0 : 1'bz;
    assign int2_n  = int2_pull  ? 1'b0 : 1'bz;

endmodule

`default_nettype wire
