// buster_pins.sv - Buster's pads: the one wired-OR line, and the
// buffer controls.
//
// Read doc/pads.md first. Pin NUMBERS are absent.
//
// Package: 48-pin DIP on the A2000 (from photographs). Pin numbering:
// ABSENT.
//
// Buster has NO DATA BUS of its own -- it is an arbiter, not a
// peripheral, and it has no registers for software to read. That makes
// its pad layer almost all plain drivers, with one exception:
//
//   /BR       open drain, to the 68000. Every bus requester in the
//             machine drives this line: Buster on behalf of the Zorro
//             cards, Agnus for chip RAM refresh in some designs, and
//             any processor card that takes over. The 68000's /BR is a
//             wired-OR input for exactly that reason, so a push-pull
//             driver here fights whichever card is also asking.
//
//   /BGn      push-pull, one per slot. The grant is point to point:
//             Buster drives exactly one card's /BG and the card takes
//             the bus by asserting /BGACK. This is the pin that must
//             NOT be wired-OR -- a grant that floated would leave a
//             card waiting forever, with no sign of why.
//
//   /OWN, DOE, DDIR  push-pull. These turn the data transceivers round
//             when the bus changes hands, and Buster is their only
//             driver. Getting DDIR wrong does not float a bus, it
//             drives both sides of it: the transceiver and the card
//             push against each other for the length of a cycle.
//
// /BGACK, /AS, /DTACK and R/W are inputs here. They are all wired-OR
// lines in the machine, but Buster watches them rather than driving
// them, and an input has no drive type.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module buster_pins #(
    parameter int SLOTS = 7
) (
    input  var  logic             clk,
    input  var  logic             rst,

    // ---- the cards ----
    input  var  logic [SLOTS-1:0] br_n,       // wired-OR per slot, in
    output wire logic [SLOTS-1:0] bg_n,       // push-pull, one each

    // ---- the CPU ----
    output wire logic             cpu_br_n,   // open drain
    input  var  logic             cpu_bg_n,
    input  var  logic             bgack_n,
    input  var  logic             as_n,
    input  var  logic             dtack_n,
    input  var  logic             rw,

    // ---- the buffers ----
    output wire logic             own_n,
    output wire logic             doe,
    output wire logic             ddir
);

    logic cpu_br_core_n;

    buster #(.SLOTS(SLOTS)) u_buster (
        .clk      (clk),
        .rst      (rst),
        .br_n     (br_n),
        .bg_n     (bg_n),
        .cpu_br_n (cpu_br_core_n),
        .cpu_bg_n (cpu_bg_n),
        .bgack_n  (bgack_n),
        .as_n     (as_n),
        .dtack_n  (dtack_n),
        .own_n    (own_n),
        .doe      (doe),
        .ddir     (ddir),
        .rw       (rw)
    );

    // Pull low or let go; never drive high. See doc/pads.md.
    assign cpu_br_n = cpu_br_core_n ? 1'bz : 1'b0;

endmodule

`default_nettype wire
