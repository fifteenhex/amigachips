// buster_pins.sv - Buster's pads: the two wired-OR lines, and the
// buffer controls.
//
// Read doc/pads.md first, and doc/zorro.md for the bus -- the drive
// types below are from the Zorro III Bus Specification's §6.1, which
// covers both buses on the shared 100-pin connector and is a primary
// document rather than a reading of one.
//
// PIN TABLE (DIP-48). Source: the Amiga 2000 Rev 6.2 schematic, sheet 9
// (U800), read off the symbol with tools/sym_pins.py: 44 pins. Fetched
// with Daniel's permission; the schematic is in
// /workspace/files/amigachips-refs/schematics/A2000_R6.pdf.
//
//     2 _BG1        3 _BG2        4 _BG3
//     5 _BG4        6 _BG5        7 _BR1
//     8 _BR2        9 _BR3       10 _BR4
//    11 _BR5       12 _SLAVE1    13 _SLAVE2
//    14 _SLAVE3    15 _SLAVE4    16 _SLAVE5
//    17 _BG        18 _CDAC      19 C1
//    20 C3         21 _C2        22 _C4
//    23 _GBG       26 _BEER      27 _BR
//    28 _CBR       29 _CBG       30 A19
//    31 A20        32 A21        33 A22
//    34 A23        35 READ       36 _AS
//    37 _LDS       38 _UDS       39 _BOSS
//    40 _OVR       41 _OWN       42 _RST
//    43 TEST       44 PTEST      45 _D2P
//    46 _DBOE      47 DOE
//
// FOUR PINS ARE NOT DRAWN -- 1, 24, 25 and 48 -- and in a DIP-48 those
// positions are where the supplies and the no-connects live. The
// symbol simply omits them, as this CAD style often does; they are
// left out here rather than assumed.
//
// WHAT THE TABLE SETTLES:
//
//   * **FIVE SLOTS, not seven.** _BR1.._BR5, _BG1.._BG5 and
//     _SLAVE1.._SLAVE5. This core's `SLOTS` parameter defaults to
//     seven, which is the most a backplane can have; an A2000's Buster
//     has five, and so does an A3000's Super Buster (see
//     rtl/superbuster/superbuster_pins.sv). Set the parameter to match
//     the machine.
//
//   * **each slot really does have its own /BR, /BG and /SLAVE**, which
//     is what the Zorro III specification's non-bussed group says and
//     what this core models. A daisy chain was never it.
//
//   * /OWN (41), DOE (47), _D2P (45) and _DBOE (46) are the buffer
//     controls -- so `own_n` and `doe` are real pin names, and the
//     direction control this core calls `ddir` is the pair _D2P and
//     _DBOE: "data to peripheral" and the buffer's output enable.
//
//   * the clocks are C1 (19), C3 (20), _C2 (21), _C4 (22) and _CDAC
//     (18) -- the colour clock phases Gary also takes.
//
//   * _CBR (28) and _CBG (29) are the CPU's bus request and grant,
//     separate from the slots' _BR (27) and _BG (17), and **_BOSS**
//     (39) is the A2000's "take the bus from the 68000" line, which
//     the A3000's Developer Notes also name.
//
//   * _GBG (23) is the Zorro III specification's /GBG, the Zorro II
//     name for /BCLR -- see doc/zorro.md's pin table, where slot pin
//     95 is /BCLR in Zorro III mode and /GBG in Zorro II mode.
//
//   * _BEER (26) is /BERR, spelled as the draughtsman typed it.
//
// Package: DIP-48.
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
    // Pins 12 to 16. NON-BUSSED, one per slot, and each is driven by
    // its card alone -- so they are inputs with nothing wired-OR about
    // them, unlike /BRn. That is what lets this chip count them.
    input  var  logic [SLOTS-1:0] slave_n,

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
    output wire logic             ddir,

    // ---- what the slaves say ----
    //
    // Push-pull, neither of them a bus line: `any_slave` reports that
    // a card has claimed this cycle, and `collision` that more than
    // one has, which the Zorro III specification says the controller
    // answers with /BERR. /BEER is pin 26 of this package and is
    // OPEN DRAIN -- shared with Gary and with every other thing that
    // can fault a cycle -- so the board's /BERR driver is the
    // collision's destination and not this output.
    output wire logic             any_slave,
    output wire logic             collision
);

    logic cpu_br_core_n, own_core_n;

    buster #(.SLOTS(SLOTS)) u_buster (
        .clk      (clk),
        .rst      (rst),
        .br_n     (br_n),
        .bg_n     (bg_n),
        .slave_n  (slave_n),
        .any_slave (any_slave),
        .collision (collision),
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
