// denise_burst.sv - the colour burst gate.
//
// _BURST IS THE COLOUR BURST, not a memory burst, and the A4000
// schematic is what settled it: on sheet 10 the net sits in a group
// with BLANK, ZD, _HSYNC, _XCLKEN, ABLUE and _BCSYNC -- every one of
// them a video signal going to the encoder side of the board. "Burst"
// in a video context is the reference a receiver phase-locks its
// subcarrier oscillator to, sent on the back porch of every line.
// Without it a composite receiver has nothing to measure chroma
// against and shows a monochrome picture, which is a fault worth being
// able to produce.
//
// EVERY DENISE HAS THE PIN -- 18 on the 8362's DIP-48 (BURST*) and 58
// on Lisa's PLCC-84 (_BURST) -- so this block is instantiated by both.
// The window is a property of the video standard and not of the chip.
//
// Lisa's option straps used to live in this file and are now in
// rtl/denise8362/denise_opts.sv: they are a feature of the A4000's
// BOARD, the 8362 has no such pins, and the two things were only ever
// together because they were read off the same schematic sheet.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_burst #(
    // The back porch, in colour clocks from the start of a line. A PAL
    // line is 227 colour clocks and sync is about 4.7 us of its 64,
    // which is 17; the burst follows it after a short breezeway.
    parameter int BURST_START = 20,
    // About 2.25 us, which is ten cycles of a 4.43 MHz subcarrier and
    // eight colour clocks.
    parameter int BURST_LEN   = 8
) (
    input  var logic           clk,
    input  var logic           rst,

    // ---- the beam ----
    input  var logic           pix_en,      // one tick per colour clock
    input  var logic           line_start,
    input  var logic           vsync,

    // ---- the colour burst gate ----
    output var logic           burst
);

    // ---- the burst gate ------------------------------------------------------
    //
    // Counted in colour clocks from the start of the line, which is the
    // only timebase this chip has. A counter rather than a comparison
    // against `hpos`, because the window is defined relative to the
    // line's own start and not to an absolute beam position -- those
    // differ the moment HTOTAL is reprogrammed, which an ECS or AGA
    // part allows.
    logic [8:0] hcount;

    always_ff @(posedge clk) begin
        if (rst)             hcount <= 9'd0;
        else if (line_start) hcount <= 9'd0;
        else if (pix_en)     hcount <= hcount + 9'd1;
    end

    // Suppressed through vertical sync: the broad pulses carry no
    // burst, in both standards. A receiver that saw burst there would
    // be phase-locking to a signal that is not on the back porch.
    assign burst = ~vsync
                 & (hcount >= 9'(BURST_START))
                 & (hcount <  9'(BURST_START + BURST_LEN));

endmodule

`default_nettype wire
