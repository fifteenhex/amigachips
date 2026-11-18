// denise_super_pins.sv - Super Denise's pads: an 8362's, plus /ZD.
//
// Read doc/pads.md first.
//
// PIN TABLE: the 8362's, in rtl/denise8362/denise8362_pins.sv -- the
// 8373 is PIN-COMPATIBLE with it in both packages, which is why it is a
// drop-in upgrade on an A500, and the Hardware Reference Manual's
// Appendix J gives the 8362's table. **Pin 34 is the one difference**:
// not connected on an 8362, CDAC on an ECS part. ZD* is pin 33 on both,
// which the appendix calls "background indicator" -- and Lisa has it
// too, at 28 (see rtl/denise8362/denise_lisa_pins.sv).
//
// Package: 48-pin DIP or 52-pin PLCC, pin-compatible with the 8362.
//
// WHAT IS ADDED over rtl/denise8362/denise8362_pins.sv:
//
//   /ZD       the zero-detect pin, and what it carries depends on two
//             BPLCON3 bits -- the zero detect itself, a pixel clock
//             (ZDCLKEN) or the programmable blanking (EXTBLKEN). See
//             doc/denise_super.md#zd-and-the-three-genlock-bits, which
//             also says which parts of that are inferred.
//
//             DRIVE TYPE: push-pull here, and that is a GUESS. A keying
//             pin shared with a genlock card would usually be open
//             drain, and nothing on hand says. It is called out in the
//             doc's open questions rather than quietly chosen, because
//             it is the one drive type in this project that a board
//             could prove wrong.
//
//   EXTBLANK  an input: an external source's blanking, which reaches
//             the blank output only with EXTBLKEN set. On a machine
//             with no genlock card this pin is tied inactive and the
//             bit does nothing, which is why it is safe for software to
//             set.
//
//   the identification at $07C, which IS driven here and is not driven
//             by an 8362 -- the difference software detects ECS by.
//
// BLANK is brought out separately from /ZD because the two are not the
// same signal: BRDRBLNK blanks the border and EXTBLKEN puts the
// blanking on /ZD, and a design can want one without the other. On the
// real part the blanking reaches the board through the video path; what
// pin it is on is in the document that is not here.
//
// SHRES and SPRES are reported, not pins: the pixel rate is the clock
// generator's business and a chip cannot decide the rate it is given.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_super_pins (
    input  var  logic        clk,
    input  var  logic        rst,

    // ---- the chip bus ----
    input  var  logic [8:1]  addr,
    input  var  logic        we,
    inout  tri   logic [15:0] d,          // tri-state

    // ---- timing, from Agnus ----
    input  var  logic        pix_en,
    input  var  logic [8:0]  hpos,
    input  var  logic        line_start,
    input  var  logic        window,
    // For the colour burst gate: Agnus generates vertical sync and this
    // chip is given it, as it is given the beam position.
    input  var  logic        vsync,

    // ---- the controller ports ----
    input  var  logic [3:0]  quad_a,
    input  var  logic [3:0]  quad_b,

    // ---- the video pins, push-pull ----
    output wire logic [3:0]  r,
    output wire logic [3:0]  g,
    output wire logic [3:0]  b,
    output wire logic        blank,

    // ---- genlock ----
    output wire logic        zd,          // push-pull; see above
    input  var  logic        ext_blank,

    // ---- what the rest of the machine is told ----
    output wire logic [15:0] bplcon0_out,
    output wire logic        hires,
    output wire logic        shres,

    // BURST* (18), push-pull: the colour burst gate, as on the 8362.
    output wire logic        burst_n
);

    logic [15:0] dout;
    logic        dout_oe;
    logic [11:0] rgb;
    logic        burst;

    // ACTIVE LOW on the pin, active high in the core.
    assign burst_n = ~burst;

    denise_super u_super (
        .clk         (clk),
        .rst         (rst),
        .addr        (addr),
        .we          (we),
        .din         (d),
        .dout        (dout),
        .dout_oe     (dout_oe),
        .pix_en      (pix_en),
        .hpos        (hpos),
        .line_start  (line_start),
        .window      (window),
        .vsync       (vsync),
        .burst       (burst),
        .quad_a      (quad_a),
        .quad_b      (quad_b),
        .rgb         (rgb),
        .bplcon0_out (bplcon0_out),
        .hires       (hires),
        .shres       (shres),
        .blank       (blank),
        // 24-bit colour and the sprite resolution are AGA's; an 8373
        // has neither.
        .rgb24       (),
        .spres       (),
        .zd          (zd),
        .ext_blank   (ext_blank)
    );

    assign d = (dout_oe & ~we) ? dout : 16'bz;

    assign r = rgb[11:8];
    assign g = rgb[7:4];
    assign b = rgb[3:0];

endmodule

`default_nettype wire
