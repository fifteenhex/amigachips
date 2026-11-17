// superbuster_pins.sv - Super Buster's pads: the open-collector lines,
// the tri-stated bus group, and the buffer controls for a multiplexed
// bus.
//
// Read doc/pads.md first, and doc/zorro.md for the bus -- the drive
// types below are the Zorro III Bus Specification's §6.1 and not a
// reading of anything. The slot's 100 pins are in doc/zorro.md too.
//
// Package: 160-pin PQFP on the A3000 and A4000 (from photographs). Pin
// numbering: ABSENT -- which pin of this package carries each slot
// signal is not in that document.
//
// Super Buster has no registers and no data bus of its own: the Zorro
// III data path goes through transceivers that it *controls* rather
// than through the chip. (Its autoconfig and the A4000's own registers
// are Fat Gary's job.)
//
// DRIVE TYPES.
//
//   /OWN,     OPEN DRAIN, from §6.1.3's list -- "shared via open
//   /BERR     collector or open drain outputs rather than via
//             tri-stated signals", with a backplane resistor pulling
//             them high. /OWN was pushed-pull in this file until the
//             specification was read; /BERR has three drivers (this
//             controller's collision and timeout detection, a card
//             that finds a fault, and the 68030 in a double bus
//             fault), which is why it cannot be anything else.
//
//   /BR       open drain, to the CPU, and the Developer Notes §12.4
//             confirm it for the A3000's local bus: "The /BR line is
//             for secondary bus masters, and it is a time multiplexed
//             open collector line shared with a similar /BR output
//             from the Buster chip."
//
//   /MTCR,    STANDARD tri-state bus signals (§6.1.1), driven while
//   /CCS,     this controller owns the cycle and released when a card
//   /DS0-3    masters one -- which is what `cpu_master` says. /MTACK
//             is in the same group and is an INPUT here: §3.3 has the
//             master driving /MTCR and the slave answering with
//             /MTACK, and for a CPU cycle this chip is the master's
//             agent on the backplane.
//
//   /BGn      push-pull, one per slot into a backplane pullup --
//             §6.1.4's non-bussed group. A grant is point to point.
//
//   DOE       a standard bussed signal; ADDR_LATCH, ADDR_HOLD, DDIR,
//             DATA_LATCH and PHASE are this controller's own control
//             of the board's latches and transceivers and are not
//             connector signals at all.
//
//   the automatic /DTACK is open drain for the same reason /DTACK is:
//             a card may drive it instead, or as well.
//
// THE ADDRESS LATCH IS THE ONE TO GET RIGHT. A Zorro III cycle
// multiplexes address and data on the same lines, so the address exists
// at the slot for a few nanoseconds and then is gone; §3.1.2 has slaves
// latching it on the falling edge of /FCS. `addr_latch` is that pulse.
// A pad layer that inverted it, or stretched it into the data phase,
// would latch data as an address and the card would read or write a
// location derived from the data it was given -- which on a write is a
// DMA to whatever the data happened to look like.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module superbuster_pins #(
    parameter int SLOTS   = 7,
    parameter int TIMEOUT = 128
) (
    input  var  logic             clk,
    input  var  logic             rst,

    // ---- the Zorro II clocks, from the backplane ----
    input  var  logic             c7m_rise,
    input  var  logic             c7m_fall,
    input  var  logic             cdac_fall,

    // ---- arbitration ----
    input  var  logic [SLOTS-1:0] br_n,
    output wire logic [SLOTS-1:0] bg_n,       // push-pull, one each
    output wire logic             cpu_br_n,   // open drain
    input  var  logic             cpu_bg_n,
    input  var  logic             bgack_n,
    input  var  logic             as_n,
    input  var  logic             dtack_n,

    // ---- the cycle ----
    input  var  logic             fcs_n,
    input  var  logic             z3_cycle,
    input  var  logic             local_cycle,
    input  var  logic             cpu_master,
    input  var  logic             rw,
    input  var  logic             xrdy,
    input  var  logic [SLOTS-1:0] slave_n,

    // ---- multiple transfers ----
    input  var  logic             mt_want,
    input  var  logic             mtack_n,    // an input: the slave's
    output wire logic             mtcr_n,     // tri-state
    input  var  logic             xfer_done,

    // ---- the board ----
    output wire logic             addr_latch,
    output wire logic             addr_hold,
    output wire logic             doe,
    output wire logic             ddir,
    output wire logic             own_n,      // open drain
    output wire logic             ccs_n,      // tri-state
    output wire logic [3:0]       ds_n,       // tri-state
    output wire logic             data_latch,
    output wire logic             dtack_out_n,// open drain: the automatic one
    output wire logic             berr_n,     // open drain

    // ---- the schedule, for a backplane's debugging ----
    output wire logic [SLOTS-1:0] registered,
    output wire logic [2:0]       granted,
    output wire logic [2:0]       phase
);

    logic cpu_br_core_n, own_core_n, mtcr_core_n;
    logic ccs_core_n, adtack_core_n, berr_core_n;
    logic [3:0] ds_core_n;

    superbuster #(.SLOTS(SLOTS), .TIMEOUT(TIMEOUT)) u_sbuster (
        .clk          (clk),
        .rst          (rst),
        .c7m_rise     (c7m_rise),
        .c7m_fall     (c7m_fall),
        .cdac_fall    (cdac_fall),
        .br_n         (br_n),
        .bg_n         (bg_n),
        .cpu_br_n     (cpu_br_core_n),
        .cpu_bg_n     (cpu_bg_n),
        .bgack_n      (bgack_n),
        .as_n         (as_n),
        .dtack_n      (dtack_n),
        .fcs_n        (fcs_n),
        .z3_cycle     (z3_cycle),
        .local_cycle  (local_cycle),
        .cpu_master   (cpu_master),
        .rw           (rw),
        .xrdy         (xrdy),
        .slave_n      (slave_n),
        .mt_want      (mt_want),
        .mtack_n      (mtack_n),
        .mtcr_n       (mtcr_core_n),
        .xfer_done    (xfer_done),
        .addr_latch   (addr_latch),
        .addr_hold    (addr_hold),
        .doe          (doe),
        .ddir         (ddir),
        .own_n        (own_core_n),
        .ccs_n        (ccs_core_n),
        .ds_n         (ds_core_n),
        .data_latch   (data_latch),
        .auto_dtack_n (adtack_core_n),
        .berr_n       (berr_core_n),
        .registered   (registered),
        .granted      (granted),
        .phase        (phase)
    );

    // Pull low or let go; never drive high. See doc/pads.md.
    assign cpu_br_n    = cpu_br_core_n ? 1'bz : 1'b0;
    assign own_n       = own_core_n    ? 1'bz : 1'b0;
    assign berr_n      = berr_core_n   ? 1'bz : 1'b0;
    assign dtack_out_n = adtack_core_n ? 1'bz : 1'b0;

    // The standard group: driven while this controller is running the
    // cycle, released while a card masters one. A Zorro III card
    // driving /MTCR into a controller that was also driving it is two
    // F-series outputs on one line.
    assign mtcr_n = cpu_master ? mtcr_core_n : 1'bz;
    assign ccs_n  = cpu_master ? ccs_core_n  : 1'bz;
    assign ds_n   = cpu_master ? ds_core_n   : 4'bz;

endmodule

`default_nettype wire
