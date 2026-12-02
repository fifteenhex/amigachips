// agnus_alice_pins.sv - Alice's pads: the AGA Agnus, whose chip bus is
// the same sixteen pins doing four times the work.
//
// Read doc/pads.md first.
//
// PIN TABLE (PLCC-84). Source: the Amiga 4000 Rev B schematic, sheet 5
// (U211, "ALICE"), read off the symbol with tools/sym_pins.py: 84 of
// 84 pins, each exactly once. A copy of the schematic is in
// /workspace/files/amigachips-refs/schematics/A4000_Rb.pdf.
//
//     1 DRD13      2 DRD12      3 DRD11
//     4 DRD10      5 DRD9       6 DRD8
//     7 DRD7       8 DRD6       9 DRD5
//    10 DRD4      11 DRD3      12 DRD2
//    13 DRD1      14 DRD0      15 VDD1
//    16 _RESET    17 _INTR     18 DMAL
//    19 _BLS      20 _DBR      21 RR_W
//    22 PR_W      23 _REGEN    24 A21
//    25 _RAMEN    26 RGA8      27 RGA7
//    28 RGA6      29 RGA5      30 RGA4
//    31 RGA3      32 RGA2      33 RGA1
//    34 SCLK      35 A20       36 14MHz
//    37 _CDAC     38 C7M       39 CCKQ
//    40 CCK       41 N_P       42 VSS1
//    43 DRA0      44 DRA1      45 DRA2
//    46 DRA3      47 DRA4      48 DRA5
//    49 DRA6      50 DRA7      51 DRA8
//    52 VDD2      53 A22       54 _CAS
//    55 DRA10     56 DRA9      57 _RAS
//    58 VSS2      59 A19       60 A1
//    61 A2        62 A3        63 A4
//    64 A5        65 A6        66 A7
//    67 A8        68 A9        69 A10
//    70 A11       71 A12       72 A13
//    73 A14       74 A15       75 A16
//    76 A17       77 A18       78 _LPEN
//    79 _VSYNC    80 _CSYNC    81 _HSYNC
//    82 VSS3      83 DRD15     84 DRD14
//
// COMPARE IT WITH FAT AGNUS'S, because the two are the same pin ring
// with AGA's differences cut into it -- DRD, RGA, A1-A20, /LPEN and the
// sync pins are all at the same numbers:
//
//   24   Fat Agnus /AS      -> Alice **A21**
//   53   Fat Agnus /UDS     -> Alice **A22**   (2 MB of chip RAM)
//   55   Fat Agnus /CASU    -> Alice **DRA10** (one more DRAM address)
//   34   Fat Agnus 28MHz    -> Alice SCLK
//   36   Fat Agnus /XCLKEN  -> Alice 14MHz
//   41   Fat Agnus TEST     -> Alice **N_P** (NTSC/PAL select)
//   21,22 /WE and R/W       -> Alice RR_W and PR_W
//
// So Alice gives up the processor data strobes and the second /CAS to
// get two more address lines and a tenth DRAM address -- which is
// exactly the trade 2 MB of chip RAM needs, and the same kind of trade
// the 8372 made over the 8371 (see agnus_fat_pins.sv).
//
// Package: PLCC-84 by the symbol's pin count. This file previously
// guessed a 120-pin PQFP from photographs; the A4000's Alice is in an
// 84-pin package on this board.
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
// Both of the gaps this note used to record are closed: the SPRITE
// fetch width (FMODE 3..2) is implemented in agnus_bpldma.sv and
// agnus_sprdma.sv with Lisa's 64-bit sprite shifters at the other end,
// and so is BPAGEM, chip RAM page mode. See doc/agnus_alice.md.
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
        .mem_din_w   (64'd0),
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
