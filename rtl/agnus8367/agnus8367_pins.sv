// agnus8367_pins.sv - Agnus's pads: the chip bus, the RGA bus, and the
// three-wire arbitration.
//
// Read doc/pads.md first. Pin NUMBERS are absent.
//
// Package: 84-pin PLCC (8367 in an A1000/A2000). Pin numbering: ABSENT.
//
// AGNUS IS THE HARD ONE, because it drives TWO buses and shares a third
// with the CPU:
//
//   D[15:0]   tri-state, three ways. Agnus answers reads of DMACONR,
//             VPOSR and VHPOSR; it drives data into chip RAM on a
//             blitter or disk write; and it reads the fetched word on
//             every other DMA cycle. DMACONR reads zero with DMA off
//             and VPOSR reads zero through the top field of a short
//             frame, so the value cannot say whether this chip is
//             answering -- which is what the core's `dout_oe` is for.
//
//   RGA[8:1]  push-pull, and this is the bus that makes the Amiga an
//             Amiga: Agnus puts a register address on it and Denise and
//             Paula decode it. Agnus is its only driver -- the chips at
//             the other end never answer on it -- so this is a plain
//             output, and the register WRITE strobe with it.
//
//             The data for those writes goes out on D[15:0] above,
//             which is why the two cannot be separated in a pad layer
//             and why `rga_data` and the memory data path are the same
//             sixteen pins on the real part.
//
//   the arbitration: /DBR tells Gary the chipset wants the bus and
//             /BLS asks for a blitter slowdown. On the real part these
//             are what stop the 68000; here they are the core's
//             `cpu_req`/`cpu_ack` pair, which is the same handshake one
//             level up. See "what this layer cannot supply".
//
// WHAT THIS LAYER CANNOT SUPPLY. Which pins carry the DMA handshakes to
// Paula, and what /DBR's timing is relative to the colour clock, is in
// the pinout document. The core's request/acknowledge pairs are carried
// through unchanged rather than renamed into pins that might not exist.
//
// An 8367 has NO DRAM CONTROLLER: the memory interface here is a word
// address and a request, and the RAS/CAS multiplexing is the board's
// job. Fat Agnus is the part that absorbed it; see
// rtl/agnus8367/agnus_fat_pins.sv.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus8367_pins #(
    parameter int ECS = 0,
    parameter int AGA = 0
) (
    input  var  logic         clk,
    input  var  logic         rst,
    input  var  logic         cck,
    input  var  logic         ntsc,
    input  var  logic         lace,

    // ---- external sync, for a genlock ----
    //
    // ERSY is BPLCON0's bit; the two resets are pins, active low, and
    // are INPUTS -- a genlock drives the Amiga's counters, not the
    // other way round. See doc/agnus8367.md.
    input  var  logic         ersy,
    input  var  logic         hsy_n,
    input  var  logic         vsy_n,

    // ---- the chip bus ----
    input  var  logic         cpu_we,
    input  var  logic [8:1]   cpu_addr,
    inout  tri   logic [15:0] d,          // tri-state, three ways

    // ---- the RGA bus, push-pull ----
    output wire logic         rga_we,
    output wire logic [8:1]   rga_addr,

    // ---- chip RAM ----
    output wire logic         mem_req,
    output wire logic         mem_wr,
    output wire logic [20:1]  mem_addr,
    input  var  logic [15:0]  mem_din,
    input  var  logic         mem_ack,

    // ---- Paula's DMA ----
    input  var  logic         dsk_req,
    input  var  logic [3:0]   aud_req,
    input  var  logic [3:0]   aud_reload,
    output wire logic         dsk_ack,
    output wire logic [3:0]   aud_ack,
    output wire logic [7:0]   spr_ack,

    // ---- the CPU's share of the bus ----
    input  var  logic         cpu_req,
    output wire logic         cpu_ack,

    // ---- the beam, to Denise and the video output ----
    output wire logic [8:0]   hpos,
    output wire logic [10:0]  vpos,
    output wire logic         line_start,
    output wire logic         diw_active,
    output wire logic         hsync,
    output wire logic         vsync,
    output wire logic         hblank,
    output wire logic         vblank,
    output wire logic         lof,
    output wire logic         lol,
    output wire logic         pal_mode,
    output wire logic         diw_line,
    output wire logic         refresh,
    output wire logic         mem_overrun,

    // ---- to Paula's interrupt controller ----
    output wire logic         int_vertb,
    output wire logic         int_blit
);

    logic [15:0] dout, rga_data, mem_dout;
    logic        dout_oe;

    agnus8367 #(.ECS(ECS), .AGA(AGA)) u_agnus (
        .clk         (clk),
        .rst         (rst),
        .cck         (cck),
        .ntsc        (ntsc),
        .lace        (lace),
        .ersy        (ersy),
        .hsy_n       (hsy_n),
        .vsy_n       (vsy_n),
        .cpu_we      (cpu_we),
        .cpu_addr    (cpu_addr),
        .cpu_din     (d),
        .dout        (dout),
        .dout_oe     (dout_oe),
        .rga_we      (rga_we),
        .rga_addr    (rga_addr),
        .rga_data    (rga_data),
        .mem_req     (mem_req),
        .mem_wr      (mem_wr),
        .mem_addr    (mem_addr),
        .mem_dout    (mem_dout),
        .mem_din     (mem_din),
        .mem_ack     (mem_ack),
        .dsk_req     (dsk_req),
        .aud_req     (aud_req),
        .aud_reload  (aud_reload),
        .dsk_ack     (dsk_ack),
        .aud_ack     (aud_ack),
        .spr_ack     (spr_ack),
        .cpu_req     (cpu_req),
        .cpu_ack     (cpu_ack),
        .hpos        (hpos),
        .vpos        (vpos),
        .line_start  (line_start),
        .diw_active  (diw_active),
        .hsync       (hsync),
        .vsync       (vsync),
        .hblank      (hblank),
        .vblank      (vblank),
        .lof         (lof),
        .lol         (lol),
        .pal_mode    (pal_mode),
        .diw_line    (diw_line),
        .refresh     (refresh),
        .mem_overrun (mem_overrun),
        .int_vertb   (int_vertb),
        .int_blit    (int_blit)
    );

    // THE THREE WAYS THIS CHIP DRIVES THE DATA BUS, in priority order:
    //
    //   1. a register write to Denise or Paula over the RGA bus, which
    //      carries its data on these same pins;
    //   2. a write into chip RAM -- the blitter's output, or a disk
    //      write;
    //   3. a read of one of its own three readable registers.
    //
    // Getting the order wrong matters in only one case, and it is a
    // case that happens: an RGA write in the same slot as a CPU read of
    // VHPOSR. The RGA write is the one with a deadline -- Denise is
    // latching it this slot -- so it wins, and the CPU's cycle is held
    // off by the arbitration rather than answered with the wrong value.
    assign d = rga_we               ? rga_data
             : (mem_req & mem_wr)   ? mem_dout
             : (dout_oe & ~cpu_we)  ? dout
                                    : 16'bz;

endmodule

`default_nettype wire
