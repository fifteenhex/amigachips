// budgie_pins.sv - Budgie's pads: the selects, and the two wired-OR
// lines that end a cycle.
//
// Read doc/pads.md first.
//
// PIN TABLE: **PARTIAL, 87 of 128 pins.** Source: the Amiga 1200 Rev 2
// schematic, U20 ("BUDGIE", part 391425), sheet 4, read off the symbol
// with tools/sym_pins.py. The symbol's highest pin is 127, so the part
// is a 128-pin package; the forty-odd not listed are on a fragment of
// the symbol that has not been located -- sheet 12 carries a "BUS PART"
// note for the same U20 and its area is crowded with buffers.
//
// Listed anyway, with the count stated, because a partial table that
// says so is useful and a completed one would be a fabrication:
//
//     2 D(7)        3 D(6)        4 D(5)
//     5 D(4)        6 D(3)        7 D(2)
//     8 D(1)        9 D(0)       11 UDS_
//    12 LDS_       13 DS_        14 A(1)
//    15 A(0)       16 SIZE_1     17 SIZE_0
//    18 R_W        19 CAS_XX_    20 CAS_LL_
//    21 CAS_LM_    22 CAS_UM_    23 CAS_UU_
//    24 CAS_       26 RAS_0_     27 RAS_1_
//    28 RAS_       29 DRA(0)     30 BWE_
//    31 WE_        34 DBR_       37 DRD(0)
//    38 DRD(1)     39 DRD(2)     40 DRD(3)
//    41 DRD(4)     42 DRD(5)     43 DRD(6)
//    44 DRD(7)     46 DRD(8)     47 DRD(9)
//    48 DRD(10)    49 DRD(11)    50 DRD(12)
//    51 DRD(13)    52 DRD(14)    53 DRD(15)
//    55 DRD(16)    56 DRD(17)    57 DRD(18)
//    58 DRD(19)    59 DRD(20)    60 DRD(21)
//    61 DRD(22)    62 DRD(23)    63 DRD(24)
//    64 DRD(25)    66 DRD(26)    67 DRD(27)
//    68 DRD(28)    69 DRD(29)    70 DRD(30)
//    71 DRD(31)    93 RESET_    101 OEB_
//   102 D(31)     103 D(30)     104 D(29)
//   105 D(28)     106 D(27)     108 D(26)
//   109 D(25)     110 D(24)     111 D(23)
//   112 D(22)     113 D(21)     114 D(20)
//   115 D(19)     116 D(18)     117 D(17)
//   118 D(16)     120 D(15)     121 D(14)
//   122 D(13)     123 D(12)     124 D(11)
//   125 D(10)     126 D(9)      127 D(8)
//
// Package: 128 pins by the symbol's numbering.
//
// BUDGIE IS NOT WHAT THIS FILE THOUGHT IT WAS, and the pin table is
// what says so. It was described here as "a decoder: no registers, no
// data bus". The symbol has **D(0)-D(31)** and **DRD(0)-DRD(31)** --
// the CPU's bus and the chip RAM's, both 32 bits -- with CAS_LL_,
// CAS_LM_, CAS_UM_, CAS_UU_, RAS_0_, RAS_1_, BWE_ and OEB_ going out
// and **_CAS, _RAS and _DWE coming IN from Alice**.
//
// So the memory is Alice's, as it is on every Amiga, and what Budgie
// does is split her single /CAS into the four byte lanes of a 32-bit
// word and her single /RAS into two banks -- which is implemented now,
// with the 68020's size-and-offset decode behind it. The 32-bit chip
// RAM is also why Lisa's data bus is 32 bits
// (rtl/denise8362/denise_lisa_pins.sv): the memory, the fetch and the
// display chip are all that wide, and that is where AGA's bandwidth
// comes from.
//
// THE DATA PATH IS HERE TOO: D(0:31) and DRD(0:31), one buffer with a
// direction, driven on a chip RAM cycle and on nothing else. What is
// still a gap is DRA(0) -- the one DRAM address bit Budgie supplies
// where Alice supplies the rest -- whose purpose is not guessable from
// the name. See doc/budgie.md.
//
// What is here is therefore the decode's pads: point-to-point selects,
// with the cycle termination as the exception -- and the exception is
// the whole risk.
//
// DRIVE TYPES.
//
//   /DSACK1,  open drain, DOCUMENTED by the CPU: the 68EC020 takes
//   /DSACK0   both as wired-OR inputs, and on an A1200 the other
//             drivers are Gayle, a PCMCIA card and anything in the
//             trapdoor. Budgie answers for the chip bus and the
//             on-board ROM; it must not answer for anybody else, and
//             it must not hold the lines high while they do.
//
//   the selects, push-pull, one device each: chip RAM, fast RAM, ROM,
//             the extended ROM window, the custom chips, the two CIAs,
//             Gayle, Gayle's ID register, the two PCMCIA windows and
//             the clock port.
//
//   WAITING   push-pull. Not a bus line: it reports that this cycle is
//             being held off because Alice has the chip bus, for the
//             board's own wait-state logic to use. On the real part
//             this is bound up with how the CPU is stalled, which is
//             an open question in doc/budgie.md.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module budgie_pins #(
    parameter logic [31:24] FAST_RAM_BASE = 8'h08,
    parameter logic [31:24] FAST_RAM_TOP  = 8'h0F,
    parameter int           ROM_32BIT     = 1
) (
    // ---- the cycle ----
    input  var  logic [31:0] a,
    input  var  logic        as_n,
    input  var  logic        bgack_n,
    input  var  logic        dbr_n,        // Alice is using the chip bus
    input  var  logic        ovl,

    // ---- selects, one driver each ----
    output wire logic        chipram_n,
    output wire logic        fastram_n,
    output wire logic        rom_n,
    output wire logic        extrom_n,
    output wire logic        rga_n,
    output wire logic        ciaa_n,
    output wire logic        ciab_n,
    output wire logic        gayle_n,
    output wire logic        gayle_id_n,
    output wire logic        pcmcia_mem_n,
    output wire logic        pcmcia_io_n,
    output wire logic        clockport_n,

    // ---- the chip RAM, whose strobes come from Alice ----
    //
    // In on three pins, out on six: Alice runs the memory and this
    // chip splits her /CAS into the four byte lanes of a 32-bit word
    // and her /RAS into two banks. All push-pull -- a strobe with two
    // drivers is not a strobe.
    input  var  logic        ras_in_n,
    input  var  logic        cas_in_n,
    input  var  logic        we_in_n,
    input  var  logic [1:0]  siz,
    input  var  logic [1:0]  a1a0,
    output wire logic [3:0]  cas_lane_n,   // CAS_UU_, UM_, LM_, LL_
    output wire logic [1:0]  ras_bank_n,   // RAS_1_, RAS_0_
    output wire logic        bwe_n,
    output wire logic        oeb_n,

    // ---- the two 32-bit buses, D(0:31) and DRD(0:31) ----
    //
    // Tri-state, both of them, and never both driven: a buffer that
    // drove each way at once would be a short circuit through two
    // output stages. The direction is R/W and the enable is "this is
    // a chip RAM cycle and the CPU has the bus".
    inout  tri   logic [31:0] d,          // the CPU's
    inout  tri   logic [31:0] drd,        // the chip RAM's
    input  var  logic         rw,

    // ---- cycle termination, shared with every other responder ----
    output wire logic [1:0]  dsack_n,      // open drain

    output wire logic        waiting
);

    logic [1:0]  dsack_core_n;
    logic [31:0] cpu_dout, ram_dout;
    logic        cpu_doe, ram_doe;

    budgie #(
        .FAST_RAM_BASE (FAST_RAM_BASE),
        .FAST_RAM_TOP  (FAST_RAM_TOP),
        .ROM_32BIT     (ROM_32BIT)
    ) u_budgie (
        .a            (a),
        .as_n         (as_n),
        .bgack_n      (bgack_n),
        .dbr_n        (dbr_n),
        .ovl          (ovl),
        .chipram_n    (chipram_n),
        .fastram_n    (fastram_n),
        .rom_n        (rom_n),
        .extrom_n     (extrom_n),
        .rga_n        (rga_n),
        .ciaa_n       (ciaa_n),
        .ciab_n       (ciab_n),
        .gayle_n      (gayle_n),
        .gayle_id_n   (gayle_id_n),
        .pcmcia_mem_n (pcmcia_mem_n),
        .pcmcia_io_n  (pcmcia_io_n),
        .clockport_n  (clockport_n),
        .ras_in_n     (ras_in_n),
        .cas_in_n     (cas_in_n),
        .we_in_n      (we_in_n),
        .siz          (siz),
        .a1a0         (a1a0),
        .cas_lane_n   (cas_lane_n),
        .ras_bank_n   (ras_bank_n),
        .bwe_n        (bwe_n),
        .oeb_n        (oeb_n),
        .rw           (rw),
        .cpu_din      (d),
        .cpu_dout     (cpu_dout),
        .cpu_doe      (cpu_doe),
        .ram_din      (drd),
        .ram_dout     (ram_dout),
        .ram_doe      (ram_doe),
        .dsack_n      (dsack_core_n),
        .waiting      (waiting)
    );

    assign d   = cpu_doe ? cpu_dout : 32'bz;
    assign drd = ram_doe ? ram_dout : 32'bz;

    // Pull low or let go; never drive high. See doc/pads.md.
    assign dsack_n[1] = dsack_core_n[1] ? 1'bz : 1'b0;
    assign dsack_n[0] = dsack_core_n[0] ? 1'bz : 1'b0;

endmodule

`default_nettype wire
