// buster_pins.sv - Buster's pads: the two wired-OR lines, and the
// buffer controls.
//
// Read doc/pads.md first, and doc/zorro.md for the bus -- the drive
// types below are from the Zorro III Bus Specification's §6.1, which
// covers both buses on the shared 100-pin connector and is a primary
// document rather than a reading of one.
//
// Package: 48-pin DIP on the A2000 (from photographs). Pin numbering:
// ABSENT -- the SLOT's 100 pins are in doc/zorro.md, but which pin of
// this chip's package carries each of them is not in that document.
//
// Buster has NO DATA BUS of its own -- it is an arbiter, not a
// peripheral, and it has no registers for software to read. That makes
// its pad layer almost all plain drivers, with two exceptions:
//
//   /BR       open drain, to the 68000. Every bus requester in the
//             machine drives this line: Buster on behalf of the Zorro
//             cards, Agnus for chip RAM refresh in some designs, and
//             any processor card that takes over. The 68000's /BR is a
//             wired-OR input for exactly that reason, so a push-pull
//             driver here fights whichever card is also asking.
//
//   /BGn      push-pull, one per slot, into a backplane pullup --
//             §6.1.4's "non-bussed" group, where the backplane provides
//             the pullup or pulldown each signal needs. The grant is
//             point to point: Buster drives exactly one card's /BG and
//             the card takes the bus by asserting /BGACK. This is the
//             pin that must NOT be wired-OR -- a grant that floated
//             would leave a card waiting forever, with no sign of why.
//
//   /OWN      OPEN DRAIN, and this is a correction: it was pushed-pull
//             here until the specification was read. §6.1.3 lists /OWN
//             with /BGACK, /CINH, /BERR, /DTACK, /RESET, /INT2, /INT6
//             and /HLT as the lines "shared via open collector or open
//             drain outputs rather than via tri-stated signals", which
//             a backplane resistor pulls high. A card asserts /OWN to
//             say it owns the bus, so Buster is not its only driver and
//             never was.
//
//   DOE, DDIR push-pull. These turn the data transceivers round when
//             the bus changes hands. DOE is a standard bussed signal
//             driven by the backplane (§6.1.1); DDIR is Buster's own
//             control of the transceivers and is not a connector
//             signal at all. Getting DDIR wrong does not float a bus,
//             it drives both sides of it: the transceiver and the card
//             push against each other for the length of a cycle.
//
// /BGACK, /AS, /DTACK and R/W are inputs here. /BGACK and /DTACK are in
// the open-collector group and /AS is a standard tri-state; Buster
// watches all three rather than driving them, and an input has no drive
// type.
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
    output wire logic             own_n,      // open drain
    output wire logic             doe,
    output wire logic             ddir
);

    logic cpu_br_core_n, own_core_n;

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
        .own_n    (own_core_n),
        .doe      (doe),
        .ddir     (ddir),
        .rw       (rw)
    );

    // Pull low or let go; never drive high. See doc/pads.md.
    assign cpu_br_n = cpu_br_core_n ? 1'bz : 1'b0;
    assign own_n    = own_core_n    ? 1'bz : 1'b0;

endmodule

`default_nettype wire
