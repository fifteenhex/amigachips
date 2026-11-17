// superbuster_pins.sv - Super Buster's pads: one wired-OR line to the
// CPU, one to the cards, and the buffer controls for a multiplexed bus.
//
// Read doc/pads.md first. Pin NUMBERS are absent.
//
// Package: 160-pin PQFP on the A3000 and A4000 (from photographs). Pin
// numbering: ABSENT.
//
// Like Buster, Super Buster has no registers and no data bus of its
// own: the Zorro III data path goes through transceivers that it
// *controls* rather than through the chip. (Its autoconfig and the
// A4000's own registers are Fat Gary's job.)
//
// DRIVE TYPES.
//
//   /BR       open drain, to the CPU. Every requester in the machine
//             drives it; see rtl/buster/buster_pins.sv for the same
//             line on the A2000.
//
//   /MTACK    open drain, INFERRED. A Zorro III card asks for another
//             transfer with /MTCR and the answer comes back on /MTACK;
//             on a backplane where the answering device can be the
//             motherboard or another card, the line has to be wired-OR.
//             The Zorro III specification would settle it and is not on
//             this machine -- so this is the safe reading, labelled.
//
//   /BGn      push-pull, one per slot: a grant is point to point.
//
//   DOE, DDIR, /OWN, ADDR_LATCH, /CCS, PHASE[1:0]  push-pull.
//
// THE ADDRESS LATCH IS THE ONE TO GET RIGHT. A Zorro III cycle
// multiplexes address and data on the same lines, so the address exists
// at the slot for a few nanoseconds and then is gone. `addr_latch` is
// the pulse that captures it. A pad layer that inverted it, or
// stretched it into the data phase, would latch data as an address and
// the card would read or write a location derived from the data it was
// given -- which on a write is a DMA to whatever the data happened to
// look like. Of everything in this project, that is the failure with
// the worst consequences on real hardware, which is why the core keeps
// the phase as an explicit output and the testbench walks it.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module superbuster_pins #(
    parameter int SLOTS = 7
) (
    input  var  logic             clk,
    input  var  logic             rst,

    // ---- arbitration ----
    input  var  logic [SLOTS-1:0] br_n,
    output wire logic [SLOTS-1:0] bg_n,       // push-pull, one each
    output wire logic             cpu_br_n,   // open drain
    input  var  logic             cpu_bg_n,
    input  var  logic             bgack_n,
    input  var  logic             as_n,
    input  var  logic             dtack_n,

    // ---- the Zorro III cycle ----
    input  var  logic             fcs_n,
    input  var  logic             z3_cycle,
    input  var  logic             rw,
    input  var  logic             slave_n,
    input  var  logic             mtcr_n,
    output wire logic             mtack_n,    // open drain
    output wire logic             addr_latch,
    output wire logic             doe,
    output wire logic             ddir,
    output wire logic             own_n,
    output wire logic             ccs_n,
    output wire logic [1:0]       phase
);

    logic cpu_br_core_n, mtack_core_n;

    superbuster #(.SLOTS(SLOTS)) u_sbuster (
        .clk        (clk),
        .rst        (rst),
        .br_n       (br_n),
        .bg_n       (bg_n),
        .cpu_br_n   (cpu_br_core_n),
        .cpu_bg_n   (cpu_bg_n),
        .bgack_n    (bgack_n),
        .as_n       (as_n),
        .dtack_n    (dtack_n),
        .fcs_n      (fcs_n),
        .z3_cycle   (z3_cycle),
        .rw         (rw),
        .slave_n    (slave_n),
        .mtcr_n     (mtcr_n),
        .mtack_n    (mtack_core_n),
        .addr_latch (addr_latch),
        .doe        (doe),
        .ddir       (ddir),
        .own_n      (own_n),
        .ccs_n      (ccs_n),
        .phase      (phase)
    );

    // Pull low or let go; never drive high. See doc/pads.md.
    assign cpu_br_n = cpu_br_core_n ? 1'bz : 1'b0;
    assign mtack_n  = mtack_core_n  ? 1'bz : 1'b0;

endmodule

`default_nettype wire
