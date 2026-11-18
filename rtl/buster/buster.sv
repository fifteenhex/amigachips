// buster.sv - Buster, the A2000's Zorro II bus controller.
//
// What Buster is for: letting something other than the CPU drive the
// bus. A Zorro II card -- a SCSI controller, an Ethernet card, a
// framebuffer -- can be a bus master, and when several of them want the
// bus at once somebody has to decide. That somebody is Buster, and the
// protocol it speaks to the CPU is the 68000's own three-wire bus
// arbitration, which is the part of this that is properly documented
// (M68000 User's Manual, "Bus Arbitration") rather than inferred.
//
// THE THREE WIRES, and the rules that make them work:
//
//   /BR    a master asks for the bus
//   /BG    the CPU says "you may have it after this cycle"
//   /BGACK a master says "I have it"
//
// The rules, from the CPU's manual and from what the bus physically
// requires:
//
//   * The CPU asserts /BG as soon as it sees /BR, but that is a promise
//     and not a handover: it may still be in the middle of a cycle.
//   * A master may only take the bus when /AS is negated (the current
//     cycle has finished), /DTACK is negated (so is the one before it),
//     and /BGACK is negated (nobody else has it). Taking it earlier
//     means two devices driving the address bus at once.
//   * /BG is released once /BGACK is asserted -- the promise has been
//     kept. It must not stay asserted, or the CPU thinks it still owes
//     the bus to somebody.
//
// FAIRNESS. With several cards requesting, this grants them in
// round-robin order starting after whoever went last. A fixed priority
// is simpler and is what a naive arbiter does, and it starves the
// high-numbered slots: a busy SCSI card in slot 1 can stop an Ethernet
// card in slot 4 from ever transferring. That is the kind of fault
// that gets blamed on the card.
//
// WHAT IS INFERRED AND WHAT IS NOT. The arbitration protocol above is
// documented. The per-slot request and grant lines are a model: whether
// the A2000's backplane gives each slot its own pair, or daisy-chains
// one pair through the slots, is an open question in doc/buster.md, and
// the core is parameterised in the number of slots so that either can
// be built on top of it. The buffer controls (/OWN and the direction
// and enable signals) are named from what the board physically needs --
// somebody has to turn the transceivers round when the bus changes
// hands -- rather than from a pinout.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module buster #(
    // Zorro II slots. The A2000 has five, plus two more that share the
    // video slot's space; seven is the most a backplane can have.
    parameter int SLOTS = 7
) (
    input  var logic             clk,
    input  var logic             rst,

    // ---- the cards ----
    input  var logic [SLOTS-1:0] br_n,       // /BRn: I want the bus
    output var logic [SLOTS-1:0] bg_n,       // /BGn: you may have it

    // ---- the CPU ----
    output var logic             cpu_br_n,   // /BR to the 68000
    input  var logic             cpu_bg_n,   // /BG from it
    input  var logic             bgack_n,    // /BGACK, driven by the master
    input  var logic             as_n,       // /AS
    input  var logic             dtack_n,    // /DTACK

    // ---- the buffers ----
    //
    // Somebody has to turn the transceivers round when the bus changes
    // hands, and that somebody is here.
    output var logic             own_n,      // a card owns the bus
    output var logic             doe,        // data buffers enabled
    output var logic             ddir,       // 1 = towards the card

    // Each slot's own /SLAVEn, pins 12 to 16 of the DIP-48 (see
    // rtl/buster/buster_pins.sv). NON-BUSSED, which is why this is a
    // vector and not a wire: the Zorro III specification's §6.1.4 says
    // the controller has each slot's separately, and the whole point of
    // that is below.
    input  var logic [SLOTS-1:0] slave_n,

    // A card is answering this cycle, and how many are.
    output var logic             any_slave,
    // Two cards answering one address, which the specification calls a
    // bus collision and says "should never happen in normal
    // operation". It happens when two cards are configured to the same
    // address, which is what a broken autoconfig chain produces.
    output var logic             collision,

    input  var logic             rw          // R/W as driven by whoever
                                             // has the bus
);

    localparam int SW = (SLOTS > 1) ? $clog2(SLOTS) : 1;

    // ---- who is asking -------------------------------------------------------
    //
    // /BR is open collector on the real bus, so any card can pull it.
    // Here each slot has its own line and the OR of them is what the
    // CPU sees.
    wire any_request = |(~br_n);

    assign cpu_br_n = ~any_request;

    // ---- the handover --------------------------------------------------------
    //
    // A grant may only be issued when the bus is actually free, which
    // is three conditions and not one. Checking fewer of them produces
    // an arbiter that works until the machine is busy.
    wire bus_free = ~cpu_bg_n & as_n & dtack_n & bgack_n;

    logic [SW-1:0] last;        // who went last, for round robin
    logic [SW-1:0] winner;
    logic          granted;     // a grant is out

    // Round robin: look at the slots in order starting after the one
    // that went last, and take the first that is asking.
    logic found;
    always_comb begin
        winner = last;
        found   = 1'b0;
        for (int i = 1; i <= SLOTS; i++) begin
            // The slot `i` places after whoever went last, wrapping.
            // Kept the width of the slot index rather than an int, so
            // there are no unused top bits to explain away.
            logic [SW-1:0] s;
            s = SW'((int'({1'b0, last}) + i) % SLOTS);
            if (!found && !br_n[s]) begin
                winner = s;
                found  = 1'b1;
            end
        end
    end

    always_ff @(posedge clk) begin
        if (rst) begin
            granted <= 1'b0;
            last    <= '0;
        end else if (granted) begin
            // The grant stays out until the card takes the bus, and
            // comes down then: /BGACK asserted means the handover has
            // happened, and holding the grant afterwards would let a
            // second card think it had been granted too.
            if (~bgack_n)
                granted <= 1'b0;
            // ...or until the card gives up asking. A card that
            // withdraws /BR before taking the bus is allowed to, and an
            // arbiter that waited for /BGACK for ever would hang.
            else if (br_n[last])
                granted <= 1'b0;
        end else if (found && bus_free && bgack_n) begin
            granted <= 1'b1;
            last    <= winner;
        end
    end

    // Only the slot being granted sees its /BG.
    always_comb begin
        bg_n = {SLOTS{1'b1}};
        if (granted)
            bg_n[last] = 1'b0;
    end

    // ---- who is answering ----------------------------------------------------
    //
    // /SLAVEn is a card saying "this address is mine". Having one per
    // slot rather than one bussed line is what lets the controller
    // COUNT them, and counting is the point: Super Buster's
    // specification (§6.1.4, quoted in rtl/superbuster/superbuster.sv)
    // says the controller raises /BERR if more than one slave responds
    // to an address. A controller with a single bussed /SLAVE could not
    // detect that at all.
    //
    // The same reasoning applies to this chip, which has the same
    // five non-bussed pins -- and it is why this core took them as a
    // vector the moment the pin table turned up. See doc/buster.md.
    wire [SLOTS-1:0] answering = ~slave_n;

    logic [3:0] answers;
    always_comb begin
        answers = 4'd0;
        for (int i = 0; i < SLOTS; i++)
            if (answering[i]) answers = answers + 4'd1;
    end

    assign any_slave = (answers != 4'd0);

    // Qualified by the cycle: two /SLAVEn lines low between cycles is
    // not a collision, it is two cards that have not released yet.
    assign collision = ~as_n & (answers > 4'd1);

    // ---- the buffers ---------------------------------------------------------
    //
    // /OWN is "a card has the bus", which is /BGACK: the card asserts
    // it when it takes over and releases it when it is finished. The
    // data buffers follow the direction of whoever is driving.
    assign own_n = bgack_n;

    // The data buffers are on while a cycle is happening, whoever is
    // driving it, and off between cycles so that two drivers can never
    // meet in the middle of a handover.
    assign doe  = ~as_n;

    // On a read the data comes from the Amiga side towards the card; on
    // a write it goes the other way. R/W is driven by whoever has the
    // bus, which is the point of taking it as an input rather than
    // deriving it.
    assign ddir = rw;

endmodule

`default_nettype wire
