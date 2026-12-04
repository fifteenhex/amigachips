// denise_lisa.sv - Lisa: the AGA display chip, 391227.
//
// Denise again, with eight bitplanes, 256 colours out of a 24-bit
// palette, and HAM8. In the A1200, the A4000 and the CD32; the half of
// AGA that displays, where Alice is the half that fetches.
//
// WHAT IT ADDS over Super Denise, which it also is -- every ECS feature
// is still here:
//
//   256 COLOUR REGISTERS, reached through the same 32 addresses:
//   BPLCON3's BANK field picks which block of 32 a write lands in, so
//   software writes a bank number and then 32 colours, eight times
//   over.
//
//   24-BIT COLOUR, written in two halves. With LOCT clear a write sets
//   the HIGH nibble of each component and the low one with the same
//   value; with LOCT set it sets only the low nibble. That is what
//   makes OCS software work unchanged: a 4-bit $F becomes $FF rather
//   than $F0, so white stays white instead of going slightly grey.
//
//   HAM8, whose instruction is the other way up from HAM6 -- the code
//   is in the index's bottom two bits and the value in the top six. A
//   core that kept HAM6's layout decodes an 8-plane HAM picture as
//   noise.
//
//   BPLAM (BPLCON4 bits 15..8), XORed into the bitplane colour index on
//   its way out. That is how AGA moves a whole screen's colours without
//   rewriting the palette -- and it is XORed into the PLAYFIELD index
//   only, because a sprite's colours are not part of that screen.
//
//   PF2OF (BPLCON3 bits 12..10), where playfield 2's colours start in
//   a dual-playfield screen. On OCS that is fixed at 8; here it is 0,
//   2, 4, 8, 16, 32, 64 or 128, which is what lets each playfield of a
//   dual-playfield screen have more than eight colours.
//
//   THE IDENTIFICATION at $07C reads $00F8, where Super Denise reads
//   $FFFC. An AGA program that read $FFFC would decide it was on an ECS
//   machine and offer none of the AGA modes.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_lisa (

    input  var logic        clk,
    input  var logic        rst,

    // ---- chipset register bus (RGA bits 8..1 from Agnus) ----
    input  var logic [8:1]  addr,
    input  var logic        we,
    input  var logic [15:0] din,
    // Lisa's data bus is 32 bits: D0-D31 on pins 2-8, 59-82 and 84.
    input  var logic [15:0] din_hi,
    input  var logic        wide,
    output var logic [15:0] dout,
    output var logic        dout_oe,     // this chip is answering

    // ---- timing, from Agnus ----
    input  var logic        pix_en,      // one pulse per pixel
    input  var logic        fast_en,     // one per super-hires pixel (SPRES)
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
    input  var logic        ext_blank,   // an external source's blanking

    // ---- the colour burst, and the board's option straps ----
    //
    // Two of Lisa's own pins, and both were read wrong until the A4000
    // schematic settled them: _BURST (58) is the COLOUR burst gate,
    // which sits in the video group with BLANK and the syncs, and
    // MDAT (20) / _MLD (21) with SCLK are a serial read of the eight
    // jumpers on J975 through a 74HCT166. See
    // rtl/denise8362/denise_burst.sv and denise_opts.sv.
    input  var logic        vsync,       // for suppressing the burst
    output var logic        burst,
    output var logic        mld,
    output var logic        sclk,
    input  var logic        mdat,        // THE PIN
    output var logic [7:0]  opts,
    output var logic        opts_valid
);

    // The burst gate is EVERY Denise's and lives in denise8362.sv, so
    // this wrapper passes `vsync` down and takes `burst` back up rather
    // than instantiating a second one. The option straps are this
    // board's and this chip's alone.
    denise_opts u_opts (
        .clk        (clk),
        .rst        (rst),
        .mld        (mld),
        .sclk       (sclk),
        .mdat       (mdat),
        .opts       (opts),
        .opts_valid (opts_valid)
    );

    denise8362 #(.ECS(1), .AGA(1)) u_denise (
        .clk(clk),
        .rst(rst),
        .addr(addr),
        .we(we),
        .din(din),
        .din_hi(din_hi),
        .wide(wide),
        .dout(dout),
        .dout_oe(dout_oe),
        .pix_en(pix_en), .fast_en(fast_en),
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
