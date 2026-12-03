// ac_edge.sv - input synchroniser and edge detector.
//
// Every asynchronous pin that enters a chip core goes through one of
// these. The Amiga chips sample their inputs on a slow clock (the CIAs
// on the 68000's E clock, 709 kHz) while an FPGA recreation runs the
// core on something far faster, so an input has to be
//
//   * synchronised into the FPGA clock domain, and
//   * sampled at the rate the real chip sampled it.
//
// The second half is what makes this more than a two-flop
// synchroniser. A real CIA recognises at most one CNT edge per PHI2
// period; a core that detected edges on a 100 MHz clock would count
// several pulses where the chip counted one, and would count a
// bouncing keyboard clock line as a burst. So the edge is detected
// between consecutive SAMPLE_EN ticks, not between consecutive clocks.
//
// The two free-running flops come FIRST and the tick-sampled flop
// third, so both inputs to the edge compare are metastability-resolved.
// Comparing the tick-sampled value against a single-flop value would
// be one flop short and would glitch `rise` on a marginal setup.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module ac_edge (
    input  var logic clk,
    input  var logic rst,        // synchronous, active high
    input  var logic sample_en,  // tick at the rate the real chip sampled
    input  var logic pin,        // asynchronous input

    output var logic level,      // the level as of the last tick
    output var logic now,        // the level now, synchronised but not
                                 // held to a tick: what a port READ sees
    output var logic rise,       // 1 for one clk when a tick sees 0 -> 1
    output var logic fall        // 1 for one clk when a tick sees 1 -> 0
);

    logic meta1, meta2;  // free-running, resolve metastability
    logic sync;          // the value as of the previous tick

    // The synchroniser flops are deliberately NOT reset: a reset value
    // is a value the pin may not have, and the first thing this module
    // does on release is compare the two.
    //
    // That is also why `sync` TRACKS the input while rst is high instead
    // of being held at 0. Most of these pins idle high -- CNT, SP and
    // FLAG all have pullups on the die or on the board -- so a `sync`
    // forced to 0 under reset makes the first tick after release see a
    // 0 -> 1 transition that never happened on the pin. That phantom
    // edge counted a CNT pulse and shifted a bit into the serial port
    // out of reset, which put every subsequent keyboard byte one bit out
    // of step.
    always_ff @(posedge clk) begin
        meta1 <= pin;
        meta2 <= meta1;
        if (rst)
            sync <= meta2;
        else if (sample_en)
            sync <= meta2;
    end

    assign level = sync;
    assign now   = meta2;

    // Qualified by sample_en so each is a single-clk pulse that lands on
    // a tick, which lets a counter use it directly as its enable. Held
    // off during reset so nothing counts an edge before the chip is
    // alive.
    assign rise = ~rst & sample_en & ~sync &  meta2;
    assign fall = ~rst & sample_en &  sync & ~meta2;

endmodule

`default_nettype wire
