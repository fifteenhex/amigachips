// budgie_xbus.sv - the A1200's 32-to-16 bridge, which is Budgie's.
//
// The pin table put a second data bus on this chip -- XD(0:15), pins
// 72 to 88 -- facing the chipset, where D(0:31) faces the CPU. And it
// put the pins the narrowing needs beside it:
//
//   UDS_ (11), LDS_ (12)   the chip bus's data strobes, which Budgie
//                          MAKES: a 68EC020 does not have them
//   DS_ (13)               the CPU's own data strobe
//   SIZE_1 (16), SIZE_0 (17), A(1) (14), A(0) (15), R_W (18)
//   XEN_ (100)             the chipset-side buffers' enable
//
// So the job Bridgette does on an A4000 -- or rather, the job an A3000
// does in discrete logic, which rtl/bridgette/bridgette.sv models --
// is on this chip, with the pins for it.
//
// THE RULE IS DERIVED IN doc/bridgette.md AND NOT REPEATED HERE, which
// is deliberate: it is a page of 68030 dynamic-bus-sizing reasoning and
// eight enumerated cases, and one copy of that is enough. In short:
//
//     /UDS is active when A0 is 0
//     /LDS is active when A0 is 1, or the transfer is longer than a byte
//
// THE DUPLICATION IS A DECISION. This is the same four lines as
// bridgette.sv and it is written out again rather than shared, because
// the two are different silicon that happen to contain the same rule --
// a shared module here would say they are one block, and they are not.
// Both have their own mutation suite, so both are verified; what is
// shared is the derivation, in one document.
//
// WHICH 16 BITS. A 16-bit port on a 68020 is wired to D31..D16 and the
// CPU aligns every operand to the most significant end of the
// transfer, so the chipset's XD(15:0) are the CPU's D(31:16) and
// nothing is steered. A 32-bit access becomes two bus cycles and the
// CPU presents each half on D31..D16 in its turn; a core that
// mirrored the data onto both halves would work for reads and corrupt
// writes.
//
// WHEN THE STROBES MAY HAPPEN. They are what tells a custom chip to
// look at the bus, so three things all have to be true: a cycle is
// happening, it is a cycle to the chipset, and -- this one is Budgie's
// own and Bridgette has no equivalent -- Alice is not using the chip
// bus. /DBR asserted means the strobes must not be, because the
// chipset is already being driven by somebody else; see doc/budgie.md
// on holding the CPU off.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module budgie_xbus (
    // ---- the cycle ----
    input  var logic         as_n,
    input  var logic         ds_n,       // the CPU's data strobe
    input  var logic         rw,         // 1 = read
    input  var logic [1:0]   siz,        // SIZE_1, SIZE_0
    input  var logic         a0,
    input  var logic         rga_n,      // this cycle is to the custom chips
    input  var logic         dbr_n,      // Alice is using the chip bus

    // ---- the CPU's bus ----
    input  var logic [31:0]  cpu_din,
    output var logic [31:0]  cpu_dout,
    output var logic         cpu_doe,

    // ---- the chipset's bus ----
    input  var logic [15:0]  x_din,
    output var logic [15:0]  x_dout,
    output var logic         x_doe,

    // ---- what Budgie makes ----
    output var logic         uds_n,
    output var logic         lds_n,
    output var logic         xen_n       // the chipset-side buffers
);

    // SIZE_1, SIZE_0 as the CPU encodes them: 01 byte, 10 word, 11
    // three bytes, 00 LONG WORD. Zero being the biggest is the trap --
    // a core that treated it as the small case would get three sizes
    // out of four right, and long-word accesses to the chipset wrong.
    wire is_byte = (siz == 2'b01);

    // A cycle, to the chipset, and the chip bus is free. All three.
    wire active = ~as_n & ~rga_n & dbr_n;

    assign uds_n = ~(active & ~a0);
    assign lds_n = ~(active & (a0 | ~is_byte));

    // The buffers are enabled for the whole access, strobes or not:
    // they are what connects the two buses, and the strobes say which
    // bytes of the connection are real. /DS gates the data phase.
    assign xen_n = ~active;

    // ---- the data path ----------------------------------------------------
    //
    // The chipset's 16 bits are the CPU's top 16. The low half takes no
    // part: the port is not wired to it, and it is driven to zero
    // rather than left to float so a testbench can tell "not driven"
    // from "driven wrongly".
    assign x_dout   = cpu_din[31:16];
    assign cpu_dout = {x_din, 16'h0000};

    // Driven on exactly one kind of cycle each, and never both: a
    // buffer driving both ways at once is a short circuit through two
    // output stages. /DS is in here because the data phase is when the
    // data is real -- a read driven before the chipset has answered is
    // a bus collision with whatever drove last.
    assign cpu_doe = active & ~ds_n &  rw;
    assign x_doe   = active & ~ds_n & ~rw;

    // The low half of a write genuinely takes no part.
    wire _unused_low = ^cpu_din[15:0];

endmodule

`default_nettype wire
