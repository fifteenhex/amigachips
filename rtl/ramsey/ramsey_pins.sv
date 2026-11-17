// ramsey_pins.sv - Ramsey's pads: the register data bus, the wired-OR
// burst acknowledgement, and the DRAM strobes.
//
// Read doc/pads.md first. The short version: this layer says which pins
// are bidirectional, what drive type each shared line has, and nothing
// about pin NUMBERS -- Ramsey's pinout is not in any document on this
// machine, so the mapping belongs in a constraints file written by
// somebody who has one.
//
// Package: 160-pin PQFP (from photographs of A3000 and A4000 boards).
// Pin numbering: ABSENT.
//
// DRIVE TYPES.
//
//   D[7:0]   tri-state. Driven only while this chip's own register is
//            being read. Ramsey has four registers and shares the bus
//            with every other device in $00DExxxx; a bus driven one
//            cycle past the end of a read is a collision with whatever
//            answers next.
//
//   /CBACK   open drain, INFERRED. The MC68030 User's Manual has it as
//            an input to the CPU driven by the memory that can supply a
//            burst, and in a machine where more than one decoder can
//            answer -- motherboard RAM here, a Zorro III card's own
//            cache line elsewhere -- the line has to be wired-OR or two
//            memories fight over it. Nothing on hand states Ramsey's
//            output stage, so this is the safe reading and is labelled
//            as a reading.
//
//   /RAS, /CAS, /WE, RA[10:0], and the refresh flag: push-pull. These
//            go to the DRAM and to nothing else, and Ramsey is their
//            only driver -- that is the whole point of a DRAM
//            controller.
//
// WHAT THIS LAYER CANNOT SUPPLY. The core takes its memory accesses as
// a `mem_req`/`mem_ack` pair, and the real chip does not have those
// pins: it watches the 68030 bus and the selects from Fat Gary and
// works out the access itself. Those are carried straight through here
// rather than invented, because the real interface is bus timing and
// bus timing is what the missing document contains. See doc/ramsey.md.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module ramsey_pins #(
    parameter logic [7:0] VERSION   = 8'h0F,
    parameter int         REFRESH_0 = 154,
    parameter int         REFRESH_1 = 238,
    parameter int         REFRESH_2 = 380
) (
    input  var  logic        clk,
    input  var  logic        rst,

    // ---- the register port ----
    input  var  logic [23:1] addr,
    input  var  logic        as_n,
    input  var  logic        rw,          // 1 = read
    inout  tri   logic [7:0] d,           // tri-state

    // ---- the access, which on the real part comes off the bus ----
    input  var  logic        mem_req,
    input  var  logic        mem_wr,
    input  var  logic [23:2] mem_addr,
    output wire logic        mem_ack,

    // ---- the 68030's burst handshake ----
    input  var  logic        cbreq_n,
    output wire logic        cback_n,     // open drain

    // ---- the DRAM ----
    output wire logic        ras_n,
    output wire logic        cas_n,
    output wire logic        we_n,
    output wire logic [10:0] ra,
    output wire logic        refresh_cyc
);

    logic [7:0] dout;
    logic       dout_oe;
    logic       cback_core_n;

    ramsey #(
        .VERSION   (VERSION),
        .REFRESH_0 (REFRESH_0),
        .REFRESH_1 (REFRESH_1),
        .REFRESH_2 (REFRESH_2)
    ) u_ramsey (
        .clk         (clk),
        .rst         (rst),
        .addr        (addr),
        .as_n        (as_n),
        .rw          (rw),
        .din         (d),
        .dout        (dout),
        .dout_oe     (dout_oe),
        .mem_req     (mem_req),
        .mem_wr      (mem_wr),
        .mem_addr    (mem_addr),
        .mem_ack     (mem_ack),
        .cbreq_n     (cbreq_n),
        .cback_n     (cback_core_n),
        .ras_n       (ras_n),
        .cas_n       (cas_n),
        .we_n        (we_n),
        .dram_addr   (ra),
        .refresh_cyc (refresh_cyc)
    );

    // The data bus, driven only while answering a read of one of this
    // chip's own registers -- which is what `dout_oe` means.
    assign d = dout_oe ? dout : 8'bz;

    // Pull low or let go; never drive high. See doc/pads.md.
    assign cback_n = cback_core_n ? 1'bz : 1'b0;

endmodule

`default_nettype wire
