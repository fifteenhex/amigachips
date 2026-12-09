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

module denise_priority #(
    // 6 up to ECS, 8 on AGA. With eight planes the colour index is
    // eight bits wide and reaches all 256 of Lisa's registers.
    parameter int PLANES = 6
) (
    input  var logic        clk,
    input  var logic        rst,

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,

    input  var logic [PLANES-1:0] planes,
    input  var logic [3:0]  pf1,
    input  var logic [3:0]  pf2,
    input  var logic        dblpf,

    // AGA only, from BPLCON3 and BPLCON4. PF2OF is where playfield 2's
    // colours start in dual-playfield mode, and BPLAM is XORed into
    // the index on its way out -- which is how AGA can move a whole
    // screen's colours without rewriting the palette.
    input  var logic [2:0]  pf2of,
    input  var logic [7:0]  bplam,

    // The sprites' palette offsets, BPLCON4's two nibbles on AGA. They
    // are the HIGH nibble of a sprite's colour index, so a value of 1
    // gives colours 16..31 -- which is what every part before AGA does,
    // and why these default to 1 rather than 0 and need no special
    // case for the older chips.
    input  var logic [3:0]  esprm,       // the even sprite of a pair
    input  var logic [3:0]  osprm,       // the odd one
    input  var logic [15:0] sprdat,     // 2 bits per sprite
    input  var logic [3:0]  attach,     // per pair

    // THE BORDER. Outside the display window there is no playfield --
    // the border is colour 0, which is why every Amiga screen's border
    // is whatever COLOR00 happens to be. Sprites have their own enable
    // because Super Denise can let them into the border (BRDSPRT) while
    // the playfield stays out.
    input  var logic        pf_ena,
    input  var logic        spr_ena,

    output var logic [7:0]  index,      // the colour index for this pixel
    // A SPRITE WON THIS PIXEL, and the playfield's own index whatever won:
    // HAM and EHB are decoded from the playfield only (WinUAE, minimig),
    // so the colour table needs to know which it is looking at, and the
    // HAM hold register keeps following the playfield under a sprite.
    output var logic        spr_sel,
    output var logic [7:0]  pf_idx,
    output var logic        killehb,    // BPLCON2 bit 9, ECS: no EHB
    output var logic        rdram       // BPLCON2 bit 8, AGA: colour reads on, writes off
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
    // RDRAM, bit 8, is AGA's and the colour table's business in the same
    // way: reported here, gated in denise8362.sv.
    assign rdram = bplcon2[8];

    // In the border the planes read as zero, whatever the shifters
    // hold. The shifters keep running -- they have to, the data is
    // already in flight -- so this is a gate on the way out and not a
    // reset.
    wire [PLANES-1:0] planes_b = pf_ena ? planes : {PLANES{1'b0}};
    wire [3:0]        pf1_b    = pf_ena ? pf1    : 4'd0;
    wire [3:0]        pf2_b    = pf_ena ? pf2    : 4'd0;

    // ---- the sprites ---------------------------------------------------
    //
    // Find the front-most pair with something to show. An attached pair
    // uses all four bits of both its sprites as one index.
    logic [3:0] pair_val  [4];
    logic [3:0] pair_on;
    logic [3:0] pair_even;   // the EVEN sprite is the one showing

    for (genvar g = 0; g < 4; g++) begin : g_pair
        wire [1:0] even_v = sprdat[4*g+1 : 4*g];
        wire [1:0] odd_v  = sprdat[4*g+3 : 4*g+2];
        assign pair_even[g] = (even_v != 2'b00);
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

    // An attached pair is one 16-colour sprite; an unattached one gets
    // its own four. The palette offset is the index's high nibble, and
    // WHICH offset depends on which sprite of the pair is showing --
    // the even sprite takes ESPRM and the odd one OSPRM. An attached
    // pair takes OSPRM for both, because the pair is one sprite and the
    // odd one carries the attach bit.
    //
    // With both offsets at 1 this is the familiar 16 + 4g + v, which is
    // why there is no separate OCS case.
    wire [3:0] prm = (attach[front_pair] | ~pair_even[front_pair])
                   ? osprm : esprm;

    wire [7:0] spr_index = attach[front_pair]
                         ? {prm, spr_v}
                         : {prm, front_pair, spr_v[1:0]};

    // ---- where playfield 2's colours start --------------------------------
    //
    // On OCS the second playfield of a dual-playfield screen uses
    // colours 9..15 -- the index with bit 3 set -- and that is all
    // there is. AGA's PF2OF chooses the offset instead, which is what
    // lets a dual-playfield screen have more than eight colours a side.
    // The values are from minimig's table.
    logic [7:0] pf2_base;

    always_comb begin
        if (PLANES >= 8) begin
            unique case (pf2of)
                3'd0: pf2_base = 8'd0;
                3'd1: pf2_base = 8'd2;
                3'd2: pf2_base = 8'd4;
                3'd3: pf2_base = 8'd8;
                3'd4: pf2_base = 8'd16;
                3'd5: pf2_base = 8'd32;
                3'd6: pf2_base = 8'd64;
                3'd7: pf2_base = 8'd128;
            endcase
        end else begin
            // OCS and ECS: colours 9..15, which is an offset of 8.
            pf2_base = 8'd8;
        end
    end

    // ---- the playfields -------------------------------------------------
    logic [7:0] pf_index;
    logic       pf_on;
    logic [2:0] pf_pri;

    always_comb begin
        if (dblpf) begin
            // Two independent playfields; PF2PRI says which is in front
            // of the other.
            if (pf2pri) begin
                if (pf2_b != 4'd0) begin
                    pf_index = pf2_base + {4'd0, pf2_b};
                    pf_on    = 1'b1;
                    pf_pri   = pf2p;
                end else if (pf1_b != 4'd0) begin
                    pf_index = {4'd0, pf1_b};
                    pf_on    = 1'b1;
                    pf_pri   = pf1p;
                end else begin
                    pf_index = 8'd0; pf_on = 1'b0; pf_pri = pf1p;
                end
            end else begin
                if (pf1_b != 4'd0) begin
                    pf_index = {4'd0, pf1_b};
                    pf_on    = 1'b1;
                    pf_pri   = pf1p;
                end else if (pf2_b != 4'd0) begin
                    pf_index = pf2_base + {4'd0, pf2_b};
                    pf_on    = 1'b1;
                    pf_pri   = pf2p;
                end else begin
                    pf_index = 8'd0; pf_on = 1'b0; pf_pri = pf1p;
                end
            end
        end else begin
            // One playfield: the planes are the index, and its priority
            // against the sprites is PF2P's, not PF1P's -- WinUAE and
            // minimig both. Kickstart's $24 sets the two fields equal,
            // which hid this; a game with PF1P != PF2P got every sprite
            // on the wrong side of its playfield.
            pf_index = 8'(planes_b);
            pf_on    = (planes_b != {PLANES{1'b0}});
            pf_pri   = pf2p;
        end
    end

    // ---- the decision ----------------------------------------------------
    //
    // A sprite pair is in front of the playfield when its number is less
    // than the playfield's priority value.
    wire sprite_in_front = any_sprite & spr_ena
                         & ({1'b0, front_pair} < pf_pri);

    // BPLAM (BPLCON4 bits 15..8) is XORed into the BITPLANE index and
    // not the sprites': it is there to move a playfield's colours
    // without rewriting the palette, and a sprite's colours are not
    // part of that. It is zero on anything before AGA.
    //
    // INDEX 0 TOO, inside the window: a transparent playfield pixel is
    // still the playfield's index 0, and BPLAM moves it like any other
    // (WinUAE's decode_pixel_aga, minimig's `plfdata ^ bplxor`). Only the
    // border is COLOR00 whatever BPLAM says. Lisa showed colour 0 there.
    wire [7:0] pf_final = pf_index ^ ((PLANES >= 8) ? bplam : 8'h00);

    assign spr_sel = sprite_in_front | (~pf_on & any_sprite & spr_ena);
    assign pf_idx  = pf_ena ? pf_final : 8'd0;

    always_comb begin
        if (sprite_in_front)
            index = spr_index;
        else if (pf_on)
            index = pf_final;
        else if (any_sprite & spr_ena)
            index = spr_index;
        else if (pf_ena)
            index = pf_final;      // the playfield's index 0, BPLAM and all
        else
            index = 8'd0;          // the border
    end

endmodule

`default_nettype wire
