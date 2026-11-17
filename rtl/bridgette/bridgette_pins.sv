// bridgette_pins.sv - Bridgette's pads: two data buses that face each
// other, and the two strobes it makes.
//
// Read doc/pads.md first.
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
// Bridgette sits between the A3000's 32-bit CPU bus and the chipset's
// 16-bit one, so BOTH its data buses are bidirectional and they point
// in opposite directions at the same time. That is the whole chip, and
// it is the one pad layer here where the direction logic is the
// deliverable rather than a detail of it.
//
//   on a READ   the chipset drives D[15:0], Bridgette places those 16
//               bits on the CPU's 32 -- in the half the access asked
//               for -- and drives the CPU bus.
//   on a WRITE  the CPU drives its 32, Bridgette picks the right 16
//               and drives the chipset's bus.
//
// So each bus is driven on exactly one kind of cycle, and `buf_dir`
// from the core says which. A pad layer that drove both at once would
// put the CPU and the chipset into each other's output stages through
// two of these chips' worth of drivers.
//
// DRIVE TYPES.
//
//   CPUD[31:0]  tri-state: driven on a read of the chipset.
//   CHIPD[15:0] tri-state: driven on a write to the chipset.
//   /UDS, /LDS  push-pull. The chipset's strobes, which Bridgette
//               synthesises from SIZ1, SIZ0 and A0 because a 68030 does
//               not have them. Nobody else drives them.
//   BUF_EN,     push-pull: the external transceivers' enable and
//   BUF_DIR     direction, for the byte lanes this chip does not carry
//               itself.
//
// NOT COMBINATIONAL BY ACCIDENT. The core has no clock: /UDS and /LDS
// are a decode of the cycle's own signals and must be there within a
// propagation delay of /AS, not on the next edge of something. That is
// why `bridgette.sv` is the one core here with no `clk` port, and why
// this wrapper has none either.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module bridgette_pins (
    // ---- the cycle ----
    input  var  logic         as_n,
    input  var  logic         rw,          // 1 = read
    input  var  logic [1:0]   siz,         // SIZ1, SIZ0
    input  var  logic         a0,
    input  var  logic         chip_sel,    // this cycle is to the chipset

    // ---- the two data buses ----
    inout  tri   logic [31:0] cpud,        // tri-state, driven on a read
    inout  tri   logic [15:0] chipd,       // tri-state, driven on a write

    // ---- what it makes ----
    output wire logic         uds_n,
    output wire logic         lds_n,
    output wire logic         buf_en,
    output wire logic         buf_dir      // 1 = chipset -> CPU (a read)
);

    logic [31:0] cpu_dout;
    logic [15:0] chip_dout;

    bridgette u_bridgette (
        .as_n      (as_n),
        .rw        (rw),
        .siz       (siz),
        .a0        (a0),
        .cpu_din   (cpud),
        .cpu_dout  (cpu_dout),
        .chip_sel  (chip_sel),
        .chip_din  (chipd),
        .chip_dout (chip_dout),
        .uds_n     (uds_n),
        .lds_n     (lds_n),
        .buf_en    (buf_en),
        .buf_dir   (buf_dir)
    );

    // One bus or the other, never both: `buf_en` says a cycle to the
    // chipset is happening and `buf_dir` says which way it goes.
    assign cpud  = (buf_en &  buf_dir) ? cpu_dout  : 32'bz;
    assign chipd = (buf_en & ~buf_dir) ? chip_dout : 16'bz;

endmodule

`default_nettype wire
