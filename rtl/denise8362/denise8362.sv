// denise8362.sv - Denise: the display encoder.
//
// A pixel pipeline with five blocks in it. Bitplane data and sprite data
// come in from Agnus, a colour comes out.
//
//   denise_bitplanes   six shifters, BPLCON1 scroll, playfield assembly
//   denise_sprites     eight sprites, arming, attach
//   denise_priority    who is in front: BPLCON2
//   denise_collision   CLXCON/CLXDAT
//   denise_colortable  32 colour registers, HAM, EHB
//   denise_mouse       JOY0DAT/JOY1DAT quadrature counters
//
// The pipeline is: planes and sprites -> priority -> a 6-bit colour
// index -> the colour table -> 12-bit RGB. Collision watches the same
// planes and sprites but sits to one side of the path.
//
// EHB AND HAM ARE MUTUALLY EXCLUSIVE AND BOTH NEED SIX PLANES. EHB is
// "six bitplanes, not HAM, not dual playfield"; HAM is HOMOD with six
// planes. Deriving those conditions here rather than in the colour
// table keeps the mode decoding in one place, which is where BPLCON0
// is read.
//
// NOT HERE: the beam counters, the display window, and every DMA
// pointer. Agnus owns all of those. Denise is told when a pixel is due
// (`pix_en`), where the beam is (`hpos`, for the sprite comparison) and
// when a line starts (`line_start`, which resets HAM's hold register).
//
// NO PIN WRAPPER YET: Denise's interface is the RGA bus plus a shared
// 16-bit data bus and the analogue RGB outputs, so it needs Agnus's
// side settled first.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise8362 (
    input  var logic        clk,
    input  var logic        rst,

    // ---- chipset register bus (RGA bits 8..1 from Agnus) ----
    input  var logic [8:1]  addr,
    input  var logic        we,
    input  var logic [15:0] din,
    output var logic [15:0] dout,

    // ---- timing, from Agnus ----
    input  var logic        pix_en,      // one pulse per pixel
    input  var logic [8:0]  hpos,        // the beam's horizontal position
    input  var logic        line_start,  // start of a scanline

    // ---- controller ports ----
    input  var logic [3:0]  quad_a,
    input  var logic [3:0]  quad_b,

    // ---- video out ----
    output var logic [11:0] rgb,         // 4 bits each of R, G, B

    // ---- what the rest of the machine needs to know ----
    output var logic [15:0] bplcon0_out,
    output var logic        hires
);

    logic [5:0]  planes;
    logic [2:0]  pf1, pf2;
    logic [3:0]  bpu;
    logic        homod, dblpf;
    logic [15:0] sprdat;
    logic [3:0]  attach;
    logic [7:0]  spr_active;
    logic [5:0]  index;
    logic [15:0] dout_collision, dout_mouse;

    denise_bitplanes u_bpl (
        .clk(clk), .rst(rst),
        .addr(addr), .we(we), .din(din),
        .pix_en(pix_en),
        .planes(planes), .pf1(pf1), .pf2(pf2),
        .bpu(bpu), .hires(hires), .homod(homod), .dblpf(dblpf),
        .bplcon0_out(bplcon0_out)
    );

    denise_sprites u_spr (
        .clk(clk), .rst(rst),
        .addr(addr), .we(we), .din(din),
        .pix_en(pix_en), .hpos(hpos),
        .sprdat(sprdat), .attach(attach), .active(spr_active)
    );

    denise_priority u_pri (
        .clk(clk), .rst(rst),
        .addr(addr), .we(we), .din(din),
        .planes(planes), .pf1(pf1), .pf2(pf2), .dblpf(dblpf),
        .sprdat(sprdat), .attach(attach),
        .index(index)
    );

    denise_collision u_clx (
        .clk(clk), .rst(rst),
        .addr(addr), .we(we), .din(din), .dout(dout_collision),
        .pix_en(pix_en), .planes(planes), .spr_active(spr_active),
        .dblpf(dblpf)
    );

    // ---- the mode decode -------------------------------------------------
    //
    // Both of these need six bitplanes. HAM additionally needs HOMOD;
    // EHB is what six planes mean when HAM and dual playfield are both
    // off, which is why it has no enable bit of its own.
    wire six_planes = (bpu == 4'd6);
    wire ham_mode   = six_planes & homod;
    wire ehb_mode   = six_planes & ~homod & ~dblpf;

    denise_colortable u_col (
        .clk(clk), .rst(rst),
        .addr(addr), .we(we), .din(din),
        .pix_en(pix_en), .index(index),
        .ham(ham_mode), .ehb(ehb_mode), .line_start(line_start),
        .rgb(rgb)
    );

    denise_mouse u_mouse (
        .clk(clk), .rst(rst),
        .addr(addr), .we(we), .din(din), .dout(dout_mouse),
        .quad_a(quad_a), .quad_b(quad_b)
    );

    // Only collision and the mouse counters are readable on OCS Denise;
    // everything else is write-only. They answer disjoint addresses, so
    // the OR is a mux -- tb_denise8362 checks that rather than assuming.
    assign dout = dout_collision | dout_mouse;

endmodule

`default_nettype wire
