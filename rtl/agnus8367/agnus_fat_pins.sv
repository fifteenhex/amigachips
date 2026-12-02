// agnus_fat_pins.sv - Fat Agnus's pads: everything an 8367 has, plus
// the DRAM's own pins and the machine's clocks.
//
// Read doc/pads.md first.
//
// PIN TABLE (PLCC-84). TWO SOURCES, and they disagree -- which is the
// most useful thing about having both.
//
// The table below is the **Amiga 3000 Rev 9 schematic**, sheet 5, U205
// ("8372 Fat Agnus, 2 MEG CHIP"), read off the symbol with
// tools/sym_pins.py: 84 of 84 pins, each exactly once.
//
//     1 DRD13       2 DRD12       3 DRD11
//     4 DRD10       5 DRD9        6 DRD8
//     7 DRD7        8 DRD6        9 DRD5
//    10 DRD4       11 DRD3       12 DRD2
//    13 DRD1       14 DRD0       15 VCC
//    16 _RESET     17 _INTR      18 DMAL
//    19 _BLISS     20 _BLIT      21 _WE
//    22 R/W        23 _REGEN     24 _AS
//    25 _RAMEN     26 RGA8       27 RGA7
//    28 RGA6       29 RGA5       30 RGA4
//    31 RGA3       32 RGA2       33 RGA1
//    34 28MHz      35 A20        36 _XCLKEN
//    37 _CDAC      38 7MHz       39 CCKQ
//    40 CCK        41 TEST       42 VSS1
//    43 DRA0       44 DRA1       45 DRA2
//    46 DRA3       47 DRA4       48 DRA5
//    49 DRA6       50 DRA7       51 DRA8
//    52 _LDS       53 _UDS       54 _CASL
//    55 _CASU      56 DRA9       57 _RAS
//    58 VSS2       59 A19        60 A1
//    61 A2         62 A3         63 A4
//    64 A5         65 A6         66 A7
//    67 A8         68 A9         69 A10
//    70 A11        71 A12        72 A13
//    73 A14        74 A15        75 A16
//    76 A17        77 A18        78 _LPEN
//    79 _VSYNC     80 _CSYNC     81 _HSYNC
//    82 VSS3       83 DRD15      84 DRD14
//
// The other source is the *Amiga Hardware Reference Manual*'s Appendix
// J, "Custom Chip Pin Allocation List". It is **damaged**: it gives pin
// 18 as DMAL *and* RD1 *and* RST*, and omits pins 15, 16, 42, 58, 82
// and 83 entirely. The schematic repairs exactly those:
//
//   18 = DMAL      (the appendix's RD1 and RST* entries are the damage)
//   16 = _RESET    (which is where RST* belongs)
//   15 = VCC,  42 = VSS1,  58 = VSS2,  82 = VSS3
//   83 = DRD15, 84 = DRD14
//
// AND THEY DISAGREE IN THREE PLACES, none of which can be resolved from
// here, so all three are recorded rather than chosen:
//
//   * **pin 35.** The appendix says XCLK, the schematic says A20. Both
//     are plausible -- XCLKEN* is at 36 in both -- and a part that took
//     an alternate clock on a pin the A3000 uses as an address line
//     would be two different chips with one number.
//   * **pins 56 and 57.** The appendix has RAS1* and RAS0*, two banks;
//     the schematic has DRA9 and a single _RAS. That is consistent with
//     what the two documents are *for*: a 2 MB chip RAM needs a ninth
//     DRAM address line, and getting it by giving up the second /RAS
//     is exactly the trade an 8372 would make over an 8371.
//   * **pins 1-14.** The appendix calls them RD15-RD2; the schematic
//     has DRD13 down to DRD0, with DRD15 and DRD14 at 83 and 84. The
//     appendix's range is off by two, or its numbering runs the other
//     way.
//
// Where the two agree, they agree exactly: /LDS and /UDS at 52 and 53,
// /CASL and /CASU at 54 and 55, RGA8-RGA1 at 26-33, 28MHz at 34, CDAC*
// at 37, 7MHz at 38, CCKQ at 39, CCK at 40, TEST at 41, and the address
// bus from 59 to 77.
//
// THE ADDRESS BUS ORDER IS WORTH NOTING: 59 is A19 and then 60-77 are
// A1 up to A18. The appendix's "59-77 A19-A1" reads as a descending
// run and the schematic shows it is not.
//
// FOUR THINGS THE TABLE SETTLES, and each changes what a replacement// FOUR THINGS THE TABLE SETTLES, and each changes what a replacement
// would have to do:
//
//   * **the RGA bus is an OUTPUT here** where the 8367's is I/O. A Fat
//     Agnus has the processor address bus on its own pins (A19-A1,
//     59-77) and decodes register accesses internally, so it never has
//     to listen on RGA. This core takes `cpu_addr` as the register
//     address, which is the 8367's arrangement; the A19-A1 input and
//     the internal decode are a RECORDED GAP.
//
//   * **there are TWO /CAS and TWO /RAS pins.** /CASL and /CASU are the
//     byte strobes -- which is how a 16-bit DRAM array does byte writes
//     -- and /RAS0 and /RAS1 are two banks. This core has one of each,
//     so a build needs the byte strobes derived from the data strobes
//     (pins 52, 53) and the bank from the top address bit. RECORDED
//     GAP.
//
//   * **the clocks are OUTPUTS and the crystal is the input.** 28 MHz
//     in on pin 34, 7 MHz and CCK and CCKQ and CDAC* out. So the whole
//     machine's timing comes from this chip, which is why a dead Fat
//     Agnus takes the machine with it rather than just the video. This
//     core emits ENABLES (`clk_cck`, `clk_cpu`) off a faster clock,
//     which is right for an FPGA and is not what the part does.
//
//   * **XCLK and XCLKEN* exist**, pins 35 and 36: an alternate master
//     clock and its enable. That is the genlock input the A4000/A3000
//     Hardware Developer Notes §15.3 requires -- "the genlock device
//     must also provide the Amiga with a system clock that is
//     synchronized with the external video", 28.63636 MHz for NTSC and
//     28.375156 MHz for PAL. Nothing here generates or selects a clock,
//     so both are a RECORDED GAP.
//
// Package: 84-pin PLCC (8370/8371, and the 8372A/8375 which are
// pin-compatible in the same package; the 8375's 120-pin PQFP in an
// A600 or A1200 has a different numbering that this table does not
// give).
//
// Fat Agnus is an 8367 with the DRAM controller and the clock generator
// absorbed into it, which is what made the A500 possible: one chip
// instead of three and a fistful of discrete logic. Its pads are
// therefore the 8367's plus two groups.
//
// THE DRAM, and this is a group where the drive types are not a
// judgement call -- a DRAM array is point to point and Fat Agnus is its
// only driver:
//
//   /RAS      push-pull, pins 56 and 57 on the real part -- two banks.
//   /CAS      push-pull, pins 54 and 55 -- the two byte strobes.
//   /WE       push-pull, pin 21 (RRW).
//   RA[9:0]   push-pull, pins 43-51 (MA0-MA8, nine of them): THE
//             MULTIPLEXED ADDRESS. The row goes out
//             first and then the column on the same ten pins, which is
//             the whole reason DRAM has half as many address pins as it
//             has address bits -- and the reason the controller has to
//             be a state machine rather than a decoder.
//   D[15:0]   tri-state, shared with the chip bus above, because on
//             this part the chip RAM and the custom chips are on the
//             SAME sixteen pins. That is what "chip RAM" means: the
//             memory is on the chip bus, not on the CPU's.
//
// THE CLOCKS:
//
//   CCK       push-pull, the 3.58 MHz colour clock, which every other
//             custom chip takes its timing from.
//   CPU clock push-pull, 7.16 MHz, which is the 68000's clock on an
//             A500 -- and is generated here, which is why a Fat Agnus
//             that has died takes the whole machine with it rather
//             than just the video.
//
// The core generates both as enables (`clk_cck`, `clk_cpu`) off a
// faster clock, which is right for an FPGA and is NOT what the real
// part does: it divides a 28 MHz crystal and puts out real clocks. A
// drop-in replacement has to produce the clock itself, with the phase
// relationship the board expects -- which is in the pinout document,
// and is the single most timing-critical thing in this project. See
// doc/agnus8367.md.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_fat_pins #(
    parameter int CHIP_RAM_512K = 1,
    parameter int ECS           = 0,
    parameter int AGA           = 0,
    parameter logic [6:0] CHIP_ID = 7'h00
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

    agnus_fat #(
        .CHIP_RAM_512K (CHIP_RAM_512K),
        .ECS           (ECS),
        .AGA           (AGA),
        .CHIP_ID       (CHIP_ID)
    ) u_fat (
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

    // The same three drivers as the 8367, with the DRAM write in place
    // of the generic memory write: the chip RAM is on these pins.
    assign d = rga_we                     ? rga_data
             : (~dram_we_n & ~cas_n)      ? mem_dout
             : (dout_oe & ~cpu_we)        ? dout
                                          : 16'bz;

endmodule

`default_nettype wire
