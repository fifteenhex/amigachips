// denise_colortable.sv - the 32 colour registers, HAM and EHB.
//
// The last stage of Denise's pixel pipeline: a 6-bit colour index in,
// 12-bit RGB out. Three modes share those 32 registers.
//
//   COLOR00..COLOR31   $180..$1BE   4 bits each of R, G, B
//
// NORMAL. Index 0..31 selects a register directly. Up to five bitplanes
// address all 32.
//
// EHB -- extra half-brite. With SIX bitplanes and neither HAM nor dual
// playfield, index bit 5 means "the colour in register index[4:0], at
// half brightness". That is how a 6-plane screen gets 64 colours out of
// 32 registers, and it is why so many Amiga pictures have a dark
// duplicate of their palette.
//
// HAM -- hold and modify. With BPLCON0's HOMOD set and six bitplanes,
// index bits 5..4 say what to do with bits 3..0:
//
//   00  set all three components from colour register 0..15
//   01  hold R and G, replace BLUE  with bits 3..0
//   10  hold G and B, replace RED   with bits 3..0
//   11  hold R and B, replace GREEN with bits 3..0
//
// So a HAM pixel can only change one component at a time, carrying the
// other two from the pixel to its left. That is the whole trick: 4096
// colours on screen at the cost of horizontal colour resolution. The
// "hold" register must therefore reset at the start of every LINE, not
// every frame -- otherwise the first pixels of a line inherit the last
// pixels of the one above and the picture smears diagonally.
//
// The colour registers are WRITE-ONLY on OCS Denise. ECS Super Denise
// and AGA Lisa can read them back; this does not, and returns zero.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_colortable (
    input  var logic        clk,
    input  var logic        rst,

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,

    input  var logic        pix_en,      // one pulse per pixel
    input  var logic [5:0]  index,       // the pixel's colour index
    input  var logic        ham,         // BPLCON0 HOMOD, with 6 planes
    input  var logic        ehb,         // 6 planes, not HAM, not dual pf
    input  var logic        line_start,  // resets the HAM hold register

    output var logic [11:0] rgb          // 4 bits each: {R, G, B}
);

    localparam logic [8:0] A_COLOR0 = 9'h180;

    // $180 + 2*n, so addr[8:1] == (A_COLOR0 >> 1) + n and the register
    // number is the low five bits.
    wire        sel   = (addr[8:6] == A_COLOR0[8:6]);
    wire [4:0]  regno = addr[5:1];

    logic [11:0] ctable [32];

    always_ff @(posedge clk) begin
        if (rst) begin
            for (int i = 0; i < 32; i++)
                ctable[i] <= 12'h000;
        end else if (we && sel) begin
            ctable[regno] <= din[11:0];
        end
    end

    // ---- the HAM hold register --------------------------------------------
    logic [11:0] hold;

    // One lookup serves both paths. A HAM "set" pixel is code 00, which
    // means index[5:4] == 00 and therefore index[4] == 0, so the 5-bit
    // index and the 4-bit HAM palette index are the SAME VALUE there. A
    // separate 4-bit lookup would be unreachable logic -- and was,
    // until a mutation run showed no test could tell the two apart.
    wire [11:0] base = ctable[index[4:0]];

    logic [11:0] next;

    always_comb begin
        if (ham) begin
            unique case (index[5:4])
                2'b00: next = base;    // see the note above
                2'b01: next = {hold[11:4],  index[3:0]};             // blue
                2'b10: next = {index[3:0],  hold[7:0]};              // red
                2'b11: next = {hold[11:8],  index[3:0], hold[3:0]};  // green
            endcase
        end else if (ehb && index[5]) begin
            // Half brightness: shift each 4-bit component down one.
            next = {1'b0, base[11:9], 1'b0, base[7:5], 1'b0, base[3:1]};
        end else begin
            next = base;
        end
    end

    always_ff @(posedge clk) begin
        if (rst)
            hold <= 12'h000;
        else if (line_start)
            // Reset per LINE. Carrying the hold across a line boundary
            // smears the picture diagonally.
            hold <= 12'h000;
        else if (pix_en)
            hold <= next;
    end

    assign rgb = next;

endmodule

`default_nettype wire
