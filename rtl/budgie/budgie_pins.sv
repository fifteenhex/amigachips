// budgie_pins.sv - Budgie's pads: the selects, and the two wired-OR
// lines that end a cycle.
//
// Read doc/pads.md first.
//
// PIN TABLE: **COMPLETE, 128 of 128 pins.** Source: the Amiga 1200
// Rev 2 schematic, U20 ("BUDGIE", part 391425), whose symbol is drawn
// across four sheets -- 4 (the main symbol), 5 ("CLOCK PART"), 7
// ("POWER") and 12 ("BUS PART") -- located with tools/sym_find.py,
// read off with tools/sym_pins.py and merged with tools/sym_merge.py.
// No conflicts; the fragment spec that reproduces this table is in
// ~/amigachips-pins/budgie.specs.
//
//      1 Vcc1             2 D(7)             3 D(6)
//      4 D(5)             5 D(4)             6 D(3)
//      7 D(2)             8 D(1)             9 D(0)
//     10 Vss2            11 UDS_            12 LDS_
//     13 DS_             14 A(1)            15 A(0)
//     16 SIZE_1          17 SIZE_0          18 R_W
//     19 CAS_XX_         20 CAS_LL_         21 CAS_LM_
//     22 CAS_UM_         23 CAS_UU_         24 CAS_
//     25 Vcc2            26 RAS_0_          27 RAS_1_
//     28 RAS_            29 DRA(0)          30 BWE_
//     31 WE_             32 Vss3            33 IVss1
//     34 DBR_            35 CCK_4           36 CCK
//     37 DRD(0)          38 DRD(1)          39 DRD(2)
//     40 DRD(3)          41 DRD(4)          42 DRD(5)
//     43 DRD(6)          44 DRD(7)          45 Vss4
//     46 DRD(8)          47 DRD(9)          48 DRD(10)
//     49 DRD(11)         50 DRD(12)         51 DRD(13)
//     52 DRD(14)         53 DRD(15)         54 Vss5
//     55 DRD(16)         56 DRD(17)         57 DRD(18)
//     58 DRD(19)         59 DRD(20)         60 DRD(21)
//     61 DRD(22)         62 DRD(23)         63 DRD(24)
//     64 DRD(25)         65 Vcc3            66 DRD(26)
//     67 DRD(27)         68 DRD(28)         69 DRD(29)
//     70 DRD(30)         71 DRD(31)         72 XD(15)
//     73 XD(14)          74 XD(13)          75 XD(12)
//     76 XD(11)          77 Vss6            78 XD(10)
//     79 XD(9)           80 XD(8)           81 XD(7)
//     82 XD(6)           83 XD(5)           84 XD(4)
//     85 XD(3)           86 XD(2)           87 XD(1)
//     88 XD(0)           89 Vcc4            90 CPUCLK
//     91 CDAC_           92 C7MHz           93 RESET_
//     94 OSC             95 C28MHz          96 Vss7
//     97 XCLK            98 XCLKEN_         99 _BGACK
//    100 XEN_           101 OEB_           102 D(31)
//    103 D(30)          104 D(29)          105 D(28)
//    106 D(27)          107 Vss8           108 D(26)
//    109 D(25)          110 D(24)          111 D(23)
//    112 D(22)          113 D(21)          114 D(20)
//    115 D(19)          116 D(18)          117 D(17)
//    118 D(16)          119 Vss1           120 D(15)
//    121 D(14)          122 D(13)          123 D(12)
//    124 D(11)          125 D(10)          126 D(9)
//    127 D(8)           128 IVcc1
//
// Package: 128 pins, numbered 1 to 128.
//
// BUDGIE IS NOT WHAT THIS FILE THOUGHT IT WAS, and the pin table is
// what says so -- three times over. It was described here as "a
// decoder: no registers, no data bus".
//
// 1. IT SPLITS ALICE'S STROBES. The symbol has **D(0)-D(31)** and
//    **DRD(0)-DRD(31)** -- the CPU's bus and the chip RAM's, both 32
//    bits -- with CAS_LL_, CAS_LM_, CAS_UM_, CAS_UU_, RAS_0_, RAS_1_,
//    BWE_ and OEB_ going out and **_CAS, _RAS and _DWE coming IN from
//    Alice**. So the memory is Alice's, as it is on every Amiga, and
//    what Budgie does is split her single /CAS into the four byte
//    lanes of a 32-bit word and her single /RAS into two banks --
//    which is implemented, with the 68020's size-and-offset decode
//    behind it, along with the data path between the two buses.
//
//    The 32-bit chip RAM is also why Lisa's data bus is 32 bits
//    (rtl/denise8362/denise_lisa_pins.sv): the memory, the fetch and
//    the display chip are all that wide, and that is where AGA's
//    bandwidth comes from.
//
// 2. IT IS THE 32-TO-16 BRIDGE. **XD(0)-XD(15)** (72-88) faces the
//    chipset, with XEN_ (100) and _BGACK (99). So the narrowing an
//    A4000 gives to Bridgette is Budgie's here -- and it means the
//    `d`/`drd` buffer below is only two of this chip's three buses.
//    NOT IMPLEMENTED: a recorded gap, and not a blocked one.
//
// 3. IT IS THE CLOCK GENERATOR. OSC (94) and C28MHz (95) in; CPUCLK
//    (90), CDAC_ (91), C7MHz (92), CCK (36), CCK_4 (35), XCLK (97) and
//    XCLKEN_ (98) out. That is the same tree Fat Gary makes on an
//    A3000, pin for pin -- see rtl/fatgary/fatgary.sv, where it IS
//    implemented, E clock and all. NOT IMPLEMENTED here.
//
// DRA(0) (29) IS NOT A GAP ANY MORE: it is Alice's lowest word-address
// bit, and what it decides is which half of the 32-bit chip RAM word
// her 16-bit cycle is to. The schematic settles it by pin count --
// Alice's own DRD bus is sixteen bits wide and supplies ten address
// bits, this chip's is thirty-two with four byte lanes, and nineteen
// address bits address the array -- so the twentieth is a half-select
// and nothing else. See budgie.sv.
//
// One gap the names do not close: CAS_XX_ (19), a FIFTH /CAS where a
// 32-bit word needs four. It is in doc/budgie.md's open questions
// rather than guessed at here.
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
    // ---- the oscillator, which is this chip's clock domain ----
    //
    // OSC (94) is the 28.37516 MHz crystal and C28MHz (95) is it
    // buffered, so the core runs on the oscillator itself rather than
    // on a divided copy. See rtl/budgie/budgie_clocks.sv.
    input  var  logic        osc,
    input  var  logic        rst,

    // ---- the cycle ----
    input  var  logic [31:0] a,
    input  var  logic        as_n,
    input  var  logic        ds_n,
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
    // DRA(0) (29): Alice's lowest word-address bit, which says WHICH
    // HALF of the 32-bit chip RAM word her 16-bit cycle is to. An
    // input -- Alice drives the DRAM address and this chip reads the
    // one bit of it the array does not use. See budgie.sv.
    input  var  logic        dra0,
    input  var  logic        cas_in_n,
    input  var  logic        we_in_n,
    input  var  logic [1:0]  siz,
    input  var  logic [1:0]  a1a0,
    output wire logic [3:0]  cas_lane_n,   // CAS_UU_, UM_, LM_, LL_
    output wire logic        cas_xx_n,     // the fifth: the don't-care lane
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

    // ---- the chipset's 16-bit bus, XD(0:15) ----
    //
    // The other half of this chip's data path, and the one this
    // wrapper did not have until the pin table turned up: the CPU's
    // bus is 32 bits and the chipset's is 16, and the narrowing is
    // Budgie's. Tri-state, driven on a write to the chipset and on
    // nothing else; /UDS and /LDS are push-pull, nobody else drives
    // them, and /XEN is the chipset-side buffers' enable.
    inout  tri   logic [15:0] xd,
    output wire logic        uds_n,
    output wire logic        lds_n,
    output wire logic        xen_n,

    // ---- the clock tree, push-pull, one driver each ----
    //
    // A clock with two drivers is worse than a strobe with two: the
    // whole machine is timed off these. XCLK and /XCLKEN come IN, for
    // genlock, and `osc_sel` says which source the design should be
    // using -- the switching belongs in a clock manager and not in
    // logic. See rtl/budgie/budgie_clocks.sv.
    input  var  logic        xclk,
    input  var  logic        xclken_n,
    output wire logic        osc_sel,
    output wire logic        c28m,
    output wire logic        cpuclk,
    output wire logic        c7m,
    output wire logic        cdac_n,
    output wire logic        cck,
    output wire logic        cck_4,

    // ---- cycle termination, shared with every other responder ----
    output wire logic [1:0]  dsack_n,      // open drain

    output wire logic        waiting
);

    logic [1:0]  dsack_core_n;
    logic [31:0] cpu_dout, ram_dout;
    logic        cpu_doe;
    // One enable per half of the chip RAM bus: an Alice cycle to the
    // upper half drives one half from the other. See budgie.sv.
    logic [1:0]  ram_doe;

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
        .dra0         (dra0),
        .cas_in_n     (cas_in_n),
        .we_in_n      (we_in_n),
        .siz          (siz),
        .a1a0         (a1a0),
        .cas_lane_n   (cas_lane_n),
        .cas_xx_n     (cas_xx_n),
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

    // ---- the chipset's side -------------------------------------------
    logic [31:0] x_cpu_dout;
    logic [15:0] x_dout;
    logic        x_cpu_doe, x_doe;

    budgie_xbus u_xbus (
        .as_n     (as_n),
        .ds_n     (ds_n),
        .rw       (rw),
        .siz      (siz),
        .a0       (a1a0[0]),
        .rga_n    (rga_n),
        .dbr_n    (dbr_n),
        .cpu_din  (d),
        .cpu_dout (x_cpu_dout),
        .cpu_doe  (x_cpu_doe),
        .x_din    (xd),
        .x_dout   (x_dout),
        .x_doe    (x_doe),
        .uds_n    (uds_n),
        .lds_n    (lds_n),
        .xen_n    (xen_n)
    );

    // ---- the clock tree -----------------------------------------------
    //
    // XCLK is not used in here: it is an alternative SOURCE, and a
    // combinational mux between two free-running clocks makes a runt
    // pulse at every changeover. `osc_sel` hands that choice to the
    // clock manager, which is the only place it can be made safely --
    // so XCLK goes to the FPGA's clock input and not through this
    // module.
    wire _unused_xclk = xclk;

    budgie_clocks u_clocks (
        .clk      (osc),
        .rst      (rst),
        .xclken_n (xclken_n),
        .osc_sel  (osc_sel),
        .c28m     (c28m),
        .cpuclk   (cpuclk),
        .c7m      (c7m),
        .cdac_n   (cdac_n),
        .cck      (cck),
        .cck_4    (cck_4)
    );

    // The CPU's bus has TWO possible sources now -- the chip RAM and
    // the chipset -- and they are mutually exclusive by the selects
    // they are gated on: `cpu_doe` needs a chip RAM cycle and
    // `x_cpu_doe` needs an RGA cycle, and the decode asserts at most
    // one select. Driving the sum rather than choosing between them
    // would be two sources on one bus the first time the decode went
    // wrong, which is exactly the fault a pad layer exists to make
    // impossible.
    assign d   = cpu_doe     ? cpu_dout   :
                 x_cpu_doe   ? x_cpu_dout : 32'bz;
    assign drd[31:16] = ram_doe[1] ? ram_dout[31:16] : 16'bz;
    assign drd[15:0]  = ram_doe[0] ? ram_dout[15:0]  : 16'bz;
    assign xd  = x_doe   ? x_dout   : 16'bz;

    // Pull low or let go; never drive high. See doc/pads.md.
    assign dsack_n[1] = dsack_core_n[1] ? 1'bz : 1'b0;
    assign dsack_n[0] = dsack_core_n[0] ? 1'bz : 1'b0;

endmodule

`default_nettype wire
