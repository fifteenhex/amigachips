// kbd6570_pins.sv - the keyboard MCU's two pads, which are the whole
// electrical story of the Amiga keyboard.
//
// Read doc/pads.md first.
//
// PIN TABLE (DIP-40). Source: the *6500/1 One-Chip Microcomputer*
// datasheet, Commodore Semiconductor Group, October 1986, signal
// description table. The 6570-036 is the same die with different
// mask-programmed firmware, so the package is the same; a copy of the
// datasheet is in
// /workspace/files/amigachips-refs/datasheets/mos_6500-1.pdf.
//
//    1 VRR        separate power pin for the RAM
//    2 PD7         3 PD6         4 PD5         5 PD4
//    6 PD3         7 PD2         8 PD1         9 PD0
//   10 XTLI       crystal, clock or RC input
//   11 XTLO       crystal or RC output
//   12 VSS        ground
//   13 PC7        14 PC6        15 PC5        16 PC4
//   17 PC3        18 PC2        19 PC1        20 PC0
//   21 CNTR       the counter's input/output line
//   22 PB7        23 PB6        24 PB5        25 PB4
//   26 PB3        27 PB2        28 PB1        29 PB0
//   30 VCC        +5V
//   31 PA7        32 PA6        33 PA5        34 PA4
//   35 PA3        36 PA2        37 PA1        38 PA0
//   39 RES*       reset; +10V here enables the test mode
//   40 NMI*       non-maskable interrupt, negative edge
//
// THE PORTS ARE THE KEY MATRIX AND THE TWO WIRES, and WHICH port bits
// carry KCLK and KDAT is NOT in this datasheet: it is in the mask ROM
// and in the keyboard's own wiring, and no computer schematic shows
// either -- the MCU is inside the keyboard assembly. So the package is
// known and the assignment is not, which is the opposite way round
// from every other chip here.
//
// What a replacement needs is the CONNECTOR, and that is known:
//
//   KCLK, KDAT, +5V, GND -- and /RESET on the A1000 and A2000, which is
//   the keyboard's own line to the machine's reset circuit.
//
// Two more things the datasheet settles, both of which this core
// assumes: PA0 and PA1 are **edge-sensitive with maskable interrupts**,
// which is how a matrix scanner notices a key without polling; and
// every port line has "an active transistor to VSS and a passive
// pull-up to +5V" -- open drain, by construction, which is why the two
// wires below can be open drain without anything else being arranged.
//
// Package: 40-pin DIP.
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
