// gayle_pins.sv - Gayle's pads: the chip bus, /DTACK, /INT2, and the
// IDE strobes.
//
// Read doc/pads.md first.
//
// PIN TABLE (84 pins). Source: the Amiga 1200 Rev 2 schematic, U5
// ("AA_GAYLE", part 4145f023a), read off three fragments of the symbol
// -- sheets 3, 9 and 12 -- with tools/sym_pins.py and merged with
// tools/sym_merge.py: 78 of 84, no conflicts. Fetched with Daniel's
// permission; the schematic is in
// /workspace/files/amigachips-refs/schematics/A1200_R2.pdf.
//
//     1 PE12           2 PE5            4 NOISE
//     5 CC_RESET       6 _CC_ENA        7 _REG
//     8 _WE            9 _OE           10 E
//    11 _FLASH        12 _IDE_IRQ      13 _IDE_CS(1)
//    14 _ID_CS(2)     15 _SPARE_CS     16 _NET_CS
//    17 _RTC_CS       18 _IOWR         19 _IORD
//    21 _ROMEN        22 C14M          23 CCK
//    25 XRDY          26 _OVR          27 CC_A0
//    28 _OEB          29 _DBR          30 _BLS
//    31 _REGEN        32 _RAMEN        33 _AS
//    34 _DS           35 _DSACK1       36 R_W
//    37 _DSACK0       38 _BG           39 _HLT
//    40 _RST          41 A12           42 A13
//    43 A14           44 A15           46 A16
//    47 A17           48 A18           49 A19
//    50 A20           51 A21           52 A22
//    53 A23           54 D15           55 D14
//    56 D13           57 D12           58 D11
//    59 D10           60 D9            61 D8
//    63 _KBRESET      64 _SENSE        65 _FPU_CS
//    67 _MTRON        68 _WIDE         69 FC1
//    70 FC0           71 _MTR          72 _SEL
//    73 _ODD_CIA      74 _EVEN_CIA     75 _CC_CD(1)
//    76 _CC_CD(2)     77 _CC_BVD(1)    78 _CC_BVD(2)
//    79 _CC_WP        80 _CC_BUSY      81 _WAIT
//    82 _BEER         83 _INT6         84 _INT2
//
// SIX PINS ARE NOT ACCOUNTED FOR -- 3, 20, 24, 45, 62 and 66 -- and
// they are not on the three fragments found. Supplies, most likely,
// given where they fall; left out rather than assumed.
//
// WHAT THE TABLE SETTLES:
//
//   * **the IDE interface**: _IDE_CS(1) at 13 and _ID_CS(2) at 14 (the
//     second is the draughtsman's typo), _IDE_IRQ at 12, _IOWR and
//     _IORD at 18 and 19. So this core's `ide_cs1_n`, `ide_cs2_n` and
//     `ide_intrq` are real pins, and the IO strobes are Gayle's too --
//     which this core does not generate. RECORDED GAP.
//
//   * **the PCMCIA slot is most of the chip**: CC_RESET, _CC_ENA,
//     _REG, CC_A0, _CC_CD(1), _CC_CD(2), _CC_BVD(1), _CC_BVD(2),
//     _CC_WP, _CC_BUSY, PE12, PE5. This core decodes the two windows
//     and reports a card's presence; the card-detect pair, the
//     write-protect, the battery-voltage pair and the busy line are
//     all RECORDED GAPS.
//
//   * **/DSACK0 and /DSACK1 (37, 35), not /DTACK.** The A1200's
//     68EC020 takes a port size, and Gayle answers with it -- where
//     this core emits `dtack_pull`, which is the 68000's protocol.
//     A RECORDED GAP and a real one for a replacement.
//
//   * the selects this core has: _ROMEN (21), _RAMEN (32), _REGEN
//     (31), plus _ODD_CIA (73) and _EVEN_CIA (74) where this core
//     emits `vpa_n` for the CIAs. And _FPU_CS (65), _RTC_CS (17),
//     _NET_CS (16), _SPARE_CS (15), _FLASH (11), which it does not.
//
//   * the floppy signals _MTR (71), _SEL (72) and _MTRON (67), which
//     are Gary's job on an A500 and Gayle's here.
//
//   * E (10), C14M (22) and CCK (23) come in; _DBR (29) and _BLS (30)
//     are Alice's pair; XRDY (25) and _OVR (26) are the expansion
//     signals Gary also has; _INT2 (84) and _INT6 (83) go to Paula.
//
//   * the data bus is **D8-D15** (54-61): the top byte, where this
//     core has a 16-bit port.
//
// Package: 84 pins by the symbol's numbering, not the 144-pin PQFP
// this file guessed from photographs.
//
// Gayle is Gary's job plus IDE, PCMCIA and ROM mapping, so its pad
// layer is Gary's with a data bus added -- and the data bus is the
// difference that matters, because Gary has none and therefore has no
// way to get the hardest part wrong.
//
// DRIVE TYPES.
//
//   D[15:0]   tri-state, WORD-wide. Gayle's own registers ($DExxxx:
//             the ID register, the IDE interrupt and status) are
//             byte-wide at odd addresses, and the core answers on the
//             whole bus with the byte duplicated or placed per the
//             strobes. Driven only while answering a read of one of
//             them, which is `dout_oe`.
//
//   /DSACK0,  open drain, the A1200's: the 68EC020 takes a port size
//   /DSACK1   at the end of every cycle, and these are pins 37 and 35
//             on the A1200 Rev 2 schematic's U5. An A600's Gayle
//             terminates with /DTACK instead, which is what `CPU32`
//             selects; whichever is not in use is left released, so a
//             build cannot drive both.
//
//   /DTACK    open drain. Shared with Gary's job on this machine --
//             which is to say with Gayle's own other answers -- and
//             with every expansion that answers its own cycles,
//             including a PCMCIA card. A trapdoor RAM card on an A600
//             drives it too.
//
//   /INT2     open drain, and this is the one with two drivers that are
//             both inside the machine: CIA-A's /INT2 and the IDE
//             drive's interrupt arrive on the same line into Paula.
//             Driving it high holds off the CIA's interrupts, which
//             presents as a keyboard that stops working the moment the
//             hard disk is touched.
//
//   the selects and the IDE strobes, push-pull. /IDECS1, /IDECS2 and
//             the three ATA register bits go to the drive's connector
//             and nowhere else. IDE_SLOW reports the 8-bit speed
//             region, for the board to stretch the cycle with.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module gayle_pins #(
    parameter int CPU32 = 1
) (
    input  var  logic         clk,
    input  var  logic         rst,

    // ---- the 68000's bus ----
    input  var  logic [23:1]  addr,
    input  var  logic         as_n,
    input  var  logic         uds_n,
    input  var  logic         lds_n,
    input  var  logic         rw,
    inout  tri   logic [15:0] d,          // tri-state

    input  var  logic         ovl,

    // ---- the IDE drive and the card slot ----
    input  var  logic         ide_intrq,
    // The slot's six status pins -- inputs, read as pins -- and the
    // eight Gayle drives into it. /CC_ENA, CC_RESET, CC_A0, /REG,
    // /OE, /WE, /IORD and /IOWR are push-pull, one load each: the
    // slot is point to point.
    input  var  logic         cc_cd1_n,
    input  var  logic         cc_cd2_n,
    input  var  logic         cc_bvd1_n,
    input  var  logic         cc_bvd2_n,
    input  var  logic         cc_wp_n,
    input  var  logic         cc_busy_n,
    input  var  logic         ds_n,
    input  var  logic         a0,
    output wire logic         cc_ena_n,
    output wire logic         cc_reset,
    output wire logic         cc_a0,
    output wire logic         cc_reg_n,
    output wire logic         cc_oe_n,
    output wire logic         cc_we_n,
    // ONE pair of I/O strobes for the whole chip -- pins 19 and 18 --
    // shared by the IDE drive and the card slot. The select says who
    // answers. Push-pull.
    output wire logic         iord_n,
    output wire logic         iowr_n,

    // ---- selects ----
    output wire logic         rame_n,
    output wire logic         rome_n,
    output wire logic         rgae_n,
    output wire logic         vpa_n,
    output wire logic         ide_cs1_n,
    output wire logic         ide_cs2_n,
    output wire logic [2:0]   ide_reg,
    output wire logic         ide_slow,

    // ---- the shared lines ----
    //
    // An A600's Gayle ends a cycle with /DTACK and an A1200's with the
    // /DSACK pair -- the pin table has _DSACK0 and _DSACK1 at 37 and
    // 35 and no /DTACK anywhere. `CPU32` picks, and the other one is
    // left released.
    output wire logic         dtack_n,    // open drain
    output wire logic [1:0]   dsack_n,    // open drain, {DSACK1, DSACK0}
    output wire logic         int2_n      // open drain
);

    logic [15:0] dout;
    logic        dout_oe;
    logic        dtack_pull, int2_pull;
    logic [1:0]  dsack_core_n;

    gayle #(.CPU32(CPU32)) u_gayle (
        .clk        (clk),
        .rst        (rst),
        .addr       (addr),
        .as_n       (as_n),
        .uds_n      (uds_n),
        .lds_n      (lds_n),
        .rw         (rw),
        .din        (d),
        .dout       (dout),
        .dout_oe    (dout_oe),
        .ovl        (ovl),
        .ide_intrq  (ide_intrq),
        .cc_cd1_n   (cc_cd1_n),
        .cc_cd2_n   (cc_cd2_n),
        .cc_bvd1_n  (cc_bvd1_n),
        .cc_bvd2_n  (cc_bvd2_n),
        .cc_wp_n    (cc_wp_n),
        .cc_busy_n  (cc_busy_n),
        .ds_n       (ds_n),
        .a0         (a0),
        .cc_ena_n   (cc_ena_n),
        .cc_reset   (cc_reset),
        .cc_a0      (cc_a0),
        .cc_reg_n   (cc_reg_n),
        .cc_oe_n    (cc_oe_n),
        .cc_we_n    (cc_we_n),
        .iord_n     (iord_n),
        .iowr_n     (iowr_n),
        .rame_n     (rame_n),
        .rome_n     (rome_n),
        .rgae_n     (rgae_n),
        .vpa_n      (vpa_n),
        .dtack_pull (dtack_pull),
        .dsack_n    (dsack_core_n),
        .ide_cs1_n  (ide_cs1_n),
        .ide_cs2_n  (ide_cs2_n),
        .ide_reg    (ide_reg),
        .ide_slow   (ide_slow),
        .int2_pull  (int2_pull)
    );

    assign d = dout_oe ? dout : 16'bz;

    // Pull low or let go; never drive high. See doc/pads.md.
    assign dtack_n    = dtack_pull ? 1'b0 : 1'bz;
    assign int2_n     = int2_pull  ? 1'b0 : 1'bz;
    assign dsack_n[1] = dsack_core_n[1] ? 1'bz : 1'b0;
    assign dsack_n[0] = dsack_core_n[0] ? 1'bz : 1'b0;

endmodule

`default_nettype wire
