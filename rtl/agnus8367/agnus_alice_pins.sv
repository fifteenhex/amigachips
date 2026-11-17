// agnus_alice_pins.sv - Alice's pads: the AGA Agnus, whose chip bus is
// the same sixteen pins doing four times the work.
//
// Read doc/pads.md first. Pin NUMBERS are absent.
//
// Package: 120-pin PQFP (8374 on the A1200, A4000 and CD32). Pin
// numbering: ABSENT.
//
// WHAT IS DIFFERENT from rtl/agnus8367/agnus_ecs_pins.sv:
//
//   FMODE           one more address this part answers at ($1FC), which
//                   is Alice's own register -- a Fat Agnus leaves it
//                   alone, and the AGA detection depends on that. The
//                   core's `dout_oe` includes it and the testbench
//                   checks the address set.
//
//   the wide fetch  FMODE makes a bitplane fetch 16, 32 or 64 bits,
//                   which is the SAME sixteen data pins used two or
//                   four times in consecutive slots rather than a wider
//                   bus. That is the whole trick of AGA's bandwidth and
//                   it is why the pad layer does not grow: the chip
//                   fetches more per slot by using the slot harder.
//
//   2 MB chip RAM   more multiplexing through the same ten DRAM address
//                   pins, as on ECS.
//
// The sprite fetch width is a RECORDED GAP -- it needs 64-bit sprite
// shifters in Lisa -- as is BPAGEM, chip RAM page mode. See
// doc/agnus_alice.md.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_alice_pins #(
    parameter int CHIP_RAM_512K = 4,
    parameter logic [6:0] CHIP_ID = 7'h22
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

    agnus_alice #(
        .CHIP_RAM_512K (CHIP_RAM_512K),
        .CHIP_ID       (CHIP_ID)
    ) u_alice (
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
        .ras_n       (ras_n),
        .cas_n       (cas_n),
        .dram_we_n   (dram_we_n),
        .dram_addr   (ra),
        .mem_din     (d),
        .mem_dout    (mem_dout),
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
