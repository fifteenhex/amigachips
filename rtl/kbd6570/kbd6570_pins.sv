// kbd6570_pins.sv - the keyboard MCU's two pads, which are the whole
// electrical story of the Amiga keyboard.
//
// Read doc/pads.md first. Pin NUMBERS are absent for the keyboard's own
// package; what IS known is the connector, and that is the part a
// replacement needs:
//
//   KCLK, KDAT, +5V, GND -- and /RESET on the A1000 and A2000, which is
//   the keyboard's own line to the machine's reset circuit.
//
// Package: 6500/1 or 6570-036 in a 40-pin DIP inside the keyboard. Pin
// numbering: ABSENT.
//
// DRIVE TYPES, and this is the one pad layer where getting them right
// is most of the design:
//
//   KCLK      open drain. The keyboard clocks each bit out by pulling
//             this low and letting it go; the line is pulled up on the
//             computer's side. A keyboard that drove it high would
//             fight that pull-up resistor -- survivable -- and, on an
//             A1000, fight the second keyboard nobody remembers is
//             possible.
//
//   KDAT      open drain, BIDIRECTIONAL, and it is the direction that
//             makes this interesting. The keyboard drives the data
//             bits; then the COMPUTER pulls the same line low for at
//             least 75 us to acknowledge the code. So the keyboard has
//             to stop driving and start listening on the same wire,
//             which is why the core has a `kdat_pull` output and a
//             `kdat_in` input rather than a value and an enable: there
//             is no moment at which both ends agree who is driving,
//             and the only safe implementation is that neither ever
//             drives high.
//
// The handshake is what the core counts 143 ms for, and the line is
// what it watches. A pad layer that read back its own drive instead of
// the pin would see a handshake it generated itself, and the keyboard
// would believe every keystroke was acknowledged -- including the ones
// sent while the computer was still booting, which are exactly the ones
// the resend exists for.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module kbd6570_pins #(
    parameter int CLK_LOW_US    = 20,
    parameter int CLK_HIGH_US   = 20,
    parameter int HANDSHAKE_US  = 143000,
    parameter int RESET_HOLD_US = 500000
) (
    input  var  logic        clk,
    input  var  logic        rst,
    input  var  logic        tick_us,

    // ---- the key matrix scanner's side ----
    input  var  logic        key_valid,
    input  var  logic [6:0]  key_code,
    input  var  logic        key_up,
    output wire logic        key_ack,
    input  var  logic        reset_combo,

    // ---- the connector ----
    output wire logic        kclk,        // open drain
    inout  tri   logic       kdat,        // open drain, both ways

    output wire logic        code_lost
);

    logic kclk_pull, kdat_pull;

    kbd6570 #(
        .CLK_LOW_US    (CLK_LOW_US),
        .CLK_HIGH_US   (CLK_HIGH_US),
        .HANDSHAKE_US  (HANDSHAKE_US),
        .RESET_HOLD_US (RESET_HOLD_US)
    ) u_kbd (
        .clk         (clk),
        .rst         (rst),
        .tick_us     (tick_us),
        .key_valid   (key_valid),
        .key_code    (key_code),
        .key_up      (key_up),
        .key_ack     (key_ack),
        .reset_combo (reset_combo),
        .kclk_pull   (kclk_pull),
        .kdat_pull   (kdat_pull),
        // THE PIN, not the drive. See the note above.
        .kdat_in     (kdat),
        .code_lost   (code_lost)
    );

    // Pull low or let go; never drive high. See doc/pads.md.
    assign kclk = kclk_pull ? 1'b0 : 1'bz;
    assign kdat = kdat_pull ? 1'b0 : 1'bz;

endmodule

`default_nettype wire
