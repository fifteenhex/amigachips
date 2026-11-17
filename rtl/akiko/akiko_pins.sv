// akiko_pins.sv - Akiko's pads: the chip bus, /DTACK, and the two
// open-drain wires to the NVRAM.
//
// Read doc/pads.md first.
//
// PIN TABLE: **COMPLETE, 160 of 160 pins.** Source: the CD32 Rev 4
// schematic, U5 ("AKIKO", part 391563), whose symbol is drawn across
// four sheets -- 3 (the bus and the selects), 4 ("BRIDGE / DRAM
// INTERFACE"), 7 ("SUBCODE/COMMAND I/F") and 11 ("POWER") -- located
// with tools/sym_find.py, read off with tools/sym_pins.py and merged
// with tools/sym_merge.py. No conflicts, and the nineteen supply pins
// land exactly in the gaps the signal fragments left, which is the
// extraction checking itself. Fetched with Daniel's permission; the
// schematic is in
// /workspace/files/amigachips-refs/schematics/CD32_R4.pdf and the
// fragment spec that reproduces this table is in
// ~/amigachips-pins/akiko.specs.
//
//      1 Vcc1             2 D(16)            3 D(17)
//      4 D(18)            5 D(19)            6 D(20)
//      7 D(21)            8 D(22)            9 D(23)
//     10 Vss4            11 D(24)           12 D(25)
//     13 D(26)           14 D(27)           15 D(28)
//     16 D(29)           17 D(30)           18 D(31)
//     19 Vcc3            20 DRD(0)          21 DRD(16)
//     22 DRD(1)          23 DRD(17)         24 DRD(2)
//     25 DRD(18)         26 DRD(3)          27 DRD(19)
//     28 DRD(4)          29 DRD(20)         30 Vss5
//     31 DRD(5)          32 DRD(21)         33 DRD(6)
//     34 DRD(22)         35 DRD(7)          36 DRD(23)
//     37 DRD(8)          38 DRD(24)         39 DRD(9)
//     40 DRD(25)         41 IVss1           42 DRD(10)
//     43 DRD(26)         44 Vss1            45 DRD(11)
//     46 DRD(27)         47 DRD(12)         48 DRD(28)
//     49 DRD(13)         50 DRD(29)         51 DRD(14)
//     52 DRD(30)         53 DRD(15)         54 DRD(31)
//     55 IVcc3           56 RAS_            57 WE_
//     58 _SCANEN         59 DA_BCLK         60 Vss3
//     61 CPUCLK          62 IVss3           63 CAS_LL_
//     64 CAS_LM_         65 CAS_            66 CAS_UM_
//     67 CAS_UU_         68 DRA(0)          69 DRA(1)
//     70 BDRA(1)         71 _RAMEN          72 _REGEN
//     73 _ROMEN          74 _DBR            75 BWE_
//     76 IF_CLK          77 IF_DATA         78 IF_DIR
//     79 DA_LRCLK        80 IVcc2           81 Vcc2
//     82 DA_DATA         83 DA_C2PO         84 _INT2
//     85 _INT3           86 _INT6           87 _BLS
//     88 SUB_SCOR        89 SUB_CLK         90 SUB_DATA
//     91 SUB_WFCLK       92 _LED            93 _MUTE
//     94 Vss8            95 _FIRE_0         96 _FIRE_1
//     97 _KB_CLOCK       98 _KB_DATA        99 IOP_0
//    100 IOP_1          101 _BR            102 _BG
//    103 Vcc5           104 _BEER          105 _AS
//    106 _DS            107 R_W            108 SIZE_0
//    109 SIZE_1         110 _DSACK0        111 _DSACK1
//    112 Vss2           113 A(23)          114 A(22)
//    115 A(21)          116 A(20)          117 A(19)
//    118 A(18)          119 A(17)          120 A(16)
//    121 IVss2          122 _PUNT          123 A(15)
//    124 A(14)          125 A(13)          126 A(12)
//    127 A(11)          128 A(10)          129 A(9)
//    130 A(8)           131 Vss7           132 A(7)
//    133 A(6)           134 A(5)           135 A(4)
//    136 A(3)           137 A(2)           138 A(1)
//    139 A(0)           140 Vcc4           141 D(0)
//    142 D(1)           143 D(2)           144 D(3)
//    145 D(4)           146 D(5)           147 D(6)
//    148 D(7)           149 Vss6           150 D(8)
//    151 D(9)           152 D(10)          153 D(11)
//    154 D(12)          155 D(13)          156 D(14)
//    157 D(15)          158 _CPU           159 _RESET
//    160 IVcc1
//
// AKIKO IS MOST OF A CD32, which the table makes plain and nothing
// else here had said. Four jobs are on this package besides the three
// this core models:
//
//   a 32-bit chip RAM controller -- DRD(0:31), RAS_ (56), WE_ (57),
//             BWE_ (75), CAS_ (65) fanned out to CAS_LL_, CAS_LM_,
//             CAS_UM_, CAS_UU_ (63, 64, 66, 67), and DRA(0), DRA(1),
//             BDRA(1) (68-70). Which is Budgie's whole job on an
//             A1200, and is why a CD32 has no Budgie.
//
//   the selects -- _RAMEN (71), _REGEN (72), _BLS (87), _DBR (74),
//             _ROMEN (73), _PUNT (122), _CPU (158), _SCANEN (58).
//
//   I/O -- _FIRE_0, _FIRE_1 (95, 96), _KB_CLOCK, _KB_DATA (97, 98),
//             _LED (92), _MUTE (93), IOP_0, IOP_1 (99, 100) and the
//             three interrupt lines _INT2, _INT3, _INT6 (84-86). So a
//             CD32 without Akiko has no joystick buttons and no
//             keyboard either.
//
//   THE CD INTERFACE -- eleven pins in three groups, all on sheet 7,
//             which is titled SUBCODE/COMMAND I/F:
//
//               IF_CLK, IF_DATA, IF_DIR          (76, 77, 78)
//               SUB_SCOR, SUB_CLK, SUB_DATA, SUB_WFCLK  (88-91)
//               DA_BCLK, DA_LRCLK, DA_DATA, DA_C2PO (59, 79, 82, 83)
//
//             A pinout is not a protocol, but it is not nothing
//             either. Three wires and a direction is a SERIAL command
//             link, not a parallel port; the DA_ group is I2S plus the
//             C2 error pointer, straight out to the LC78835 DAC, so
//             the CD audio never passes through the CPU at all. What
//             is still unpublished is the register map -- see
//             doc/akiko.md.
//
// None of those four is modelled: this core is the C2P converter, the
// two NVRAM wires and the identification. The memory controller, the
// selects and the I/O are work not done rather than work blocked, and
// are recorded as such in doc/roadmap.md; the CD interface's register
// map is the one that is genuinely blocked.
//
// Package: 160 pins, numbered 1 to 160.
//
// DRIVE TYPES.
//
//   D[15:0]   tri-state. Akiko answers in $B8xxxx and shares the bus
//             with the whole machine. The chunky-to-planar port is read
//             in a tight loop -- it is the hot path of every CD32 3D
//             game -- so this is the bus driver that is exercised
//             hardest of any in the project, and one cycle of overlap
//             with the next master is a collision thousands of times a
//             frame rather than once a boot.
//
//   /DTACK    open drain. Akiko acknowledges its own cycles; so does
//             Gayle, so does Budgie, so does any card in the trapdoor.
//
//   SDA, SCL  open drain, BIDIRECTIONAL -- and here that is not a
//             choice this project made, it is what I2C IS. The two
//             lines are pulled up on the board; a device pulls one low
//             or lets it go, and nothing ever drives one high. A
//             push-pull driver on SDA shorts into the EEPROM's output
//             stage every time the EEPROM acknowledges a byte, which is
//             once per byte of every save game.
//
//             Both lines are read back AS PINS, which is what makes the
//             acknowledgement visible to software. See
//             doc/akiko.md#the-two-wires-to-the-nvram -- the core is
//             built around that distinction and this layer is where it
//             becomes physical.
//
// WHAT IS MISSING. The CD-ROM interface has no pads here because it has
// no core: it is a recorded gap for want of a specification, not for
// want of a wrapper. Its address range is decoded and reads zero, so a
// CD32 build sees a chip with no drive attached.
//
// The drive types the missing pins would need are, however, decided by
// the table and worth writing down before anybody builds them:
//
//   IF_DATA   tri-state, because IF_DIR is on the package. A chip with
//             a direction pin for a data wire drives that wire one way
//             at a time, which is the whole reason the pin exists.
//   IF_CLK    push-pull if Akiko is the master, which IF_DIR being an
//             Akiko pin suggests but does not prove.
//   SUB_*     inputs, all four: the drive generates subcode and its
//             clocks.
//   DA_*      push-pull outputs into one DAC, point to point. I2S has
//             no second driver on any of its wires.
//   the memory strobes, push-pull, as Budgie's are: a strobe with two
//             drivers is not a strobe. See rtl/budgie/budgie_pins.sv.
//   _DSACK0,  open drain, documented by the 68EC020 as wired-OR -- the
//   _DSACK1   same lines Gayle and the trapdoor drive.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module akiko_pins #(
    parameter logic [15:0] I2C_OFFSET  = 16'h0030,
    parameter int          I2C_SDA_BIT = 7,
    parameter int          I2C_SCL_BIT = 6
) (
    input  var  logic         clk,
    input  var  logic         rst,

    // ---- the 68020's bus ----
    input  var  logic [23:1]  addr,
    input  var  logic         as_n,
    input  var  logic         rw,
    inout  tri   logic [15:0] d,          // tri-state

    output wire logic         dtack_n,    // open drain

    // ---- the NVRAM ----
    inout  tri   logic        sda,        // open drain, both ways
    inout  tri   logic        scl         // open drain, both ways
);

    logic [15:0] dout;
    logic        dout_oe;
    logic        dtack_pull;
    logic        sda_pull, scl_pull;

    akiko #(
        .I2C_OFFSET  (I2C_OFFSET),
        .I2C_SDA_BIT (I2C_SDA_BIT),
        .I2C_SCL_BIT (I2C_SCL_BIT)
    ) u_akiko (
        .clk        (clk),
        .rst        (rst),
        .addr       (addr),
        .as_n       (as_n),
        .rw         (rw),
        .din        (d),
        .dout       (dout),
        .dout_oe    (dout_oe),
        .dtack_pull (dtack_pull),
        .sda_pull   (sda_pull),
        .scl_pull   (scl_pull),
        // THE PINS, not the drives: a device holding SDA low during its
        // acknowledgement is the whole point of the protocol.
        .sda_in     (sda),
        .scl_in     (scl)
    );

    assign d = dout_oe ? dout : 16'bz;

    // Pull low or let go; never drive high. See doc/pads.md.
    assign dtack_n = dtack_pull ? 1'b0 : 1'bz;
    assign sda     = sda_pull   ? 1'b0 : 1'bz;
    assign scl     = scl_pull   ? 1'b0 : 1'bz;

endmodule

`default_nettype wire
