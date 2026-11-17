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
//   /CBACK,  TRI-STATE, both of them, and this replaces a guess. This
//   /STERM   file used to drive /CBACK open-drain on the reasoning that
//            several memories might answer a burst request. The
//            A4000/A3000 Hardware Developer Notes §11.1 settles it:
//            "Assertion of /WAIT will keep /STERM, /CBACK, etc.
//            tristated by BUSTER or RAMSEY and may be controlled by the
//            cache control logic." Tri-stated, by name, with /WAIT as
//            the enable -- so the pads are a tri-state pair and the
//            core supplies `term_oe`.
//
//            Why it matters: a 68030 allows 18 ns to decide a cache
//            hit, so a local-bus cache asserts /STERM before it knows
//            and reruns the cycle with /HALT and /BERR if it missed.
//            An open-drain /STERM could not be taken over that way.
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

    // ---- the 68030's burst handshake and termination ----
    input  var  logic        cbreq_n,
    output wire logic        cback_n,     // tri-state, /WAIT releases it
    output wire logic        sterm_n,     // tri-state, likewise
    input  var  logic        wait_n,      // a cache is claiming the cycle

    // ---- the DRAM ----
    output wire logic        ras_n,
    output wire logic        cas_n,
    output wire logic        we_n,
    output wire logic [10:0] ra,
    output wire logic        refresh_cyc
);

    logic [7:0] dout;
    logic       dout_oe;
    logic       cback_core_n, sterm_core_n, term_oe;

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
        .wait_n      (wait_n),
        .sterm_n     (sterm_core_n),
        .term_oe     (term_oe),
        .ras_n       (ras_n),
        .cas_n       (cas_n),
        .we_n        (we_n),
        .dram_addr   (ra),
        .refresh_cyc (refresh_cyc)
    );

    // The data bus, driven only while answering a read of one of this
    // chip's own registers -- which is what `dout_oe` means.
    assign d = dout_oe ? dout : 8'bz;

    // Driven both ways while this chip owns them, released while a
    // cache does. Not open drain: see the note above.
    assign cback_n = term_oe ? cback_core_n : 1'bz;
    assign sterm_n = term_oe ? sterm_core_n : 1'bz;

endmodule

`default_nettype wire
