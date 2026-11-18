// bridgette_8242_pins.sv - the 8242's pads: three data buses, and the
// eleven control pins that steer them.
//
// Read doc/pads.md first, and rtl/bridgette/bridgette_8242.sv for why
// every one of those eleven is an input.
//
// PIN TABLE: **COMPLETE, 100 of 100 pins.** Source: the Amiga 4000
// Rev B schematic, U250 -- drawn in two halves, the "chip half" on
// sheet 6 and the "Expansion half of BRIDGETTE" on sheet 13 -- located
// with tools/sym_find.py, read off with tools/sym_pins.py and merged
// with tools/sym_merge.py. No conflicts, and the six Vss and three Vcc
// pins land exactly in the gaps the three buses left, which is the
// extraction checking itself. The fragment spec that reproduces this
// table is in ~/amigachips-pins/bridgette.specs.
//
// **It is on the A4000 and not on the A3000 Rev 9**, which is worth
// recording because this file said the opposite for a while: that
// schematic has no symbol with the name, and its BRIDGE_DIR and
// _BRIDGE nets drive discrete buffers. So the part is the A4000's (and
// perhaps a later A3000's), which also explains why an A3000 Rev 9 has
// the function and not the chip.
//
//      1 Vss1             2 CD(5)            3 CD(6)
//      4 CD(7)            5 CD(8)            6 CD(9)
//      7 CD(10)           8 CD(11)           9 CD(12)
//     10 CD(13)          11 CD(14)          12 CD(15)
//     13 CD(16)          14 CD(17)          15 CD(18)
//     16 CD(19)          17 CD(20)          18 Vcc1
//     19 CD(21)          20 CD(22)          21 CD(23)
//     22 CD(24)          23 CD(25)          24 CD(26)
//     25 CD(27)          26 CD(28)          27 CD(29)
//     28 Vss2            29 CD(30)          30 CD(31)
//     31 XD(0)           32 XD(1)           33 XD(2)
//     34 XD(3)           35 XD(4)           36 Vss3
//     37 XD(5)           38 XD(6)           39 XD(7)
//     40 _XOEH           41 Vcc2            42 XD(8)
//     43 XD(9)           44 XD(10)          45 Vss4
//     46 XD(11)          47 XD(12)          48 XD(13)
//     49 XD(14)          50 XD(15)          51 XDIR
//     52 _XOEL           53 Vss5            54 PD(31)
//     55 PD(30)          56 PD(29)          57 PD(28)
//     58 PD(27)          59 PD(26)          60 PD(25)
//     61 PD(24)          62 PD(23)          63 PD(22)
//     64 PD(21)          65 PD(20)          66 PD(19)
//     67 PD(18)          68 PD(17)          69 PD(16)
//     70 PD(15)          71 PD(14)          72 PD(13)
//     73 PD(12)          74 PD(11)          75 PD(10)
//     76 PD(9)           77 PD(8)           78 PD(7)
//     79 PD(6)           80 Vss6            81 PD(5)
//     82 PD(4)           83 PD(3)           84 PD(2)
//     85 PD(1)           86 PD(0)           87 _CLATCH
//     88 XSTORED         89 _COEL           90 _COEH
//     91 Vcc3            92 XCLK            93 CDIR
//     94 CBR_DIR         95 _CBR            96 CD(0)
//     97 CD(1)           98 CD(2)           99 CD(3)
//    100 CD(4)
//
// Package: 100 pins, numbered 1 to 100.
//
// THREE BUSES, NOT TWO, AND NO DATA STROBES AT ALL -- and both halves
// of that contradict what this file and rtl/bridgette/bridgette.sv
// assume. Read doc/bridgette.md before changing either.
//
//   PD(0:31)   the processor's bus.
//   CD(0:31)   the CHIP bus, at full 32-bit width: on an A4000 the
//              chip RAM, the fetch and Lisa are all 32 bits wide, so
//              there is nothing to narrow on this side.
//   XD(0:15)   the EXPANSION bus. So the 16-bit side is **Zorro**, not
//              the chipset, and "a 32-bit CPU talking to a 16-bit
//              chipset" is the A3000's problem, not this chip's.
//
// and the control pins are two latching transceivers' worth:
//
//   CDIR, _CLATCH, _COEL, _COEH, _CBR, CBR_DIR     (93, 87, 89, 90, 95, 94)
//   XDIR, _XOEL, _XOEH, XSTORED, XCLK              (51, 52, 40, 88, 92)
//
// _COEL/_COEH and _XOEL/_XOEH are the output enables of the LOW and
// HIGH halves, separately -- which is how a longword crosses a 16-bit
// bus, one half at a time -- and _CLATCH, XCLK and XSTORED say the
// other half is HELD rather than re-fetched. There is no /UDS or /LDS
// anywhere on the package.
//
// A core with no flip-flops cannot be this part, and the one below has
// none. That is a recorded behavioural gap, stated here rather than
// papered over, because this wrapper is where somebody would look for
// the pins that do not exist.
//
//
// DRIVE TYPES, and for this chip they are the whole electrical story.
//
//   PD[31:0]   tri-state, driven per 16-bit half. The processor's bus,
//              shared with the CPU, the memory controller and every
//              other master; driven only when one of the other two
//              buses is sourcing, and never while /CBR says Alice owns
//              the chip bus.
//
//   CD[31:0]   tri-state, driven per 16-bit half. Two halves rather
//              than one bus because a 16-bit expansion card writing
//              into 32-bit chip RAM must drive one half and leave the
//              other alone -- driving both would put this chip's
//              output stage against whatever holds the other half.
//
//   XD[15:0]   tri-state. The expansion bus, which is Zorro: the drive
//              groups and the one-ahead /MTACK rule are in
//              doc/zorro.md, and the slot's own pinout with them.
//
//   XSTORED    push-pull, and the only output among the control pins.
//              Its DIRECTION is an open question -- see
//              doc/bridgette.md -- so this wrapper drives it and says
//              here that a board could prove that wrong.
//
// NO BUS CONTENTION IS POSSIBLE BETWEEN THE THREE, which is worth
// stating because it is the one property this layer exists to
// guarantee: each bus is driven only when it is the *destination* of
// the transfer, and the core's direction logic makes exactly one of
// the three a destination at a time. The testbench checks the
// not-driven cases as carefully as the driven ones, because a pad
// layer's failures are all of the form "driven when it should not be".
//
// THE LATCH CLOCKS ARE PINS. _CLATCH and XCLK come in from the board,
// so this wrapper has no `clk` of its own: the chip has no clock
// except the two the transfers bring with them. That is why the core
// is written with `always_ff @(posedge clatch_n)` rather than a
// synchronous enable -- a replacement part has to capture when the
// board says to, not when a local clock next ticks.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module bridgette_8242_pins (
    // ---- the three buses ----
    inout  tri   logic [31:0] pd,        // tri-state, per half
    inout  tri   logic [31:0] cd,        // tri-state, per half
    inout  tri   logic [15:0] xd,        // tri-state

    // ---- the chip side's control, all inputs ----
    input  var  logic         cdir,
    input  var  logic         clatch_n,
    input  var  logic         coel_n,
    input  var  logic         coeh_n,
    input  var  logic         cbr_n,
    input  var  logic         cbr_dir,

    // ---- the expansion side's control ----
    input  var  logic         xdir,
    input  var  logic         xoel_n,
    input  var  logic         xoeh_n,
    input  var  logic         xclk,
    output wire logic         xstored    // push-pull; direction unverified
);

    logic [31:0] pd_out, cd_out;
    logic [15:0] xd_out;
    logic [1:0]  pd_oe, cd_oe;
    logic        xd_oe;

    bridgette_8242 u_bridgette (
        .pd_in    (pd),
        .pd_out   (pd_out),
        .pd_oe    (pd_oe),
        .cd_in    (cd),
        .cd_out   (cd_out),
        .cd_oe    (cd_oe),
        .cdir     (cdir),
        .clatch_n (clatch_n),
        .coel_n   (coel_n),
        .coeh_n   (coeh_n),
        .cbr_n    (cbr_n),
        .cbr_dir  (cbr_dir),
        .xd_in    (xd),
        .xd_out   (xd_out),
        .xd_oe    (xd_oe),
        .xdir     (xdir),
        .xoel_n   (xoel_n),
        .xoeh_n   (xoeh_n),
        .xclk     (xclk),
        .xstored  (xstored)
    );

    // Per half on the two 32-bit buses, which is what the enables are.
    assign pd[15:0]  = pd_oe[0] ? pd_out[15:0]  : 16'bz;
    assign pd[31:16] = pd_oe[1] ? pd_out[31:16] : 16'bz;
    assign cd[15:0]  = cd_oe[0] ? cd_out[15:0]  : 16'bz;
    assign cd[31:16] = cd_oe[1] ? cd_out[31:16] : 16'bz;
    assign xd        = xd_oe    ? xd_out        : 16'bz;

endmodule

`default_nettype wire
