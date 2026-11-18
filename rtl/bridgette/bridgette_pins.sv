// bridgette_pins.sv - Bridgette's pads: two data buses that face each
// other, and the two strobes it makes.
//
// Read doc/pads.md first.
//
// PIN TABLE: not this module's. This wrapper is the pad layer of
// `bridgette.sv`, which models the A3000's FUNCTION -- synthesising the
// chip bus's /UDS and /LDS from a 68030's SIZ and A0 -- and an A3000
// Rev 9 does that in discrete logic. There is no 100-pin package with
// these pins on it.
//
// The real 8242's pinout, all 100 pins of it, is in
// **rtl/bridgette/bridgette_8242_pins.sv**, together with the core that
// matches it. Read doc/bridgette.md for why there are two.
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
