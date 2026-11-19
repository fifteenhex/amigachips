// fatgary_pins.sv - Fat Gary's pads: the register bus, and the two
// wired-OR lines that terminate a 68030 cycle.
//
// Read doc/pads.md first.
//
// PIN TABLE (PLCC-84). Source: the Amiga 3000 Rev 9 schematic, sheet 3
// (U110, "GARY"), read off the symbol with tools/sym_pins.py: 84 of 84
// pins, each exactly once.
//
//     1 GND1          2 A31           3 A30
//     4 A29           5 A28           6 A27
//     7 A26           8 INTENA        9 A25
//    10 A24          11 A23          12 A22
//    13 A21          14 A20          15 A19
//    16 A18          17 GND2         18 A17
//    19 A16          20 A1           21 A0
//    22 FC2          23 FC1          24 FC0
//    25 AS           26 R_W          27 SIZE0
//    28 SIZE1        29 DSACK0       30 DSACK1
//    31 A13          32 A14          33 OVL
//    34 GND3         35 A15          36 RESET
//    37 ROMJP0       38 ROMJP1       39 AVEC
//    40 BERR         41 CIIN         42 VCC1
//    43 CPUCLK       44 KBCLK        45 SCSI
//    46 CIA1         47 CIA0         48 FPU
//    49 RAMSLOT      50 RTCWR        51 GND4
//    52 RTCRD        53 ROM          54 OECD
//    55 LATCHCD      56 POWERUP      57 A12
//    58 UDS          59 LDS          60 DBR
//    61 BLIS         62 REGEN        63 RAMEN
//    64 ECLK         65 CCK          66 CDAC
//    67 7M           68 28M          69 TEST
//    70 CLK90        71 D0           72 LATCH_ADR
//    73 STERM        74 DS           75 CCKQ
//    76 LLDS         77 LMDS         78 UMDS
//    79 UUDS         80 CLKOUT       81 XCLKEN
//    82 XCLK         83 BIGZ         84 VCC2
//
// THE SYMBOL HAS TWO NUMBER COLUMNS on its left side and the extraction
// refused to guess between them: the A31 row carries `31` outside and
// `2` inside. Rendering the drawing settled it -- the INNER number is
// the pin and the outer one is the BUS BIT INDEX, drawn against the
// address bus line, which is why A31's outer number is 31 and A15's is
// 15. Every pin in the table above was then checked against the
// rendered symbol by eye: A25 = 9, A15 = 35, A14 = 32, A13 = 31,
// TEST = 69, the four grounds at 1, 17, 34, 51 and the two supplies at
// 42 and 84.
//
// WHAT THE TABLE CONFIRMS:
//
//   * **/RAMSLOT (49) and /FPU (48) are real pins**, which is this
//     core's `ramslot_n` and `fpucs_n` -- added from the A4000/A3000
//     Hardware Developer Notes and now confirmed by the board.
//   * the select set: /SCSI (45), /CIA0 (47), /CIA1 (46), /ROM (53),
//     /RTCRD (52), /RTCWR (50), /REGEN (62), /RAMEN (63), /BIGZ (83).
//   * /DSACK0 and /DSACK1 (29, 30), /BERR (40), /STERM (73), /AVEC
//     (39), /DS (74), /AS (25), SIZE0/1 (27, 28), FC0-2 (24, 23, 22),
//     R/W (26) -- the 68030 interface this core models.
//   * OVL (33) and RESET (36), as modelled.
//
// AND WHAT IT ADDS, each a RECORDED GAP:
//
//   * ~~**ONE DATA PIN.**~~ D0 is pin 71 and there is no D1-D7, and the
//     symbol's bus-index column against that pin reads **31** -- so
//     the chip's D0 is the CPU bus's D31, which is bit 7 of the
//     upper-upper byte and the same bit an A500's Gary uses. The
//     wrapper now has a single `d31` pin carrying it.
//   * ~~**the four byte strobes**~~ LLDS, LMDS, UMDS, UUDS (76-79):
//     **implemented**, from SIZ and A1/A0 as the 68030 requires, gated
//     on the data phase. Push-pull, one driver each.
//   * **the clocks.** CPUCLK (43), CLKOUT (80), CLK90 (70), XCLK (82),
//     XCLKEN (81), 28M (68), 7M (67), CCK (65), CCKQ (75), CDAC (66),
//     ECLK (64). Fat Gary distributes the machine's clocks and this
//     core generates none -- the same substitution every chip here
//     makes, and a large one for a replacement.
//   * KBCLK (44), the keyboard clock; LATCH_ADR (72), the address
//     latch strobe; OECD (54) and LATCHCD (55), the chip-bus buffer
//     controls; POWERUP (56); ROMJP0/1 (37, 38), the ROM jumpers;
//     INTENA (8); BLIS (61) and DBR (60), Agnus's pair.
//
// Package: PLCC-84 by the symbol's pin count, not the 160-pin PQFP
// this file previously guessed from photographs.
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
//   the clocks  push-pull, all of them: 7M (67), CCK (65), CCKQ (75),
//             CDAC (66) and E (64). A clock with two drivers is not a
//             clock. CPUCLK (43), CLKOUT (80), CLK90 (70) and 28M (68)
//             are the same family and are not brought out here --
//             `clk` IS the crystal in this core, so re-emitting it
//             would be a wire with a new name.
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
    // ---- THE ONE DATA PIN ----
    //
    // D0 is pin 71 and there is no D1-D7: Fat Gary's registers are
    // single bits. And the A3000 Rev 9 schematic says WHICH bus bit it
    // is -- the symbol's bus-index column against that pin reads 31,
    // so the chip's D0 is the CPU bus's **D31**.
    //
    // Which is bit 7 of the upper-upper byte, and that is the same
    // convention an A500's Gary uses: its registers are read and
    // written in bit 7 of a byte. The core keeps its 8-bit port, bit 7
    // carrying the register, and this layer puts that bit where the
    // package puts it. A replacement that drove a whole byte would
    // fight seven other drivers on the bus.
    inout  tri   logic       d31,

    // ---- the cycle's size and data phase, and the four byte strobes ----
    //
    // Push-pull, one driver each: a strobe with two drivers is not a
    // strobe. {UUDS, UMDS, LMDS, LLDS}, pins 79 down to 76, and UUDS
    // is the byte at the LOWEST address because a 68k is big endian.
    input  var  logic [1:0]  siz,
    input  var  logic        ds_n,
    output wire logic [3:0]  byte_ds_n,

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

    // ---- the clocks this chip distributes ----
    //
    // Pins 43, 80, 70, 68, 67, 65, 75, 66 and 64. All push-pull: a
    // clock with two drivers is not a clock.
    output wire logic        c7m,        // 7M, pin 67
    output wire logic        cck,        // pin 65
    output wire logic        cckq,       // pin 75
    output wire logic        cdac,       // pin 66
    output wire logic        eclk,       // pin 64
    input  var  logic        xclken_n,   // pin 81
    output wire logic        xclk_sel,

    output wire logic        coldstart
);

    logic [7:0] dout;
    logic       dout_oe;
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
        // The register bit, in the position the core uses.
        .din        ({d31, 7'b0000000}),
        .dout       (dout),
        .dout_oe    (dout_oe),
        .siz        (siz),
        .ds_n       (ds_n),
        .byte_ds_n  (byte_ds_n),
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
        .c7m        (c7m),
        .cck        (cck),
        .cckq       (cckq),
        .cdac       (cdac),
        .eclk       (eclk),
        .xclken_n   (xclken_n),
        .xclk_sel   (xclk_sel),
        .coldstart  (coldstart)
    );

    // THE CORE SAYS WHEN IT IS ANSWERING, and the pin needs it: the
    // $DE page this chip selects is not this chip's alone -- RAMSEY's
    // control and version registers are in it, at $DE0003 and $DE0043 --
    // so a read qualified only by `gary_n` would drive the bus for
    // somebody else's register. (It did, until a host asked which chip
    // answers $DE0002.) /BGACK is still ours to check here: during DMA
    // the address belongs to another master.
    wire reading = dout_oe & bgack_n;

    // One pin, carrying bit 7 of the core's register byte.
    assign d31 = reading ? dout[7] : 1'bz;

    // Pull low or let go; never drive high. See doc/pads.md.
    assign dsack_n[1] = dsack_core_n[1] ? 1'bz : 1'b0;
    assign dsack_n[0] = dsack_core_n[0] ? 1'bz : 1'b0;
    assign berr_n     = berr_core_n     ? 1'bz : 1'b0;

endmodule

`default_nettype wire
