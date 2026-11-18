// akiko_decode.sv - the CD32's address decode, which is Akiko's.
//
// The last four of the eight selects on this package, and what settled
// them was not reasoning: it was that this project had already read
// three of these names off other chips' symbols.
//
//   out  _RAMEN (71)    chip RAM. An INPUT on Fat Agnus (pin 25) and
//                       on Alice (25), so whoever drives it is the
//                       machine's decoder -- Fat Gary on an A3000,
//                       Gayle on an A1200, this chip on a CD32.
//        _REGEN (72)    the custom chip registers. Likewise an input
//                       on Fat Agnus (23) and Alice (23).
//        _ROMEN (73)    the ROM. Gayle has it at 21.
//        _BLS (87)      the BLITTER SLOWDOWN, which Gary's own
//                       specification defines: "NBLS is asserted when
//                       the CPU is in the BANK6 area and drives the
//                       blitter slowdown input" -- see
//                       rtl/gary5719/gary5719.sv, where that sentence
//                       is quoted and implemented. An input on the
//                       8367 (14) and on Alice (19).
//
//   in   _DBR (74)      Alice saying she is using the chip bus. An
//                       output on Alice (20) and an input on Gayle
//                       (29), so an input here.
//        _PUNT (122)    see below.
//        _CPU (158)     see below.
//        _SCANEN (58)   see below.
//
// WHAT THE SCHEMATIC SETTLED ABOUT THE THREE THAT NO OTHER CHIP HAS.
// Each of these is a conclusion from where the net goes, which is the
// strongest kind of evidence a schematic gives:
//
//   _PUNT is an INPUT and it is the expansion port's override. The net
//     appears twice away from Akiko: on the ten-pin expansion header
//     on sheet 10, beside _ROMEN, ROMDS, _INT2, _INT6, _FIRE0 and
//     _FIRE1; and in the pull-up pack R954C, 1K, on the same sheet.
//     A signal that goes to a connector AND has a pull-up is one an
//     external card pulls low. Which makes it Gayle's _OVR (pin 26) by
//     another name: a card asserting it says "do not answer this
//     cycle, I will", and the decode must go quiet. That is
//     implemented here.
//
//   _CPU is an INPUT. On sheet 3 the net is driven by the output of a
//     74F86 XOR gate (U37, pins 12 and 13 in, 11 out). So it is
//     something the board computes and hands to Akiko -- and this
//     file used to list it among the selects, which implied an output
//     and was wrong. WHAT the two XOR inputs are needs net tracing
//     the text layer does not support, so the pin is accepted and not
//     used: see doc/akiko.md.
//
//   _SCANEN is a TEST pin, not a select. It sits in the
//     PROCESSOR/SYSTEM INTERFACE block beside _RESET and _BEER, and
//     the net TEST is in the same pull-up pack as _PUNT on sheet 10.
//     Scan enable is the standard name for the pin that puts a chip's
//     flip-flops into a shift chain for manufacturing test. This core
//     has no scan chain -- an FPGA recreation does not need one and a
//     replacement part does not either -- so the pin is accepted,
//     required to be inactive, and recorded.
//
// THE MAP IS THE A1200'S, which the CD32 shares, and it is the one
// rtl/budgie/budgie.sv already decodes and has a mutation suite for.
// The differences are all absences: no PCMCIA, no Gayle, no clock
// port, no trapdoor. And one presence: Akiko's own window at $B80000,
// which rtl/akiko/akiko.sv decodes.
//
// THE OVERLAY IS AKIKO'S HERE, AND THAT IS A CONCLUSION FROM AN
// ABSENCE. On every other Amiga the OVL bit lives in CIA-A, and the
// CD32 schematic **has no CIA**: no 8520, no CIA net names, no U7 or
// U8 designator, and the key-components table goes from Akiko to the
// ROM. That is consistent with what else is on this package -- the
// keyboard, the LED and the interrupt lines are all CIA-A's jobs
// elsewhere -- so the overlay has to be here too.
//
// A conclusion from an absence is weaker than one from a presence, and
// it is recorded as such in doc/akiko.md. What follows from it is
// mechanical: the overlay is set by reset so the 68020 can fetch its
// vectors out of ROM, and cleared by a register write. WHICH register
// is in the unpublished map, so it is a parameter -- the same
// treatment `akiko.sv` gives the NVRAM's.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module akiko_decode #(
    // The offset whose write clears the overlay. A parameter because
    // the register map is not published; see above.
    parameter logic [15:0] OVL_OFFSET = 16'h0028,
    parameter int          OVL_BIT    = 0
) (
    input  var logic         clk,
    input  var logic         rst,

    // ---- the cycle ----
    // Only the top eight bits: every boundary in this map is a
    // 64 KB page, and taking the whole bus would mean carrying
    // sixteen bits this decode has no use for.
    input  var logic [23:16] a,
    input  var logic         as_n,
    input  var logic         bg_n,       // another master owns the bus
    input  var logic         dbr_n,      // Alice is using the chip bus
    input  var logic         punt_n,     // an expansion card is answering
    input  var logic         scanen_n,   // test mode; see above
    input  var logic         cpu_in,     // _CPU, accepted and not used

    // ---- the register write that clears the overlay ----
    input  var logic [15:0]  addr,
    input  var logic         sel,
    input  var logic         we,
    input  var logic [15:0]  din,

    // ---- the selects ----
    output var logic         ramen_n,
    output var logic         regen_n,
    output var logic         romen_n,
    output var logic         bls_n,

    output var logic         waiting,
    output var logic         overlay_out
);

    wire [7:0] a23_16 = a;

    // The 24-bit map. Same boundaries as Budgie's, which is the same
    // machine's map and already has a mutation suite behind it.
    wire page_chip = (a23_16 <= 8'h1F);          // 2 MB of chip RAM
    wire page_rga  = (a23_16 == 8'hDF);          // the custom registers
    wire page_rom  = (a23_16 >= 8'hF8);          // 512 KB of ROM

    // BANK6 is $C00000-$DFFFFF, which is what Gary's specification
    // means by it: the top three bits of a 24-bit address being 110.
    wire bank6 = (a[23:21] == 3'b110);

    // ---- the overlay -------------------------------------------------------
    logic overlay_q;

    always_ff @(posedge clk) begin
        // Set by RESET, not cleared by it. A machine that came out of
        // reset with the overlay off would fetch its reset vector out
        // of uninitialised DRAM, which is a CPU exception before the
        // first instruction.
        if (rst)                                      overlay_q <= 1'b1;
        else if (sel && we && addr == OVL_OFFSET)     overlay_q <= din[OVL_BIT];
    end

    assign overlay_out = overlay_q;

    // While it is on, the ROM answers for the bottom of memory instead
    // of the chip RAM. The window is the ROM's own size, as on every
    // other Amiga.
    wire overlaid = overlay_q & (a23_16 <= 8'h07);

    // ---- who may answer ----------------------------------------------------
    //
    // A cycle, and nobody else claiming it. /PUNT is the expansion
    // port's override and it is checked here rather than per select,
    // because "do not answer this cycle" means all of them: a decode
    // that suppressed only some would have the board and the card both
    // driving.
    wire cycle = ~as_n & bg_n & punt_n;

    // A CPU access to anything on the chip bus waits while Alice has
    // it, and waiting means the selects are NOT asserted -- see
    // doc/budgie.md, where the same rule is worked out. Asserting them
    // and merely withholding the acknowledgement would put the custom
    // chips' addresses on a bus somebody else is using.
    wire on_chip_bus = page_chip | page_rga;
    wire held        = cycle & on_chip_bus & ~dbr_n;

    assign waiting = held;

    wire go = cycle & ~held;

    assign ramen_n = ~(go & page_chip & ~overlaid);
    assign regen_n = ~(go & page_rga);
    assign romen_n = ~(go & (page_rom | overlaid));

    // NOT qualified by the cycle, and that is deliberate: Gary's
    // specification does not qualify it either, and the quote is in
    // rtl/gary5719/gary5719.sv. The blitter is being told to get out of
    // the way of an address the CPU is presenting, which it is doing
    // whether or not the cycle has started.
    assign bls_n = ~bank6;

    // Accepted and not used, both of them, for the reasons at the top.
    // Named here so that "this pin does nothing in this core" is a
    // statement rather than a lint warning somebody silences later.
    wire _unused = scanen_n ^ cpu_in;

endmodule

`default_nettype wire
