// agnus_beam.sv - the beam counters: where the electron beam is.
//
// Everything in an Amiga's display is timed from these two counters, and
// nothing else in the machine has them. Agnus counts colour clocks
// across a line and lines down a frame, generates the sync pulses, and
// publishes the position so the copper can wait on it and software can
// read it.
//
//   VPOSR   $004  read   bit 15 LOF, bit 0 V8
//   VHPOSR  $006  read   15..8 V7..V0, 7..0 H8..H1
//   VPOS    $02A  write  bit 15 LOF, bit 0 V8
//   VHPOS   $02C  write  the rest
//
// THE NUMBERS. A PAL line is 227 colour clocks and a PAL frame 312 of
// them; 227 x 312 x (1/3.546895 MHz) is 50.08 Hz, which is where the
// Amiga's famous 50 Hz comes from. NTSC is 227.5 colour clocks and 262
// lines: 227.5 x 262 / 3.579545 MHz = 60.06 Hz. The half is real -- NTSC
// lines alternate between 227 and 228 -- and it is why NTSC Amigas have
// a slightly wobbly left edge that PAL ones do not.
//
// LOF, the long frame bit, is how interlace works: in an interlaced
// display alternate frames have one extra line, so the second field's
// scanlines fall between the first's. LOF says which kind of frame this
// is, and it is both readable and writable -- software can force a
// field, which is how some demos get a stable interlaced picture.
//
// UNVERIFIED: the sync pulse positions below. The line and frame lengths
// are solid -- they fall out of the frame rates -- but exactly which
// colour clock HSYNC starts on, and which lines carry VSYNC, are
// parameters here with approximate defaults rather than figures taken
// from a document. They affect where the picture sits on a monitor, not
// whether the machine works, and a scope will settle them.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_beam #(
    // Colour clocks per line. PAL is always 227; NTSC alternates 227
    // and 228 to make 227.5 on average.
    parameter int H_LEN_PAL   = 227,
    parameter int H_LEN_NTSC  = 227,
    parameter bit NTSC_HALFLINE = 1'b1,

    // Lines per frame, short frame. A long frame has one more.
    parameter int V_LEN_PAL   = 312,
    parameter int V_LEN_NTSC  = 262,

    // Sync pulses. UNVERIFIED -- see the note above.
    parameter int HSYNC_START = 18,
    parameter int HSYNC_END   = 28,
    parameter int VSYNC_START = 2,
    parameter int VSYNC_END   = 5,
    parameter int HBLANK_END  = 54,     // display can start after this
    parameter int VBLANK_END  = 26
) (
    input  var logic        clk,
    input  var logic        rst,
    input  var logic        cck,         // colour clock enable

    input  var logic        ntsc,        // 0 = PAL, 1 = NTSC
    input  var logic        lace,        // BPLCON0 LACE: interlaced

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,
    output var logic [15:0] dout,

    output var logic [8:0]  hpos,
    output var logic [8:0]  vpos,
    output var logic        lof,         // this is a long frame
    output var logic        line_start,  // first colour clock of a line
    output var logic        frame_start, // first colour clock of a frame
    output var logic        hsync,
    output var logic        vsync,
    output var logic        hblank,
    output var logic        vblank
);

    localparam logic [8:0] A_VPOSR  = 9'h004;
    localparam logic [8:0] A_VHPOSR = 9'h006;
    localparam logic [8:0] A_VPOS   = 9'h02A;
    localparam logic [8:0] A_VHPOS  = 9'h02C;

    wire sel_vposr  = (addr == A_VPOSR[8:1]);
    wire sel_vhposr = (addr == A_VHPOSR[8:1]);
    wire wr_vpos    = we & (addr == A_VPOS[8:1]);
    wire wr_vhpos   = we & (addr == A_VHPOS[8:1]);

    logic [8:0] h, v;
    logic       lof_q;
    logic       halfline;   // NTSC: this line is the long one

    // ---- line and frame lengths ------------------------------------------
    wire [8:0] h_len = ntsc
                     ? 9'(H_LEN_NTSC + (NTSC_HALFLINE && halfline ? 1 : 0))
                     : 9'(H_LEN_PAL);

    // A long frame has one extra line, and only when interlaced -- a
    // non-interlaced display is every frame the same length.
    wire [8:0] v_len = (ntsc ? 9'(V_LEN_NTSC) : 9'(V_LEN_PAL))
                     + 9'((lace && lof_q) ? 1 : 0);

    wire h_last = (h >= h_len - 9'd1);
    wire v_last = (v >= v_len - 9'd1);

    assign line_start  = cck & h_last;
    assign frame_start = cck & h_last & v_last;

    always_ff @(posedge clk) begin
        if (rst) begin
            h        <= 9'd0;
            v        <= 9'd0;
            lof_q    <= 1'b0;
            halfline <= 1'b0;
        end else begin
            // Software can place the beam. This is what VPOS/VHPOS are
            // for, and some copper tricks rely on it.
            if (wr_vpos) begin
                v[8]  <= din[0];
                lof_q <= din[15];
            end
            if (wr_vhpos) begin
                v[7:0] <= din[15:8];
                h[7:0] <= din[7:0];
            end

            if (cck) begin
                if (h_last) begin
                    h        <= 9'd0;
                    halfline <= ~halfline;
                    if (v_last) begin
                        v <= 9'd0;
                        // The field alternates only when interlaced.
                        if (lace)
                            lof_q <= ~lof_q;
                    end else begin
                        v <= v + 9'd1;
                    end
                end else begin
                    h <= h + 9'd1;
                end
            end
        end
    end

    assign hpos = h;
    assign vpos = v;
    assign lof  = lof_q;

    // ---- sync and blanking -------------------------------------------------
    assign hsync  = (h >= 9'(HSYNC_START)) & (h < 9'(HSYNC_END));
    assign vsync  = (v >= 9'(VSYNC_START)) & (v < 9'(VSYNC_END));
    assign hblank = (h < 9'(HBLANK_END));
    assign vblank = (v < 9'(VBLANK_END));

    // ---- reads ---------------------------------------------------------------
    //
    // VPOSR carries only the long-frame bit and the top bit of the
    // vertical counter; everything else is in VHPOSR. Bits 14..8 are the
    // chip identification on ECS Agnus and read zero on OCS.
    always_comb begin
        if (sel_vposr)
            dout = {lof_q, 7'b0000000, 7'b0000000, v[8]};
        else if (sel_vhposr)
            // The horizontal counter IS in colour clocks (0..226), so
            // the byte the datasheet calls H8..H1 is that count. An
            // earlier version reported h[8:1] here, dividing by two a
            // second time, and the copper's position comparison
            // disagreed with the counter by a factor of two.
            dout = {v[7:0], h[7:0]};
        else
            dout = 16'h0000;
    end

endmodule

`default_nettype wire
