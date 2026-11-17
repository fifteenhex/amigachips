// budgie_pins.sv - Budgie's pads: the selects, and the two wired-OR
// lines that end a cycle.
//
// Read doc/pads.md first. Pin NUMBERS are absent.
//
// Package: 160-pin PQFP on the A1200 (from photographs). Pin numbering:
// ABSENT.
//
// Budgie is a decoder: no registers, no data bus. Its pads are
// therefore nearly all point-to-point selects, with the cycle
// termination as the exception -- and the exception is the whole risk.
//
// DRIVE TYPES.
//
//   /DSACK1,  open drain, DOCUMENTED by the CPU: the 68EC020 takes
//   /DSACK0   both as wired-OR inputs, and on an A1200 the other
//             drivers are Gayle, a PCMCIA card and anything in the
//             trapdoor. Budgie answers for the chip bus and the
//             on-board ROM; it must not answer for anybody else, and
//             it must not hold the lines high while they do.
//
//   the selects, push-pull, one device each: chip RAM, fast RAM, ROM,
//             the extended ROM window, the custom chips, the two CIAs,
//             Gayle, Gayle's ID register, the two PCMCIA windows and
//             the clock port.
//
//   WAITING   push-pull. Not a bus line: it reports that this cycle is
//             being held off because Alice has the chip bus, for the
//             board's own wait-state logic to use. On the real part
//             this is bound up with how the CPU is stalled, which is
//             an open question in doc/budgie.md.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module budgie_pins #(
    parameter logic [31:24] FAST_RAM_BASE = 8'h08,
    parameter logic [31:24] FAST_RAM_TOP  = 8'h0F,
    parameter int           ROM_32BIT     = 1
) (
    // ---- the cycle ----
    input  var  logic [31:0] a,
    input  var  logic        as_n,
    input  var  logic        bgack_n,
    input  var  logic        dbr_n,        // Alice is using the chip bus
    input  var  logic        ovl,

    // ---- selects, one driver each ----
    output wire logic        chipram_n,
    output wire logic        fastram_n,
    output wire logic        rom_n,
    output wire logic        extrom_n,
    output wire logic        rga_n,
    output wire logic        ciaa_n,
    output wire logic        ciab_n,
    output wire logic        gayle_n,
    output wire logic        gayle_id_n,
    output wire logic        pcmcia_mem_n,
    output wire logic        pcmcia_io_n,
    output wire logic        clockport_n,

    // ---- cycle termination, shared with every other responder ----
    output wire logic [1:0]  dsack_n,      // open drain

    output wire logic        waiting
);

    logic [1:0] dsack_core_n;

    budgie #(
        .FAST_RAM_BASE (FAST_RAM_BASE),
        .FAST_RAM_TOP  (FAST_RAM_TOP),
        .ROM_32BIT     (ROM_32BIT)
    ) u_budgie (
        .a            (a),
        .as_n         (as_n),
        .bgack_n      (bgack_n),
        .dbr_n        (dbr_n),
        .ovl          (ovl),
        .chipram_n    (chipram_n),
        .fastram_n    (fastram_n),
        .rom_n        (rom_n),
        .extrom_n     (extrom_n),
        .rga_n        (rga_n),
        .ciaa_n       (ciaa_n),
        .ciab_n       (ciab_n),
        .gayle_n      (gayle_n),
        .gayle_id_n   (gayle_id_n),
        .pcmcia_mem_n (pcmcia_mem_n),
        .pcmcia_io_n  (pcmcia_io_n),
        .clockport_n  (clockport_n),
        .dsack_n      (dsack_core_n),
        .waiting      (waiting)
    );

    // Pull low or let go; never drive high. See doc/pads.md.
    assign dsack_n[1] = dsack_core_n[1] ? 1'bz : 1'b0;
    assign dsack_n[0] = dsack_core_n[0] ? 1'bz : 1'b0;

endmodule

`default_nettype wire
