// akiko_mem.sv - the CD32's chip RAM controller, which is Akiko's.
//
// The pin table (rtl/akiko/akiko_pins.sv) put a whole memory
// controller on this chip, and it is the one Budgie has on an A1200:
//
//   in    CAS_ (65), RAS_ (56), WE_ (57)    Alice's strobes
//   out   CAS_LL_ (63), CAS_LM_ (64),       the four byte lanes of a
//         CAS_UM_ (66), CAS_UU_ (67)        32-bit word
//         BWE_ (75)                         the byte write strobe
//         DRA(0) (68), DRA(1) (69),         see the gap below
//         BDRA(1) (70)
//   both  D(0:31), DRD(0:31)                the CPU's bus and the RAM's
//
// WHICH IS WHY A CD32 HAS NO BUDGIE. The jobs are the same job, and
// the CD32 puts it on the chip it already needed for the CD. The one
// structural difference the pins show is that there is **no RAS_0_ and
// no RAS_1_**: Budgie splits Alice's /RAS into two banks and Akiko does
// not, because a CD32 has one bank of 2 MB and no trapdoor to add
// another. So /RAS passes through.
//
// THE DUPLICATION IS A DECISION, as it is for budgie_xbus.sv: this is
// the same lane rule as rtl/budgie/budgie.sv and it is written out
// again rather than shared, because the two are different silicon that
// contain the same rule. Both have their own mutation suite. What is
// shared is the reasoning, and it is in doc/budgie.md.
//
// THE LANE RULE. A 68020-family cycle says how many bytes it wants
// (SIZE) and where they start (A1, A0), and the four lanes follow from
// the pair. SIZE = 00 means FOUR bytes, which is the encoding trap:
// zero is the biggest size, not the smallest.
//
//   offset 0, four bytes  -> all four lanes
//   offset 1, one byte    -> the second lane only
//   offset 3, two bytes   -> the last lane, and the CPU comes back for
//                            the rest at the next longword
//
// ALICE TAKES ALL FOUR. A DMA cycle is a whole word: the chipset
// fetches 32 bits at a time on an AGA machine, which is where the
// bandwidth comes from, so while /DBR says she has the bus every lane
// is wanted and the CPU's SIZE means nothing. A core that applied the
// CPU's lane decode to her cycle would fetch a quarter of every
// bitplane word.
//
// DRA(0), DRA(1) AND BDRA(1), and what settled them was the package
// itself. Two pins on it are WE_ (57) in and BWE_ (75) out: the same
// signal, buffered, with a B in front of the name. CAS_ (65) in and
// four CAS_xx_ out; RAS_ (56) in and RAS_ out. The chip's naming is
// consistent about it.
//
// So **the B prefix means buffered**, and BDRA(1) (70) is the buffered
// copy of DRA(1) (69) exactly as BWE_ is of WE_. That is an inference
// from a naming convention rather than from a document, and it is
// recorded as one in doc/akiko.md -- but it is an inference with four
// other instances of the same pattern on the same symbol behind it,
// which is as good as this project's evidence gets without a
// datasheet.
//
// DRA(0) (68) HAS NO BUFFERED PARTNER, and that asymmetry is the
// interesting part. Alice multiplexes a DRAM address for a 16-bit
// word; this memory is 32 bits wide, so its lowest word-address bit
// has no DRAM pin to go to -- what it would have selected is selected
// by the four CAS lanes instead. So DRA(0) comes in and goes nowhere,
// which is the same situation Ramsey's dropped eleventh address bit is
// in (see rtl/ramsey/ramsey_pins.sv): a bit this package cannot carry,
// named where it is lost rather than silently dropped.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module akiko_mem (
    // ---- the cycle ----
    input  var logic         as_n,
    input  var logic         rw,          // 1 = read
    input  var logic [1:0]   siz,         // SIZE_1, SIZE_0
    input  var logic [1:0]   a1a0,
    input  var logic         ramen_n,     // this cycle is to chip RAM
    input  var logic         dbr_n,       // Alice is using the chip bus
    input  var logic         bg_n,        // another master has the bus

    // ---- Alice's strobes and her DRAM address ----
    input  var logic         ras_in_n,
    input  var logic         cas_in_n,
    input  var logic         we_in_n,
    input  var logic         dra0_in,
    input  var logic         dra1_in,

    // ---- what this chip makes ----
    output var logic [3:0]   cas_lane_n,  // CAS_UU_, UM_, LM_, LL_
    output var logic         ras_n,
    output var logic         bwe_n,
    output var logic         bdra1_out,

    // ---- the two 32-bit buses ----
    input  var logic [31:0]  cpu_din,
    output var logic [31:0]  cpu_dout,
    output var logic         cpu_doe,
    input  var logic [31:0]  ram_din,
    output var logic [31:0]  ram_dout,
    output var logic         ram_doe
);

    // SIZE = 00 is four bytes.
    wire [2:0] bytes = (siz == 2'b00) ? 3'd4 : 3'(siz);

    logic [3:0] lanes;
    always_comb begin
        lanes = 4'b0000;
        for (int b = 0; b < 4; b++)
            // Wanted when at or after the first byte and before the
            // end. The comparison is widened deliberately: the sum can
            // reach seven, and a two-bit add would wrap an offset-3
            // longword round to the first lane.
            if (3'(b) >= 3'({1'b0, a1a0}) && 3'(b) < 3'({1'b0, a1a0}) + bytes)
                lanes[b] = 1'b1;
    end

    wire alice = ~dbr_n;
    wire [3:0] active = alice ? 4'b1111 : lanes;

    // CAS_UU is the UPPER UPPER byte, which on a big-endian 68k is the
    // one at the lowest address -- so the lane numbering runs the other
    // way from the pin names. CAS_UU_ is lane 3 of `active` and
    // CAS_LL_ is lane 0, and getting that backwards writes every byte
    // of every structure to the wrong offset.
    for (genvar b = 0; b < 4; b++) begin : g_lane
        assign cas_lane_n[b] = cas_in_n | ~active[3 - b];
    end

    // One bank, so /RAS is Alice's, passed on. No decode: a CD32 has
    // 2 MB of chip RAM and nowhere to put more.
    assign ras_n = ras_in_n;

    // The write strobe is Alice's too; what this chip contributes to a
    // write is which lanes it lands in, not whether it is a write.
    assign bwe_n = we_in_n;

    // And DRA(1) buffered, for the reason above. Not inverted: BWE_ is
    // not the inverse of WE_ either, and a buffer that inverted a DRAM
    // address bit would address the wrong row half the time -- which
    // is to say, it would work on half the accesses, which is the worst
    // possible failure to debug.
    assign bdra1_out = dra1_in;

    // DRA(0) comes in and goes nowhere. See the note at the top: this
    // memory is 32 bits wide, so Alice's lowest word-address bit has no
    // pin to go to and the CAS lanes carry what it would have said.
    wire _unused_dra0 = dra0_in;

    // ---- the data path ------------------------------------------------------
    //
    // One buffer with a direction. Driven only on a chip RAM cycle
    // that the CPU owns: while Alice has the bus, or another master
    // does, neither side is driven, because the memory and the chipset
    // are talking to each other directly.
    wire cpu_cycle = ~ramen_n & ~as_n & dbr_n & bg_n;

    assign cpu_doe = cpu_cycle &  rw;     // a read: memory to CPU
    assign ram_doe = cpu_cycle & ~rw;     // a write: CPU to memory

    assign cpu_dout = ram_din;
    assign ram_dout = cpu_din;

endmodule

`default_nettype wire
