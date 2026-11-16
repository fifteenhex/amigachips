// superbuster.sv - Super Buster, the A3000/A4000 Zorro III bus
// controller.
//
// Buster's job on a 32-bit backplane. Two things make it a different
// chip rather than a bigger one:
//
//   THE BUS IS MULTIPLEXED. A Zorro III cycle puts the ADDRESS on the
//   data lines first and the data afterwards, which is how 32 bits of
//   address and 32 of data fit a connector built for 24 and 16. So a
//   cycle has phases, and something has to sequence them and latch the
//   address at the right moment. On Zorro II the address and data had
//   their own pins and there was nothing to sequence.
//
//   IT HAS TO DO BOTH. An A3000's slots take Zorro II cards as well,
//   and the same connector carries both protocols. Which one a cycle
//   uses is decided per cycle, not per machine, so this chip contains
//   Buster as well as itself.
//
// WHAT IS MODELLED AND WHAT IS KNOWN. The arbitration is the 68000's
// three-wire protocol, documented in the CPU's manual and the same as
// Buster's -- see doc/buster.md, and note that this core keeps the
// round-robin fairness for the same reason. The cycle PHASES below are
// a model: the Zorro III specification (the "Zorro III Bus
// Specification" in Commodore's Hardware Developer documents) is not on
// this machine, so the signal NAMES here are the ones the bus is
// universally described with and their TIMING is the simplest
// arrangement that is self-consistent. doc/superbuster.md says which is
// which, and nothing about the phase lengths is relied on by anything
// else in this project.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module superbuster #(
    // Zorro III slots.
    parameter int SLOTS = 7
) (
    input  var logic             clk,
    input  var logic             rst,

    // ---- arbitration, exactly as Buster ----
    input  var logic [SLOTS-1:0] br_n,
    output var logic [SLOTS-1:0] bg_n,
    output var logic             cpu_br_n,
    input  var logic             cpu_bg_n,
    input  var logic             bgack_n,
    input  var logic             as_n,
    input  var logic             dtack_n,

    // ---- the cycle ----
    //
    // /FCS -- "full cycle strobe" -- frames a Zorro III cycle: it goes
    // low for the whole of one, address phase and data phase together.
    // /CCS is the Zorro II compatibility strobe, which is /AS by
    // another name.
    input  var logic             fcs_n,
    input  var logic             z3_cycle,    // this is a Zorro III cycle
    input  var logic             rw,
    input  var logic             slave_n,     // a card has claimed it
    input  var logic             mtcr_n,      // another transfer, please
    output var logic             mtack_n,     // ...granted

    // ---- what the backplane needs doing ----
    output var logic             addr_latch,  // latch the address NOW
    output var logic             doe,         // data buffers enabled
    output var logic             ddir,        // 1 = towards the card
    output var logic             own_n,       // a card owns the bus
    output var logic             ccs_n,       // Zorro II strobe, passed on

    // ---- for a testbench, and for anyone debugging a backplane ----
    output var logic [1:0]       phase
);

    // ---- the arbiter ---------------------------------------------------------
    //
    // The same as Buster's, and deliberately so: the protocol is the
    // CPU's, not the backplane's, and it did not change between Zorro
    // II and Zorro III. Instantiated rather than copied, because a
    // second copy of an arbiter is a second set of the same bugs.
    // Its buffer outputs are left unconnected on purpose: the
    // multiplexed bus has its own rules about when the data buffers may
    // be on, and they are below. /OWN is the same question on both
    // buses -- "has a card taken it?" -- so that one comes from the
    // arbiter.
    buster #(.SLOTS(SLOTS)) u_arb (
        .clk(clk), .rst(rst),
        .br_n(br_n), .bg_n(bg_n),
        .cpu_br_n(cpu_br_n), .cpu_bg_n(cpu_bg_n),
        .bgack_n(bgack_n), .as_n(as_n), .dtack_n(dtack_n),
        .own_n(own_n), .doe(), .ddir(),
        .rw(rw)
    );

    // ---- the cycle phases ----------------------------------------------------
    //
    // P_IDLE    nothing happening; /FCS high
    // P_ADDR    /FCS low, the ADDRESS is on the multiplexed bus
    // P_DATA    the address has been latched; the data is on the bus
    // P_MULTI   a multiple-transfer cycle: more data, same row
    //
    // The address phase is one clock long here. On the real bus its
    // length is a timing specification rather than a state, and a card
    // latches the address on /FCS falling; what matters for a
    // recreation is that the latch pulse happens once, at the start,
    // and that the data buffers are NOT enabled while the address is
    // on the wires. Enabling them then is the failure that matters: the
    // card's data driver and the address would meet.
    localparam logic [1:0] P_IDLE  = 2'd0;
    localparam logic [1:0] P_ADDR  = 2'd1;
    localparam logic [1:0] P_DATA  = 2'd2;
    localparam logic [1:0] P_MULTI = 2'd3;

    logic [1:0] ph;
    logic       latch_q;
    logic       mtack_q;

    always_ff @(posedge clk) begin
        if (rst) begin
            ph      <= P_IDLE;
            latch_q <= 1'b0;
            mtack_q <= 1'b0;
        end else begin
            latch_q <= 1'b0;
            mtack_q <= 1'b0;

            unique case (ph)
            P_IDLE: begin
                // A Zorro III cycle begins when /FCS falls. A Zorro II
                // cycle has no address phase at all -- the address has
                // its own pins -- so it goes straight to data.
                if (~fcs_n) begin
                    if (z3_cycle) begin
                        ph      <= P_ADDR;
                        latch_q <= 1'b1;
                    end else begin
                        ph <= P_DATA;
                    end
                end
            end

            P_ADDR: begin
                // One clock with the address on the bus and the data
                // buffers off, then the data phase.
                ph <= P_DATA;
            end

            P_DATA: begin
                if (fcs_n) begin
                    ph <= P_IDLE;
                end else if (~mtcr_n && ~slave_n && z3_cycle) begin
                    // The card wants another transfer without a new
                    // address phase -- which is the whole point of a
                    // multiple-transfer cycle, and why a Zorro III card
                    // can move a block of data faster than a Zorro II
                    // one. It is only offered to a card that has
                    // claimed the cycle.
                    ph      <= P_MULTI;
                    mtack_q <= 1'b1;
                end
            end

            P_MULTI: begin
                if (fcs_n)
                    ph <= P_IDLE;
                else if (mtcr_n)
                    ph <= P_DATA;    // that was the last one
                else
                    mtack_q <= 1'b1; // and another
            end
            endcase
        end
    end

    assign phase      = ph;
    assign addr_latch = latch_q;
    assign mtack_n    = ~mtack_q;

    // THE DATA BUFFERS ARE OFF DURING THE ADDRESS PHASE. That is the
    // one rule in this module that is not a guess: the address is on
    // the same wires, so enabling the data buffers would have two
    // things driving them.
    assign doe = (ph == P_DATA) | (ph == P_MULTI);

    // Direction follows R/W, as on Zorro II.
    assign ddir = rw;

    // The Zorro II strobe is passed through, because a Zorro II card in
    // an A3000 slot still expects /AS to arrive.
    assign ccs_n = z3_cycle ? 1'b1 : as_n;

endmodule

`default_nettype wire
