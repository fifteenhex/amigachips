// agnus_ecs_pins.sv - the ECS Fat Agnus's pads: a Fat Agnus's, with
// more address lines to the DRAM's worth of chip RAM and the
// programmable sync on the video pins.
//
// Read doc/pads.md first.
//
// PIN TABLE: the Fat Agnus one, in rtl/agnus8367/agnus_fat_pins.sv --
// an 8372A is pin-compatible with an 8372 in the 84-pin PLCC, and the
// A3000 Rev 9 schematic's U205 is an 8372 in that package. Compare it
// with rtl/agnus8367/agnus_alice_pins.sv to see what AGA does to the
// same pin ring.
//
// Package: 84-pin PLCC (8372A) or 120-pin PQFP (8375, A600 and A1200).
// **The two packages do not share a numbering**, which is why an 8375
// is not a drop-in for an 8372A even though it is the same chip inside,
// and the PQFP's numbering is not in any document here.
//
// WHAT IS DIFFERENT from rtl/agnus8367/agnus_fat_pins.sv:
//
//   the DRAM        1 MB or 2 MB of chip RAM instead of 512K, which is
//                   one more row address bit through the same ten pins
//                   -- the controller multiplexes further, the pads do
//                   not change. `CHIP_RAM_512K` is the parameter and
//                   doc/agnus_ecs.md has the decode.
//
//   HSYNC, VSYNC    PROGRAMMABLE and BIDIRECTIONAL: BEAMCON0 moves
//                   them, its polarity bits decide which way round they
//                   are ON THE PIN -- applied below -- and under ERSY a
//                   genlock drives them instead, which is why they are
//                   `inout` here. /CSYNC is composite sync and an
//                   output only. HCENTER, which positions the long
//                   field's vertical pulse, is in the counters. See
//                   doc/agnus_ecs.md.
//
//   the identification in VPOSR, which software reads to decide that
//                   the ECS features exist. It is driven here, on the
//                   same three readable addresses as an 8367's.
//
// Everything else -- the RGA bus, the shared data pins, the clocks --
// is the Fat Agnus's and is documented there.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_ecs_pins #(
    parameter int CHIP_RAM_512K = 2,
    parameter logic [6:0] CHIP_ID = 7'h20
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
    inout  tri  logic         hsy_n,
    inout  tri  logic         vsy_n,
    output wire logic         csy_n,

    // /LPEN (78), the light pen. An input: the pen pulses it when the
    // beam passes under it and the counters latch where that was. The
    // board has a pull-up, so an empty port reads high.
    input  var  logic         lp_n,
    // BPLCON0's LPEN bit, as `ersy` and `lace` arrive.
    input  var  logic         lpen,

    // ---- the chip bus, shared with the DRAM ----
    input  var  logic         cpu_we,
    input  var  logic [8:1]   cpu_addr,
    inout  tri   logic [15:0] d,          // tri-state

    // ---- the RGA bus, push-pull ----
    output wire logic         rga_we,
    output wire logic [8:1]   rga_addr,

    // ---- the DRAM, push-pull ----
    output wire logic         ras_n,
    output wire logic         cas_n,
    output wire logic         dram_we_n,
    output wire logic [9:0]   ra,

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

    // ---- the beam ----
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
    output wire logic         int_blit,

    // ---- the clocks ----
    output wire logic         clk_cck,
    output wire logic         clk_cpu
);

    logic [15:0] dout, rga_data, mem_dout;
    logic        dout_oe;


    logic       hsync_core, vsync_core, csync_core;
    logic [2:0] sync_true;   // BEAMCON0 2..0: CSYNCTRUE, VSYNCTRUE, HSYNCTRUE

    // /HSYNC (81), /VSYNC (79) AND /CSYNC (80) ARE PINS, and this pad
    // layer drives them. The two separate syncs are bidirectional -- a
    // genlock drives them under ERSY, which is the only place in this
    // project where a register bit decides a pin's direction -- and
    // composite sync is an output only, because a genlock supplies the
    // two it is made from.
    //
    // THE POLARITY IS A REGISTER BIT: BEAMCON0's HSYNCTRUE, VSYNCTRUE
    // and CSYNCTRUE make the respective pulse active HIGH, which is
    // what a monitor wanting positive sync needs and is part of how an
    // A3000 drives one. The bits belong in the pad layer and not in the
    // counters: what changes is the pin, not when the pulse happens.

    wire hsy_level = sync_true[0] ?  hsync_core : ~hsync_core;
    wire vsy_level = sync_true[1] ?  vsync_core : ~vsync_core;
    wire csy_level = sync_true[2] ?  csync_core : ~csync_core;

    assign hsy_n = ersy ? 1'bz : hsy_level;
    assign vsy_n = ersy ? 1'bz : vsy_level;
    assign csy_n = csy_level;

    assign hsync = hsync_core;
    assign vsync = vsync_core;

    agnus_ecs #(
        .CHIP_RAM_512K (CHIP_RAM_512K),
        .CHIP_ID       (CHIP_ID)
    ) u_ecs (
        .clk         (clk),
        .rst         (rst),
        .cck         (cck),
        .ntsc        (ntsc),
        .lace        (lace),
        .ersy        (ersy),
        .hsy_n       (hsy_n),
        .vsy_n       (vsy_n),
        .lp_n        (lp_n),
        .lpen        (lpen),
        .cpu_we      (cpu_we),
        .cpu_addr    (cpu_addr),
        .cpu_din     (d),
        .dout        (dout),
        .dout_oe     (dout_oe),
        .rga_we      (rga_we),
        .rga_addr    (rga_addr),
        .rga_data    (rga_data),
        .ras_n       (ras_n),
        .cas_n       (cas_n),
        .dram_we_n   (dram_we_n),
        .dram_addr   (ra),
        .mem_din     (d),
        .mem_dout    (mem_dout),
        .dsk_req     (dsk_req),
        // A disk read's word reaches memory over D in the disk slot
        // (DSKDATR); the pad layer does not model that bus turn-round.
        .dsk_wr      (1'b0),
        .dsk_dout    (16'd0),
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
        .hsync       (hsync_core),
        .vsync       (vsync_core),
        .csync       (csync_core),
        .sync_true   (sync_true),
        .hblank      (hblank),
        .vblank      (vblank),
        .lof         (lof),
        .lol         (lol),
        .pal_mode    (pal_mode),
        .int_vertb   (int_vertb),
        .int_blit    (int_blit),
        .diw_line    (diw_line),
        .refresh     (refresh),
        .mem_overrun (mem_overrun),
        .clk_cck     (clk_cck),
        .clk_cpu     (clk_cpu)
    );

    // The same three drivers as a Fat Agnus; see
    // rtl/agnus8367/agnus_fat_pins.sv for why the order is this one.
    assign d = rga_we                     ? rga_data
             : (~dram_we_n & ~cas_n)      ? mem_dout
             : (dout_oe & ~cpu_we)        ? dout
                                          : 16'bz;

endmodule

`default_nettype wire
