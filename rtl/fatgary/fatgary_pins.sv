// fatgary_pins.sv - Fat Gary's pads: the register bus, and the two
// wired-OR lines that terminate a 68030 cycle.
//
// Read doc/pads.md first. Pin NUMBERS are absent: Fat Gary's pinout is
// not in any document on this machine.
//
// Package: 160-pin PQFP (from photographs of A3000 and A4000 boards).
// Pin numbering: ABSENT.
//
// DRIVE TYPES.
//
//   D[7:0]    tri-state. Fat Gary's own registers are byte-wide and
//             live in $00DExxxx alongside Ramsey's; the bus is driven
//             during a read of one of them and at no other time.
//
//   /DSACK1,  open drain, and this one is DOCUMENTED by the CPU rather
//   /DSACK0   than by the chip: the MC68030 User's Manual has both as
//             wired-OR inputs, because every decoder in the machine
//             answers its own cycles on the same two lines. doc/
//             fatgary.md records the consequence -- this chip cannot
//             see anyone else's answer, so it must not answer for
//             anybody else.
//
//   /BERR     open drain. Driven by Fat Gary's bus timeout, by Zorro
//             cards that detect a fault, and by the 68030 itself during
//             a double bus fault. Three drivers, one line.
//
//   /RAMSLOT  push-pull, and the one select here that is NOT gated on
//             /AS: the Developer Notes call it "valid at address time",
//             because a local bus card uses it to start its own decode
//             before the cycle is qualified. A pad layer that gated it
//             would cost the card the time the signal exists to save.
//
//   the selects, push-pull. Each goes to one device. They are already
//             released by the core while /BGACK is low -- somebody else
//             owns the bus then and their decode is not ours -- which
//             is a core behaviour and has a check of its own.
//
//   COLDSTART push-pull. A flag read by software, not a bus line.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module fatgary_pins #(
    parameter logic [31:24] MB_RAM_BASE = 8'h07,
    parameter logic [31:24] MB_RAM_TOP  = 8'h07,
    parameter logic [31:24] ZORRO3_BASE = 8'h10,
    parameter int           TIMEOUT     = 64
) (
    input  var  logic        clk,
    input  var  logic        rst,

    // ---- the 68030's bus ----
    input  var  logic [31:0] a,
    input  var  logic        as_n,
    input  var  logic        rw,
    input  var  logic        bgack_n,
    input  var  logic [2:0]  fc,

    // ---- the register port ----
    inout  tri   logic [7:0] d,          // tri-state

    input  var  logic        ovl,

    // ---- selects, one driver each ----
    output wire logic        chipram_n,
    output wire logic        slowram_n,
    output wire logic        mbram_n,
    output wire logic        rom_n,
    output wire logic        extrom_n,
    output wire logic        rga_n,
    output wire logic        ciaa_n,
    output wire logic        ciab_n,
    output wire logic        rtc_n,
    output wire logic        scsi_n,
    output wire logic        gary_n,
    output wire logic        zorro2_n,
    output wire logic        zorro3_n,
    output wire logic        autoconf_n,
    output wire logic        ramslot_n,  // the local bus slot's window
    output wire logic        fpucs_n,    // coprocessor 1

    // ---- cycle termination, shared with every other responder ----
    output wire logic [1:0]  dsack_n,    // open drain
    output wire logic        berr_n,     // open drain

    output wire logic        coldstart
);

    logic [7:0] dout;
    logic [1:0] dsack_core_n;
    logic       berr_core_n;

    fatgary #(
        .MB_RAM_BASE (MB_RAM_BASE),
        .MB_RAM_TOP  (MB_RAM_TOP),
        .ZORRO3_BASE (ZORRO3_BASE),
        .TIMEOUT     (TIMEOUT)
    ) u_fatgary (
        .clk        (clk),
        .rst        (rst),
        .a          (a),
        .as_n       (as_n),
        .rw         (rw),
        .bgack_n    (bgack_n),
        .din        (d),
        .dout       (dout),
        .ovl        (ovl),
        .chipram_n  (chipram_n),
        .slowram_n  (slowram_n),
        .mbram_n    (mbram_n),
        .rom_n      (rom_n),
        .extrom_n   (extrom_n),
        .rga_n      (rga_n),
        .ciaa_n     (ciaa_n),
        .ciab_n     (ciab_n),
        .rtc_n      (rtc_n),
        .scsi_n     (scsi_n),
        .gary_n     (gary_n),
        .zorro2_n   (zorro2_n),
        .zorro3_n   (zorro3_n),
        .autoconf_n (autoconf_n),
        .ramslot_n  (ramslot_n),
        .fpucs_n    (fpucs_n),
        .fc         (fc),
        .dsack_n    (dsack_core_n),
        .berr_n     (berr_core_n),
        .coldstart  (coldstart)
    );

    // The core has no output enable for its register port: it is the
    // only byte-wide register file behind the `gary_n` select, and the
    // read is qualified here, where the pin is. A cycle that is not a
    // read of this chip leaves the bus alone.
    wire reading = ~as_n & rw & ~gary_n & bgack_n;

    assign d = reading ? dout : 8'bz;

    // Pull low or let go; never drive high. See doc/pads.md.
    assign dsack_n[1] = dsack_core_n[1] ? 1'bz : 1'b0;
    assign dsack_n[0] = dsack_core_n[0] ? 1'bz : 1'b0;
    assign berr_n     = berr_core_n     ? 1'bz : 1'b0;

endmodule

`default_nettype wire
