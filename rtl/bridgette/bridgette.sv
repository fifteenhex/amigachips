// bridgette.sv - Bridgette, the A3000's bus buffer.
//
// The A3000 has a 32-bit CPU and a 16-bit chipset, and something has to
// stand between them. That something is Bridgette: it buffers the data
// bus in both directions, and -- the part that is actual logic rather
// than wire -- it turns the 68030's way of saying "which bytes of this
// transfer are real" into the chip bus's way of saying it.
//
// THE TWO WAYS OF SAYING IT.
//
//   A 68000 has /UDS and /LDS: two strobes, one per byte of its 16-bit
//   bus. Every Amiga custom chip was designed around them.
//
//   A 68030 has SIZ1, SIZ0 and A0: a transfer SIZE and an address, from
//   which the active byte lanes follow. There are no data strobes at
//   all.
//
// So the chip bus's strobes have to be MADE, and the rule comes out of
// the MC68030 User's Manual's dynamic bus sizing: a 16-bit port is
// wired to the CPU's D31..D16, the operand is aligned to the most
// significant end of the transfer, and for such a port
//
//     /UDS is active when A0 is 0
//     /LDS is active when A0 is 1, or when the transfer is longer than
//          a byte
//
// Work through the cases and that is all of them:
//
//   a BYTE at an even address   -> /UDS only
//   a BYTE at an odd address    -> /LDS only
//   a WORD at an even address   -> both
//   a LONG at an even address   -> both, and the CPU comes back for the
//                                  other half with A1 incremented
//   a WORD at an ODD address    -> /LDS only, and the CPU comes back
//                                  for the second byte at the next even
//                                  address, which is /UDS
//
// That last case is the one worth staring at: a misaligned word on a
// 68030 is legal and becomes two bus cycles, and if the strobes are
// wrong for it the machine works until some program does an unaligned
// access -- which in practice means it works until someone runs a C
// compiler's output.
//
// THE DATA PATH is a straight through-connection of the upper half
// word, because that is where a 16-bit port lives on this CPU: the chip
// bus's D15..D0 are the CPU's D31..D16. No shifting and no byte
// swapping. A core that mirrored the data onto both halves would work
// for reads and corrupt writes.
//
// UNVERIFIED: the pinout, the signal names and whether the CIAs' own
// byte lanes come through here -- CIA-A is wired to D7..D0 and CIA-B to
// D15..D8 on a 16-bit Amiga, and which chip steers that on an A3000 is
// an open question in doc/bridgette.md.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module bridgette (
    // ---- the 68030 side ----
    input  var logic         as_n,        // a cycle is happening
    input  var logic         rw,          // 1 = read
    input  var logic [1:0]   siz,         // SIZ1, SIZ0
    input  var logic         a0,
    input  var logic [31:0]  cpu_din,     // from the CPU, for writes
    output var logic [31:0]  cpu_dout,    // to the CPU, for reads

    // ---- the chip bus side ----
    input  var logic         chip_sel,    // this cycle is to the chipset
    input  var logic [15:0]  chip_din,    // from the chipset
    output var logic [15:0]  chip_dout,   // to the chipset
    output var logic         uds_n,
    output var logic         lds_n,

    // ---- the buffers themselves ----
    output var logic         buf_en,      // transceivers enabled
    output var logic         buf_dir      // 1 = chipset -> CPU (a read)
);

    // SIZ1, SIZ0 as the CPU encodes them: 01 byte, 10 word, 11 three
    // bytes, 00 LONG WORD. Zero being the biggest is the trap -- a core
    // that treated it as the small case would get three sizes out of
    // four right, and long-word accesses to the chipset wrong.
    //
    // Only "is it a byte?" is needed, because every longer transfer
    // touches both halves of a 16-bit port.
    wire is_byte = (siz == 2'b01);

    // The cycle has to be to the chipset AND actually happening. The
    // strobes are what tell a custom chip to look at the bus, so
    // generating them for a cycle to fast RAM would have two things
    // answering.
    wire active = ~as_n & chip_sel;

    assign uds_n = ~(active & ~a0);
    assign lds_n = ~(active & (a0 | ~is_byte));

    // ---- the data path -------------------------------------------------------
    //
    // A 16-bit port is the CPU's D31..D16 and nothing else. The low
    // half of the CPU's bus takes no part in a chipset cycle, and is
    // driven to zero here rather than left to float, so that a
    // testbench can tell "not driven" from "driven wrongly".
    assign chip_dout = cpu_din[31:16];
    assign cpu_dout  = {chip_din, 16'h0000};

    // The low half of the CPU's write data genuinely takes no part in a
    // chipset cycle: the port is not wired to it. A 32-bit access is
    // split by the CPU into two cycles, and the second one presents its
    // half on D31..D16 like the first.
    wire _unused_low = ^cpu_din[15:0];

    // ---- the buffers ---------------------------------------------------------
    assign buf_en  = active;
    assign buf_dir = rw;

endmodule

`default_nettype wire
