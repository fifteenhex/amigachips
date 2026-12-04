// denise_super.sv - Super Denise: the 8373.
//
// The ECS display chip. Pin-compatible with an 8362 in both its
// packages, which is why it is a drop-in upgrade on an A500 -- and why
// everything it adds had to be fitted into registers that already
// existed and bits that were spare.
//
// What it adds over an OCS Denise:
//
//   THE IDENTIFICATION at $07C. OCS Denise has no register there at
//   all, so a read gets the floating bus; this answers $FFFC. It is how
//   software finds out whether the border and genlock features exist.
//
//   ECSENA, BPLCON0 bit 0, which gates every one of the new bits. That
//   is the whole compatibility story: an ECS machine running OCS
//   software must behave like an OCS machine, and OCS software leaves
//   that bit clear.
//
//   BPLCON3 at $106, whose border bits this implements: BRDRBLNK (the
//   border is blanked rather than filled with COLOR00) and BRDSPRT
//   (sprites are visible in the border -- a mouse pointer that can
//   leave the screen).
//
//   KILLEHB, BPLCON2 bit 9. Before this chip, six bitplanes ALWAYS
//   meant extra-half-brite unless HAM or dual playfield was on, because
//   EHB has no enable bit of its own. KILLEHB is the off switch, and it
//   is what lets a 6-plane screen have 64 independent colours... on
//   AGA. On ECS it gets a plain 32-colour screen with the sixth plane
//   free for something else.
//
//   SHRES, BPLCON0 bit 6: super-hires, 35 ns pixels -- four per colour
//   clock instead of two. This core reports it rather than generating
//   it, because the pixel rate is the clock generator's business; what
//   Denise contributes is the shifter rate, and the shifters here are
//   driven by pix_en from outside for exactly that reason.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_super (

    input  var logic        clk,
    input  var logic        rst,

    // ---- chipset register bus (RGA bits 8..1 from Agnus) ----
    input  var logic [8:1]  addr,
    input  var logic        we,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    output var logic        dout_oe,     // this chip is answering

    // ---- timing, from Agnus ----
    input  var logic        pix_en,      // one pulse per pixel
    input  var logic [8:0]  hpos,        // the beam's horizontal position
    input  var logic        line_start,  // start of a scanline

    // The display window, from Agnus. Outside it is the border.
    input  var logic        window,

    // ---- controller ports ----
    input  var logic [3:0]  quad_a,
    input  var logic [3:0]  quad_b,

    // ---- video out ----
    output var logic [11:0] rgb,         // 4 bits each of R, G, B

    // ---- what the rest of the machine needs to know ----
    output var logic [15:0] bplcon0_out,
    output var logic        hires,

    // ECS. SHRES asks the pixel clock for four pixels per colour clock
    // instead of two; blank asks the pad layer for black rather than a
    // colour. Both read zero on an OCS part.
    output var logic        shres,
    output var logic        blank,

    // AGA. The 24-bit colour is what Lisa's pins carry; `rgb` above is
    // the top nibble of each component, which is what an OCS or ECS
    // part has and what every earlier testbench checks.
    output var logic [23:0] rgb24,
    output var logic [1:0]  spres,       // AGA: the sprite pixel rate

    // ---- genlock, ECS and later ----
    //
    // /ZD is Super Denise's one extra pin and the whole point of
    // genlock: it tells external video hardware when the Amiga is
    // showing BACKGROUND, so another picture can be keyed through
    // there. BPLCON3's three remaining bits say what it carries.
    output var logic        zd,
    input  var logic        ext_blank,

    // The colour burst, which every Denise has on a pin of its own --
    // 18 on the DIP-48. See denise_burst.sv.
    input  var logic        vsync,
    output var logic        burst    // an external source's blanking
);

    denise8362 #(.ECS(1)) u_denise (
        .clk(clk),
        .rst(rst),
        .addr(addr),
        .we(we),
        .din(din),
        // An 8373 has sixteen data pins, like the 8362 it replaces.
        .din_hi(16'd0),
        .wide(1'b0),
        .dout(dout),
        .dout_oe(dout_oe),
        .pix_en(pix_en), .fast_en(pix_en),   // no SPRES before AGA
        .hpos(hpos),
        .line_start(line_start),
        .window(window),
        .quad_a(quad_a),
        .quad_b(quad_b),
        .rgb(rgb),
        .bplcon0_out(bplcon0_out),
        .hires(hires),
        .shres(shres),
        .blank(blank),
        .rgb24(rgb24),
        .spres(spres),
        .zd(zd),
        .ext_blank(ext_blank),
        .vsync(vsync),
        .burst(burst)
    );

endmodule

`default_nettype wire
