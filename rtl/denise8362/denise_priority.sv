// denise_priority.sv - who is in front: playfields and sprites.
//
// The last decision before the colour table. For each pixel Denise has
// up to six bitplane bits and eight sprites, and has to pick one colour
// index from them.
//
//   BPLCON2  $104   bit 6 PF2PRI, bits 5..3 PF2P2..0, bits 2..0 PF1P2..0
//
// SPRITE PAIRS ARE THE UNIT OF PRIORITY. Pair 0 (sprites 0 and 1) is
// always in front of pair 1, which is in front of pair 2, then pair 3.
// That order is fixed in silicon and nothing can change it -- which is
// why a game that wants its player in front puts it on sprites 0/1.
//
// PLAYFIELD PRIORITY. PF1P and PF2P each hold a number 0..7 saying where
// that playfield sits in the chain: sprite pair g is in front of the
// playfield if and only if g < P. So P = 0 puts the playfield behind
// every sprite, and P >= 4 puts it in front of all of them.
//
// COLOURS
//   single playfield: the six plane bits are the colour index directly
//   dual playfield:   playfield 1 is planes 1,3,5 -> colours 1..7
//                     playfield 2 is planes 2,4,6 -> colours 9..15
//   sprites:          pair g, 2-bit value v -> colour 16 + 4g + v
//   attached pair:    the four bits of both sprites -> colour 16 + v
//
// Index 0 means transparent for a playfield, and a sprite value of 0
// means transparent for a sprite. If everything is transparent the
// result is colour 0, the background.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_priority (
    input  var logic        clk,
    input  var logic        rst,

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,

    input  var logic [5:0]  planes,
    input  var logic [2:0]  pf1,
    input  var logic [2:0]  pf2,
    input  var logic        dblpf,
    input  var logic [15:0] sprdat,     // 2 bits per sprite
    input  var logic [3:0]  attach,     // per pair

    // THE BORDER. Outside the display window there is no playfield --
    // the border is colour 0, which is why every Amiga screen's border
    // is whatever COLOR00 happens to be. Sprites have their own enable
    // because Super Denise can let them into the border (BRDSPRT) while
    // the playfield stays out.
    input  var logic        pf_ena,
    input  var logic        spr_ena,

    output var logic [5:0]  index,      // the colour index for this pixel
    output var logic        killehb     // BPLCON2 bit 9, ECS: no EHB
);

    localparam logic [8:0] A_BPLCON2 = 9'h104;

    logic [9:0] bplcon2;

    always_ff @(posedge clk) begin
        if (rst)
            bplcon2 <= 10'd0;
        else if (we && addr == A_BPLCON2[8:1])
            bplcon2 <= din[9:0];
    end

    wire       pf2pri = bplcon2[6];
    wire [2:0] pf2p   = bplcon2[5:3];
    wire [2:0] pf1p   = bplcon2[2:0];

    // KILLEHB is bit 9 and is an ECS addition. It is reported rather
    // than acted on here, because EHB is the colour table's business:
    // see denise8362.sv, which gates it with its own ECS parameter.
    assign killehb = bplcon2[9];

    // In the border the planes read as zero, whatever the shifters
    // hold. The shifters keep running -- they have to, the data is
    // already in flight -- so this is a gate on the way out and not a
    // reset.
    wire [5:0] planes_b = pf_ena ? planes : 6'd0;
    wire [2:0] pf1_b    = pf_ena ? pf1    : 3'd0;
    wire [2:0] pf2_b    = pf_ena ? pf2    : 3'd0;

    // ---- the sprites ---------------------------------------------------
    //
    // Find the front-most pair with something to show. An attached pair
    // uses all four bits of both its sprites as one index.
    logic [3:0] pair_val  [4];
    logic [3:0] pair_on;

    for (genvar g = 0; g < 4; g++) begin : g_pair
        wire [1:0] even_v = sprdat[4*g+1 : 4*g];
        wire [1:0] odd_v  = sprdat[4*g+3 : 4*g+2];
        assign pair_val[g] = attach[g] ? {odd_v, even_v}
                                       : {2'b00, (even_v != 2'b00) ? even_v
                                                                   : odd_v};
        assign pair_on[g]  = attach[g] ? ({odd_v, even_v} != 4'b0000)
                                       : ((even_v != 2'b00) | (odd_v != 2'b00));
    end

    logic [1:0] front_pair;
    logic       any_sprite;

    always_comb begin
        if      (pair_on[0]) begin front_pair = 2'd0; any_sprite = 1'b1; end
        else if (pair_on[1]) begin front_pair = 2'd1; any_sprite = 1'b1; end
        else if (pair_on[2]) begin front_pair = 2'd2; any_sprite = 1'b1; end
        else if (pair_on[3]) begin front_pair = 2'd3; any_sprite = 1'b1; end
        else                 begin front_pair = 2'd0; any_sprite = 1'b0; end
    end

    wire [3:0] spr_v = pair_val[front_pair];

    // An attached pair is one 16-colour sprite in colours 16..31; an
    // unattached one gets its own four: 16 + 4g + v.
    wire [5:0] spr_index = attach[front_pair]
                         ? (6'd16 + {2'b00, spr_v})
                         : (6'd16 + {2'b00, front_pair, 2'b00}
                                  + {4'b0000, spr_v[1:0]});

    // ---- the playfields -------------------------------------------------
    logic [5:0] pf_index;
    logic       pf_on;
    logic [2:0] pf_pri;

    always_comb begin
        if (dblpf) begin
            // Two independent playfields; PF2PRI says which is in front
            // of the other.
            if (pf2pri) begin
                if (pf2_b != 3'd0) begin
                    pf_index = {2'b00, 1'b1, pf2_b}; // colours 9..15
                    pf_on    = 1'b1;
                    pf_pri   = pf2p;
                end else if (pf1_b != 3'd0) begin
                    pf_index = {3'b000, pf1_b};      // colours 1..7
                    pf_on    = 1'b1;
                    pf_pri   = pf1p;
                end else begin
                    pf_index = 6'd0; pf_on = 1'b0; pf_pri = pf1p;
                end
            end else begin
                if (pf1_b != 3'd0) begin
                    pf_index = {3'b000, pf1_b};
                    pf_on    = 1'b1;
                    pf_pri   = pf1p;
                end else if (pf2_b != 3'd0) begin
                    pf_index = {2'b00, 1'b1, pf2_b};
                    pf_on    = 1'b1;
                    pf_pri   = pf2p;
                end else begin
                    pf_index = 6'd0; pf_on = 1'b0; pf_pri = pf1p;
                end
            end
        end else begin
            // One playfield: the planes are the index.
            pf_index = planes_b;
            pf_on    = (planes_b != 6'd0);
            pf_pri   = pf1p;
        end
    end

    // ---- the decision ----------------------------------------------------
    //
    // A sprite pair is in front of the playfield when its number is less
    // than the playfield's priority value.
    wire sprite_in_front = any_sprite & spr_ena
                         & ({1'b0, front_pair} < pf_pri);

    always_comb begin
        if (sprite_in_front)
            index = spr_index;
        else if (pf_on)
            index = pf_index;
        else if (any_sprite & spr_ena)
            index = spr_index;
        else
            index = 6'd0;          // background
    end

endmodule

`default_nettype wire
