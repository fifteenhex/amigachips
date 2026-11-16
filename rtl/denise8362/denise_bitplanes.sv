// denise_bitplanes.sv - the six bitplane shifters, scroll, and playfield
// assembly.
//
// Agnus fetches one 16-bit word per bitplane per fetch cycle and writes
// them to BPL1DAT..BPL6DAT. Denise shifts all six out in lockstep, MSB
// first, one bit per pixel, and the bit taken from each plane becomes
// one bit of the pixel's colour index.
//
//   BPL1DAT..BPL6DAT   $110..$11A
//   BPLCON0            $100   bit 15 HIRES, bits 14..12 BPU, bit 11 HOMOD,
//                             bit 10 DBLPF
//   BPLCON1            $102   bits 7..4 PF2 scroll, bits 3..0 PF1 scroll
//
// WRITING BPL1DAT IS WHAT STARTS A LINE. Agnus writes the planes in
// order and BPL1DAT last; that write is the trigger that loads every
// shifter at once. A core that loaded each shifter as its own register
// was written would shear the planes apart by a few pixels each, which
// looks like colour fringing on vertical edges.
//
// SCROLL. BPLCON1 delays each playfield by 0..15 pixels so a display can
// be scrolled smoothly without re-fetching. Odd planes (1, 3, 5) take
// PF1's delay and even planes (2, 4, 6) take PF2's -- which only makes
// sense once you know about dual playfield mode, where the odd planes
// are one independent playfield and the even planes another.
//
// DUAL PLAYFIELD. With BPLCON0's DBLPF set, the odd planes form
// playfield 1 (a 3-bit index into colours 0..7) and the even planes form
// playfield 2 (a 3-bit index that selects colours 8..15, i.e. with 8
// added). Priority between them is BPLCON2's job, not this module's.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_bitplanes #(
    // 6 up to ECS, 8 on AGA (Lisa). The dual-playfield halves grow with
    // it: four planes each instead of three.
    parameter int PLANES = 6
) (
    input  var logic        clk,
    input  var logic        rst,

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,

    input  var logic        pix_en,      // one pulse per pixel

    output var logic [PLANES-1:0] planes, // one bit per plane, this pixel
    output var logic [3:0]  pf1,         // playfield 1 index (odd planes)
    output var logic [3:0]  pf2,         // playfield 2 index (even planes)
    output var logic [3:0]  bpu,         // BPLCON0 bits 14..12, extended
    output var logic        hires,
    output var logic        homod,
    output var logic        dblpf,

    // BPLCON0 in full, for the bits that are not this block's business:
    // 9 COLOR (composite colour enable), 8 GAUD, 3 LPEN, 2 LACE,
    // 1 ERSY, 0 ECSENA. They belong to the chip level and to the video
    // output, not to the shifters.
    output var logic [15:0] bplcon0_out
);

    localparam logic [8:0] A_BPLCON0 = 9'h100;
    localparam logic [8:0] A_BPLCON1 = 9'h102;
    localparam logic [8:0] A_BPL1DAT = 9'h110;

    wire wr_bplcon0 = we & (addr == A_BPLCON0[8:1]);
    wire wr_bplcon1 = we & (addr == A_BPLCON1[8:1]);

    logic [15:0] bplcon0;
    // OCS BPLCON1 has only the two 4-bit scroll fields in bits 7..0.
    // Bits 15..8 are AGA's extra scroll resolution and belong to Alice
    // and Lisa, not here.
    logic [7:0]  bplcon1;

    always_ff @(posedge clk) begin
        if (rst) begin
            bplcon0 <= 16'd0;
            bplcon1 <= 8'd0;
        end else begin
            if (wr_bplcon0) bplcon0 <= din;
            if (wr_bplcon1) bplcon1 <= din[7:0];
        end
    end

    assign bplcon0_out = bplcon0;

    assign hires = bplcon0[15];
    // BPU is bits 14..12, plus BIT 4 as its top bit on AGA -- which is
    // nowhere near the other three, because by the time eight planes
    // were added bits 11..8 were taken. Alice has the same oddity for
    // the same reason; see rtl/agnus8367/agnus8367.sv.
    assign bpu   = {(PLANES >= 8) ? bplcon0[4] : 1'b0, bplcon0[14:12]};
    assign homod = bplcon0[11];
    assign dblpf = bplcon0[10];

    wire [3:0] pf1_scroll = bplcon1[3:0];
    wire [3:0] pf2_scroll = bplcon1[7:4];

    // ---- the latches and shifters -------------------------------------------
    //
    // Each plane has a latch, written by Agnus, and a shifter. A write to
    // BPL1DAT transfers every latch into every shifter at once, so the
    // planes stay aligned however Agnus ordered the writes.
    logic [15:0] latch   [PLANES];
    logic [15:0] shifter [PLANES];

    wire wr_bpldat = we & (addr[8:4] == A_BPL1DAT[8:4]);
    wire [2:0] bpldat_n = addr[3:1] - A_BPL1DAT[3:1];   // 0..5
    wire load = we & (addr == A_BPL1DAT[8:1]);

    for (genvar p = 0; p < PLANES; p++) begin : g_plane
        always_ff @(posedge clk) begin
            if (rst)
                latch[p] <= 16'd0;
            else if (wr_bpldat && bpldat_n == p[2:0])
                latch[p] <= din;
        end

        always_ff @(posedge clk) begin
            if (rst)
                shifter[p] <= 16'd0;
            else if (load)
                shifter[p] <= (p == 0) ? din : latch[p];
            else if (pix_en)
                shifter[p] <= {shifter[p][14:0], 1'b0};
        end
    end

    // ---- scroll -------------------------------------------------------------
    //
    // A SECOND shift register per plane, fed by the first one's output.
    // The pixel leaving the main shifter enters the scroller, so the bit
    // that left n pixels ago is sitting at scroller[n-1] -- a tapped
    // delay line, which is how the real chip does it.
    //
    // The obvious alternative, tapping the main shifter further down
    // instead, cannot work: the shifter shifts TOWARDS its output, so a
    // lower bit is a bit that has not arrived yet rather than one that
    // has been held back, and with a single set bit in the word the tap
    // never sees it at all.
    logic [15:0] scroller [PLANES];
    logic [PLANES-1:0] plane_bit;

    for (genvar p = 0; p < PLANES; p++) begin : g_scroll
        always_ff @(posedge clk) begin
            if (rst)
                scroller[p] <= 16'd0;
            else if (pix_en)
                scroller[p] <= {scroller[p][14:0], shifter[p][15]};
        end

        // tap[0] is the main shifter's own output -- no delay at all --
        // and tap[n] is the bit from n pixels ago.
        wire [15:0] tap = {scroller[p][14:0], shifter[p][15]};
        wire [3:0]  dly = (p % 2 == 0) ? pf1_scroll : pf2_scroll;
        assign plane_bit[p] = tap[dly];
    end

    assign planes = plane_bit;

    // Playfield 1 is planes 1, 3, 5 (indices 0, 2, 4); playfield 2 is
    // planes 2, 4, 6 (indices 1, 3, 5).
    // The odd-numbered planes are one playfield and the even-numbered
    // ones the other. With eight planes that is four bits each; with
    // six, three and a zero on top -- so the port is the same width
    // either way and the priority resolver does not have to care.
    // Written by indexing a padded copy rather than by selecting bits
    // 6 and 7 behind a condition: a bit select out of range is an error
    // even in a branch that cannot be taken, and the padded form says
    // the same thing without one.
    wire [7:0] pb = 8'(plane_bit);

    assign pf1 = {(PLANES >= 8) ? pb[6] : 1'b0, pb[4], pb[2], pb[0]};
    assign pf2 = {(PLANES >= 8) ? pb[7] : 1'b0, pb[5], pb[3], pb[1]};

endmodule

`default_nettype wire
