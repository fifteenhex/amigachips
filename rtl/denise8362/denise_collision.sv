// denise_collision.sv - collision detection.
//
// Denise reports, per frame, which objects overlapped: playfield against
// playfield, each playfield against each sprite pair, and each sprite
// pair against each other. Hardware collision detection is why early
// Amiga games could do sprite-accurate hit tests for free.
//
//   CLXCON  $098  write  what counts as a collision
//   CLXDAT  $00E  read   what collided -- CLEARED BY READING
//
// CLXCON
//   15..12  ENSP7, ENSP5, ENSP3, ENSP1  include the ODD sprite of each
//           pair. With the bit clear only the even sprite of the pair
//           takes part.
//   11..6   ENBP6..ENBP1   which bitplanes take part
//    5..0   MVBP6..MVBP1   the value each enabled plane must have
//
// A plane "matches" if it equals its MVBP bit, or if it is not enabled
// at all -- a disabled plane is ignored rather than required to be zero.
//
// CLXDAT, and bit 15 always reads 1:
//    0  playfield 1 against playfield 2 (odd planes against even)
//    1..4  odd planes against sprite pair 0..3
//    5..8  even planes against sprite pair 0..3
//    9  pair 0 against pair 1      12  pair 1 against pair 2
//   10  pair 0 against pair 2      13  pair 1 against pair 3
//   11  pair 0 against pair 3      14  pair 2 against pair 3
//
// Collisions accumulate until the register is read, so software reads it
// once per frame and gets everything that happened. Reading clears it,
// which means reading it twice loses the answer -- a classic Amiga bug.
//
// AN UNDOCUMENTED BEHAVIOUR. In SINGLE playfield mode the odd-plane
// match additionally requires the even-plane match. That is not in any
// documentation; it was worked out from the game Rotor, and WinUAE's
// sources record it as the only known game that needs it. It also fixes
// a helicopter crash in Spaceport and a stuck player sprite in Archon.
// It is reproduced here because a chip that behaves "as documented"
// would break those games on real hardware.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_collision #(
    // 6 up to ECS, 8 on AGA: CLXCON2 adds the enable and match bits for
    // planes 7 and 8, which CLXCON has no room for.
    parameter int PLANES = 6
) (
    input  var logic        clk,
    input  var logic        rst,

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    // Whether this block is answering, for the pad layer: CLXDAT reads
    // zero whenever nothing has collided, which is most of the time,
    // and that is indistinguishable from an address that is not ours.
    output var logic        dout_oe,

    input  var logic        pix_en,
    input  var logic [PLANES-1:0] planes, // this pixel's bitplane bits
    input  var logic [7:0]  spr_active,  // which sprites cover this pixel
    input  var logic        dblpf        // BPLCON0 DBLPF
);

    localparam logic [8:0] A_CLXCON = 9'h098;
    localparam logic [8:0] A_CLXDAT = 9'h00E;

    wire wr_clxcon = we & (addr == A_CLXCON[8:1]);
    wire rd_clxdat = ~we & (addr == A_CLXDAT[8:1]);

    logic [15:0] clxcon;
    logic [14:0] clxdat;

    // UNVERIFIED RESET VALUE. $0FFF enables all six planes with a match
    // value of all ones, which is what minimig resets to and calls
    // "safe". Resetting to zero would DISABLE every plane, and a
    // disabled plane is ignored rather than required to be zero -- so
    // every plane would match and collisions would be reported on every
    // pixel. The real chip's reset value is not documented anywhere
    // found so far.
    always_ff @(posedge clk) begin
        if (rst)
            clxcon <= 16'h0FFF;
        else if (wr_clxcon)
            clxcon <= din;
    end

    // CLXCON2 at $10E, AGA only: bits 7..6 are ENBP8 and ENBP7 and bits
    // 1..0 are MVBP8 and MVBP7. CLXCON had no room for them, so the two
    // extra planes got a register of their own.
    //
    // AND A WRITE TO CLXCON CLEARS IT, which is the same compatibility
    // trick DIWHIGH uses: software written before AGA sets CLXCON and
    // gets the behaviour it expects, whatever was left in CLXCON2 by
    // whatever ran before it.
    localparam logic [8:0] A_CLXCON2 = 9'h10E;

    logic [1:0] enbp2, mvbp2;

    always_ff @(posedge clk) begin
        if (rst) begin
            enbp2 <= 2'b00;
            mvbp2 <= 2'b00;
        end else if (we && addr == A_CLXCON[8:1]) begin
            enbp2 <= 2'b00;
            mvbp2 <= 2'b00;
        end else if (we && addr == A_CLXCON2[8:1] && PLANES >= 8) begin
            enbp2 <= din[7:6];
            mvbp2 <= din[1:0];
        end
    end

    wire [PLANES-1:0] enbp = (PLANES >= 8)
                           ? PLANES'({enbp2, clxcon[11:6]})
                           : PLANES'(clxcon[11:6]);
    wire [PLANES-1:0] mvbp = (PLANES >= 8)
                           ? PLANES'({mvbp2, clxcon[5:0]})
                           : PLANES'(clxcon[5:0]);

    // A plane matches if it equals its match value, or is not enabled.
    wire [PLANES-1:0] bm = (planes ~^ mvbp) | ~enbp;

    // Planes 1, 3, 5 are the odd playfield; 2, 4, 6 the even one.
    // With eight planes there are four of each, and the two extra ones
    // join the playfields they belong to: plane 7 is odd and plane 8 is
    // even.
    wire [7:0] bm8 = (PLANES >= 8) ? 8'(bm) : {2'b11, 6'(bm)};

    wire evenmatch    = bm8[1] & bm8[3] & bm8[5] & bm8[7];
    wire oddmatch_raw = bm8[0] & bm8[2] & bm8[4] & bm8[6];

    // The undocumented part: in single-playfield mode the odd match also
    // needs the even match. See the note above.
    wire oddmatch = oddmatch_raw & (dblpf | evenmatch);

    // A sprite pair takes part if its even sprite is here, or its odd
    // sprite is and the matching ENSP bit is set.
    wire [3:0] sprmatch;
    for (genvar g = 0; g < 4; g++) begin : g_spr
        assign sprmatch[g] = spr_active[2*g]
                           | (spr_active[2*g+1] & clxcon[12+g]);
    end

    logic [14:0] cl;

    always_comb begin
        cl[0]  = evenmatch   & oddmatch;
        cl[1]  = oddmatch    & sprmatch[0];
        cl[2]  = oddmatch    & sprmatch[1];
        cl[3]  = oddmatch    & sprmatch[2];
        cl[4]  = oddmatch    & sprmatch[3];
        cl[5]  = evenmatch   & sprmatch[0];
        cl[6]  = evenmatch   & sprmatch[1];
        cl[7]  = evenmatch   & sprmatch[2];
        cl[8]  = evenmatch   & sprmatch[3];
        cl[9]  = sprmatch[0] & sprmatch[1];
        cl[10] = sprmatch[0] & sprmatch[2];
        cl[11] = sprmatch[0] & sprmatch[3];
        cl[12] = sprmatch[1] & sprmatch[2];
        cl[13] = sprmatch[1] & sprmatch[3];
        cl[14] = sprmatch[2] & sprmatch[3];
    end

    // Accumulate until read. The clear happens on the read, and the
    // collisions of the pixel being drawn at that moment are admitted
    // rather than dropped -- losing one would be a hit the game never
    // finds out about.
    always_ff @(posedge clk) begin
        if (rst)
            clxdat <= 15'd0;
        else if (rd_clxdat)
            clxdat <= pix_en ? cl : 15'd0;
        else if (pix_en)
            clxdat <= clxdat | cl;
    end

    assign dout = rd_clxdat ? {1'b1, clxdat} : 16'h0000;

    assign dout_oe = rd_clxdat;

endmodule

`default_nettype wire
