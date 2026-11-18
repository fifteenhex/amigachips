// budgie_clocks.sv - the A1200's clock tree, which is Budgie's.
//
// The pin table (rtl/budgie/budgie_pins.sv) put nine clock pins on
// this chip, and they are the same tree Fat Gary distributes on an
// A3000 -- see rtl/fatgary/fatgary.sv and doc/fatgary.md, where the
// same reasoning is worked out against the A3000's schematic:
//
//   in    OSC (94)       the crystal oscillator, 28.37516 MHz PAL
//         XCLK (97)      an external clock, for genlock
//         XCLKEN_ (98)   use it instead of the crystal
//
//   out   C28MHz (95)    the oscillator, buffered, for the chipset
//         CPUCLK (90)    14.18 MHz, the 68EC020's
//         C7MHz (92)     7.09 MHz, the 68000-era bus clock
//         CDAC_ (91)     7M shifted half a period, ACTIVE LOW here
//         CCK (36)       3.55 MHz, the colour clock
//         CCK_4 (35)     see below
//
// WHY THE DIVIDER IS THREE BITS AND FAT GARY'S IS TWO. Fat Gary is
// given 14 MHz and makes 7M and CCK from it; Budgie is given the
// 28 MHz crystal itself -- OSC and C28MHz are both on the package --
// so it has one more division to do, and CPUCLK is the first of them.
// A two-bit divider here would make a 14 MHz C7MHz and a machine whose
// chipset ran at twice its design rate, which is the kind of mistake
// that looks like it works until the display is wrong.
//
// CDAC_ IS ACTIVE LOW, by its name, where Fat Gary's CDAC is not. That
// is one inverter and it is also the only difference between the two
// chips' clock pins that the names actually assert, so it is worth
// getting right rather than assuming the trees are identical.
//
// WHAT CCK_4 IS, AND WHAT IS ASSUMED. Two readings of the name:
//
//   * CCK delayed a quarter of its period -- which is Fat Gary's CCKQ,
//     the signal the chipset needs so that Agnus and Denise can latch
//     either side of a colour clock edge; or
//   * CCK divided by four, 887 kHz, which nothing in the machine has
//     an obvious use for.
//
// The first is implemented, because every other Amiga has that signal
// and no Amiga has the second. It is an ASSUMPTION and it is recorded
// as an open question in doc/budgie.md rather than quietly chosen: a
// board would settle it in a minute with a scope, and this project has
// neither the board nor the scope.
//
// THE EXTERNAL CLOCK IS A SELECT, NOT A MUX, for the same reason as
// Fat Gary's: a recreation on an FPGA switches clock sources in a clock
// manager and not in logic, because a combinational mux between two
// free-running clocks makes a runt pulse at every changeover. So
// `osc_sel` says which source the design should be using and the
// switching is the integrator's problem. Tying them together with an
// AND-OR in here would be a core that cannot be synthesised safely.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module budgie_clocks (
    // The oscillator, which is this block's clock domain: a recreation
    // runs this on OSC itself, 28 MHz, not on something faster.
    input  var logic clk,
    input  var logic rst,

    // ---- genlock ----
    input  var logic xclken_n,
    output var logic osc_sel,     // 1 = use XCLK, 0 = use the crystal

    // ---- the tree ----
    output var logic c28m,
    output var logic cpuclk,
    output var logic c7m,
    output var logic cdac_n,
    output var logic cck,
    output var logic cck_4
);

    // Three bits: 28 -> 14 -> 7 -> 3.5.
    logic [2:0] clkdiv;

    always_ff @(posedge clk) begin
        if (rst) clkdiv <= 3'd0;
        else     clkdiv <= clkdiv + 3'd1;
    end

    // C28MHz is the oscillator buffered, so it is the clock itself and
    // not a division of it. Expressed as the divider's zeroth stage
    // would be 14 MHz, which is the trap this line exists to avoid.
    assign c28m   = clk;

    assign cpuclk = clkdiv[0];
    assign c7m    = clkdiv[1];
    assign cck    = clkdiv[2];

    // CDAC is 7M shifted a QUARTER of its period, which is one clock of
    // the 28 MHz oscillator -- so this chip can make the real thing
    // where Fat Gary, given only 14 MHz, has to settle for inverting 7M
    // (a half-period shift). That difference is the one benefit of
    // having OSC on the package and is worth not throwing away.
    //
    // Then inverted, because the pin is CDAC_ and not CDAC. Without
    // that inversion CDAC_ would come out identical to C7MHz, which is
    // the arithmetic telling you a shift has been dropped.
    logic c7m_q;
    always_ff @(posedge clk) begin
        if (rst) c7m_q <= 1'b0;
        else     c7m_q <= clkdiv[1];
    end
    assign cdac_n = ~c7m_q;

    // The colour clock a quarter of a period out of phase: with an
    // eight-count divider that is two counts, and the XOR is the
    // cheapest way to say it. Same expression as Fat Gary's CCKQ, one
    // bit further up the counter. See the note above about what CCK_4
    // is assumed to be.
    assign cck_4  = clkdiv[2] ^ clkdiv[1];

    assign osc_sel = ~xclken_n;

endmodule

`default_nettype wire
