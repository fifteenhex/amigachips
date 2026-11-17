// denise8362_pins.sv - Denise's pads: the chip bus, the twelve video
// pins, and the two controller-port inputs.
//
// Read doc/pads.md first. Pin NUMBERS are absent: no document on this
// machine gives Denise's pinout.
//
// Package: 48-pin DIP (8362 in an A500/A2000). Pin numbering: ABSENT.
//
// DRIVE TYPES.
//
//   D[15:0]   tri-state. Denise answers THREE addresses -- JOY0DAT,
//             JOY1DAT and CLXDAT -- out of the whole chip register
//             space, and everything else at those addresses belongs to
//             Agnus or Paula. CLXDAT reads zero whenever nothing has
//             collided, and the mouse counters read zero after reset,
//             so the value cannot say whether this chip is answering:
//             that is what the core's `dout_oe` is for, and the
//             testbench sweeps all 256 addresses against it.
//
//             There is no DENISEID on an 8362 -- $07C is not decoded,
//             the bus is not driven, and software reads whatever was
//             last on it. That is the detection Super Denise relies
//             on, and it only works if this part really does leave the
//             bus alone. See doc/denise_super.md#the-identification.
//
//   R[3:0], G[3:0], B[3:0]  push-pull. Four bits each, digital, into
//             the video DAC on the board -- Denise does not generate
//             analogue video and neither does this. 4096 colours is
//             what those twelve pins are.
//
//   the mouse/joystick quadrature inputs: inputs. The counters are in
//             this chip (JOY0DAT, JOY1DAT) and the ports' other pins
//             are Paula's and the CIAs' -- which is why a mouse needs
//             three chips to work and why the horizontal and vertical
//             halves of one can fail separately.
//
// WHAT THIS LAYER CANNOT SUPPLY. The pixel clock and the beam position
// come in from Agnus on dedicated pins, and which pins -- and whether
// `window` is really a pin or is derived inside Denise from the display
// window registers -- is in the pinout document. They are carried
// through here as the core's own interface rather than guessed at.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise8362_pins (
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

    // ---- the controller ports ----
    input  var  logic [3:0]  quad_a,
    input  var  logic [3:0]  quad_b,

    // ---- the video pins, push-pull ----
    output wire logic [3:0]  r,
    output wire logic [3:0]  g,
    output wire logic [3:0]  b,

    // ---- what the rest of the machine is told ----
    output wire logic [15:0] bplcon0_out,
    output wire logic        hires
);

    logic [15:0] dout;
    logic        dout_oe;
    logic [11:0] rgb;

    denise8362 #(.ECS(0), .AGA(0)) u_denise (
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
        .quad_a      (quad_a),
        .quad_b      (quad_b),
        .rgb         (rgb),
        .bplcon0_out (bplcon0_out),
        .hires       (hires),
        // An 8362 has no super-hires, no programmable blanking, no
        // 24-bit colour, no sprite resolution and no /ZD pin: the
        // parameters tie all five off, and they have no pads here
        // because the part has no pins for them.
        .shres       (),
        .blank       (),
        .rgb24       (),
        .spres       (),
        .zd          (),
        .ext_blank   (1'b0)
    );

    assign d = (dout_oe & ~we) ? dout : 16'bz;

    // The twelve video pins are the twelve bits, in the order the DAC
    // on the board expects them.
    assign r = rgb[11:8];
    assign g = rgb[7:4];
    assign b = rgb[3:0];

endmodule

`default_nettype wire
