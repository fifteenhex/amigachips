// amber.sv - Amber, the A3000's display enhancer.
//
// A line doubler. The Amiga's native video is 15.75 kHz, which is
// television timing, and no VGA monitor will take it; Amber turns it
// into 31.5 kHz by showing every line twice. That is the whole idea, and
// it is why an A3000 can be used with a PC monitor and an A2000 cannot.
//
// What it costs is vertical resolution on interlaced modes -- see "what
// this is not" below -- and what it buys is a picture that does not
// flicker at 50 Hz, which is the thing people actually complained
// about.
//
// HOW IT WORKS, and there is not much to it:
//
//   * one line of pixels goes into a buffer at the input rate;
//   * while the next line is going into the other buffer, the one just
//     captured is read out TWICE at double the rate.
//
// Two line buffers, a pixel counter on each side, and a flip. The
// arithmetic works out exactly: an input line of L pixels at rate f
// takes the same time as two output lines of L pixels at rate 2f, so
// the two sides never drift and no FIFO is needed.
//
// THE SYNC PULSE IS MEASURED TOO, and that is the part worth thinking
// about. A doubled line needs a sync pulse of its own in front of the
// second copy, or the monitor sees one line of twice the width instead
// of two lines. Where should it go? Nowhere invented: at the same place
// in the line as the INPUT's sync, because that is where the blanking
// is -- the part of the line with no picture in it. So the input side
// measures where the sync starts and how long it lasts, in pixels, and
// the output side puts one there in each copy. Nothing about the
// monitor's timing has to be assumed, and a mode with a different
// blanking position works without being told.
//
// THE LINE LENGTH IS MEASURED, NOT ASSUMED. Amber sits behind Denise,
// and on an ECS machine the line length is whatever BEAMCON0's HTOTAL
// says -- see doc/agnus_ecs.md. So the input side counts the pixels in
// each line and the output side uses that count for the next one. A
// doubler with the line length built in works on a PAL machine and
// shears the picture on an NTSC one.
//
// NO REGISTERS. Amber has no software interface: it is wired into the
// video path and told what to do by pins. That is worth stating because
// every other chip in this project is reached from the CPU and this one
// is not -- there is nothing for software to get wrong, and nothing for
// a driver to set up.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module amber #(
    // The longest line the buffers can hold. A PAL line is 227 colour
    // clocks, so 454 in hires pixels and 908 in super-hires; 1024 is
    // enough for any of them.
    parameter int MAX_PIXELS = 1024
) (
    // The clock here is the OUTPUT pixel clock, which is twice the
    // Amiga's. The input side is told when its pixels arrive.
    input  var logic         clk,
    input  var logic         rst,

    // ---- from Denise ----
    input  var logic         in_pix_en,   // one pulse per input pixel
    input  var logic [11:0]  in_rgb,
    input  var logic         in_line,     // start of an input line
    input  var logic         in_vsync,
    input  var logic         in_hsync,

    // ---- what to do ----
    //
    // With `bypass` set the video goes straight through. That is not a
    // convenience: an ECS productivity mode is already 31 kHz, and
    // doubling it again would ask the monitor for 63 kHz.
    input  var logic         bypass,

    // ---- to the monitor ----
    output var logic [11:0]  out_rgb,
    output var logic         out_hsync,
    output var logic         out_vsync,
    output var logic         out_pix_en,  // for whatever consumes this

    // ---- which copy of the line is on the screen ----
    //
    // Not a pin on the real chip; brought out because it is the one
    // thing a testbench cannot otherwise see, and because a scan
    // doubler that shows the SAME copy twice and one that shows two
    // different lines look identical from the outside.
    output var logic         out_second
);

    localparam int XW = $clog2(MAX_PIXELS);

    // Two line buffers. One is being filled while the other is read
    // out twice; `wr_bank` says which is which.
    logic [11:0] linebuf [2][MAX_PIXELS];
    logic        wr_bank;

    logic [XW-1:0] in_x;      // where the next input pixel goes
    logic [XW-1:0] len;       // how long the line being read out is
    logic [XW-1:0] out_x;
    logic          second;    // this is the second copy
    logic          active;    // a line is being read out

    // Where the input's sync pulse was, in pixels from the start of the
    // line, and how long it lasted. Measured on the line coming in and
    // used on the line going out.
    logic [XW-1:0] hs_at, hs_len;        // being measured
    logic [XW-1:0] hs_at_q, hs_len_q;    // for the line being shown
    logic          hs_run;

    logic          vsync_q;

    // ---- the input side ------------------------------------------------------
    always_ff @(posedge clk) begin
        if (rst) begin
            in_x      <= '0;
            wr_bank   <= 1'b0;
            len       <= '0;
            hs_at     <= '0;
            hs_len    <= '0;
            hs_at_q   <= '0;
            hs_len_q  <= '0;
            hs_run    <= 1'b0;
        end else if (in_line) begin
            // A line has ended. Its length is what the counter reached,
            // its sync is where it was seen, the banks swap, and the
            // output side starts on it.
            len      <= in_x;
            hs_at_q  <= hs_at;
            hs_len_q <= hs_len;
            // ONE, not zero: the pixel arriving on the same clock as
            // the line start belongs to the new line and is stored at
            // index 0, so the next one goes to index 1. Setting the
            // counter to zero here loses the first pixel of every line
            // and makes every line one pixel short -- which is a
            // one-pixel shear, growing down the screen.
            in_x     <= in_pix_en ? XW'(1) : XW'(0);
            hs_at    <= '0;
            hs_len   <= '0;
            hs_run   <= 1'b0;
            wr_bank  <= ~wr_bank;
        end else if (in_pix_en) begin
            if (in_x != XW'(MAX_PIXELS - 1))
                in_x <= in_x + 1'b1;
            if (in_hsync) begin
                if (!hs_run) begin
                    hs_at  <= in_x;
                    hs_run <= 1'b1;
                end
                hs_len <= hs_len + 1'b1;
            end
        end
    end

    // The write itself is separate from the counter so that the pixel
    // arriving on the same clock as the line start is still stored --
    // it belongs to the new line, at index 0 of the other bank.
    wire           wr_sel = in_line ? !wr_bank : wr_bank;
    wire [XW-1:0]  wr_x   = in_line ? XW'(0) : in_x;

    always_ff @(posedge clk) begin
        if (in_pix_en)
            linebuf[wr_sel][wr_x] <= in_rgb;
    end

    // ---- the output side -----------------------------------------------------
    //
    // One pixel per clock, which is twice the input rate, so the whole
    // line is read out in half the time it took to arrive -- and then
    // again, which fills the line.
    always_ff @(posedge clk) begin
        if (rst) begin
            out_x  <= '0;
            second <= 1'b0;
            active <= 1'b0;
        end else begin
            if (in_line) begin
                // Start on the line that has just finished arriving.
                out_x  <= '0;
                second <= 1'b0;
                active <= (in_x != 0);
            end else if (active) begin
                if (out_x >= len - 1'b1) begin
                    out_x <= '0;
                    if (!second) begin
                        // Round again. THIS is the line doubling.
                        second <= 1'b1;
                    end else begin
                        // Both copies shown; wait for the next line.
                        active <= 1'b0;
                    end
                end else begin
                    out_x <= out_x + 1'b1;
                end
            end
        end
    end

    // The vertical sync is passed through: doubling the lines does not
    // change where a field begins, and the monitor needs the frame rate
    // it always had.
    always_ff @(posedge clk) begin
        if (rst) vsync_q <= 1'b0;
        else     vsync_q <= in_vsync;
    end

    // The buffer being READ is the one not being written.
    wire [11:0] read_px = linebuf[!wr_bank][out_x];

    // A sync pulse in each copy, where the input's was.
    //
    // With no sync measured there is none to give -- Amber has nothing
    // to double, and inventing one would put a pulse in the middle of
    // the picture -- and that falls out of the range test rather than
    // needing a term of its own: with hs_len_q zero the window is
    // empty. An earlier version had an explicit "hs_len_q != 0" here
    // and the mutation that removed it could not be made to fail,
    // which is how dead logic announces itself.
    wire gen_hsync = active
                   & (out_x >= hs_at_q) & (out_x < hs_at_q + hs_len_q);

    assign out_rgb    = bypass ? in_rgb    : (active ? read_px : 12'h000);
    assign out_hsync  = bypass ? in_hsync  : gen_hsync;
    assign out_vsync  = bypass ? in_vsync  : vsync_q;
    assign out_pix_en = bypass ? in_pix_en : 1'b1;
    assign out_second = ~bypass & second;

endmodule

`default_nettype wire
