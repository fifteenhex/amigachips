// gary5719_pins.sv - Gary as a drop-in part: the DIP-48 pinout and the
// three outputs that are not plain drivers.
//
// Gary is much easier to replace than the CIAs: it has no bidirectional
// data bus, so almost every pin is a plain input or a plain output and
// the pad layer is nearly trivial. The exceptions are the three signals
// that go to the 68000, and they are exactly the ones that must not be
// got wrong.
//
// PIN TABLE (DIP-48). Source: Commodore *A500/A2000 Gary
// Specification*. Where the specification marks a pin uncertain, that is
// carried through to doc/gary5719.md rather than resolved by guesswork.
//
//   1  VSS    ground                 25  C4     video read latch enable
//   2  /VPA   6800 cycle wanted      26  /CDAC  7.14 MHz clock in
//   3  /CDR   video read buffers     27  C3     3.57 MHz, lags C1 by 90
//   4  /CDW   video output buffers   28  C1     3.57 MHz
//   5  /KRES  power-up/kbd reset     29  /OVR   external override
//   6  VDD    +5V                    30  OVL    ROM over address 0
//   7  /MTR   disk motor enable      31  XRDY   external ready
//   8  /DKWD  disk write data        32  /EXP   expansion RAM present
//   9  /DKWE  disk write enable      33  A17
//  10  /LDS   68000 lower strobe     34  A18
//  11  /UDS   68000 upper strobe     35  A19
//  12  PRW    68000 read/write       36  A20
//  13  /AS    68000 address strobe   37  A21
//  14  /BGACK bus grant acknowledge  38  A22
//  15  /DBR   chipset wants the bus  39  A23
//  16  /SEL0  undefined in the spec  40  N/C
//  17  VDD    +5V                    41  /RESET 68000 reset  (open drain)
//  18  /RGAE  custom register space  42  /HALT  68000 halt   (tri-state)
//  19  /BLS   blitter slowdown       43  /DTACK acknowledge  (open drain)
//  20  /RAME  video RAM select       44  DKWEB  buffered write enable
//  21  /ROME  on-board ROM select    45  DKWDB  buffered write data
//  22  /RTCR  RTC read enable        46  MTR0D  latched drive 0 motor
//  23  /RTCW  RTC write enable       47  MTRXD  buffered /MTR
//  24  VSS    ground                 48  VDD    +5V
//
// /DKWE is listed active-HIGH in the specification in spite of its N
// prefix. That looks like an error in the document, but it is
// reproduced as written -- see doc/gary5719.md.
//
// DRIVE TYPES. The specification is explicit about these three, and
// they are the whole reason this file exists:
//
//   /DTACK  "OUT OD"  open drain
//   /RESET  "OUT OD"  open drain
//   /HALT   "OUT TS"  tri-state
//
// All three are shared lines. /DTACK is driven by Gary, by Agnus, and by
// every expansion card that answers its own cycles; /RESET and /HALT are
// driven by the keyboard, by expansion cards and by the 68000 itself
// (which pulls both during a double bus fault). A replacement that ever
// drove any of them HIGH would fight every other device on the line and
// could hold the machine in or out of reset permanently.
//
// READ doc/gary5719.md BEFORE PUTTING THIS IN A REAL MACHINE. The 5 V
// problem applies here exactly as it does to the CIAs, and Gary's
// /DTACK timing relative to C1 and C3 is still a guess.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module gary5719_pins (
    input  var  logic        clk,

    // ---- 68000 bus and board inputs ----
    input  var  logic [23:17] a,       // pins 39..33
    input  var  logic        as_n,     // pin 13
    input  var  logic        uds_n,    // pin 11
    input  var  logic        lds_n,    // pin 10
    input  var  logic        prw,      // pin 12
    input  var  logic        bgack_n,  // pin 14
    input  var  logic        dbr_n,    // pin 15
    input  var  logic        ovr_n,    // pin 29
    input  var  logic        ovl,      // pin 30
    input  var  logic        xrdy,     // pin 31
    input  var  logic        exp_n,    // pin 32
    input  var  logic        kres_n,   // pin 5
    input  var  logic        c1,       // pin 28
    input  var  logic        c3,       // pin 27
    input  var  logic        cdac_n,   // pin 26
    input  var  logic        mtr_n,    // pin 7
    input  var  logic        dkwd_n,   // pin 8
    input  var  logic        dkwe,     // pin 9
    input  var  logic        sel0_n,   // pin 16

    // ---- plain outputs ----
    output wire logic        vpa_n,    // pin 2
    output wire logic        cdr_n,    // pin 3
    output wire logic        cdw_n,    // pin 4
    output wire logic        rgae_n,   // pin 18
    output wire logic        bls_n,    // pin 19
    output wire logic        rame_n,   // pin 20
    output wire logic        rome_n,   // pin 21
    output wire logic        rtcr_n,   // pin 22
    output wire logic        rtcw_n,   // pin 23
    output wire logic        c4,       // pin 25
    output wire logic        dkweb,    // pin 44
    output wire logic        dkwdb,    // pin 45
    output wire logic        mtr0d,    // pin 46
    output wire logic        mtrxd,    // pin 47

    // ---- the shared lines to the 68000 ----
    output wire logic        dtack_n,  // pin 43, open drain
    output wire logic        reset_n,  // pin 41, open drain
    output wire logic        halt_n    // pin 42, tri-state
);

    logic dtack_pull, reset_pull, halt_pull;

    gary5719 u_gary (
        .clk        (clk),
        .a          (a),
        .as_n       (as_n),
        .uds_n      (uds_n),
        .lds_n      (lds_n),
        .prw        (prw),
        .bgack_n    (bgack_n),
        .dbr_n      (dbr_n),
        .ovr_n      (ovr_n),
        .ovl        (ovl),
        .xrdy       (xrdy),
        .exp_n      (exp_n),
        .c1         (c1),
        .c3         (c3),
        .cdac_n     (cdac_n),
        .rame_n     (rame_n),
        .rome_n     (rome_n),
        .rgae_n     (rgae_n),
        .bls_n      (bls_n),
        .vpa_n      (vpa_n),
        .rtcr_n     (rtcr_n),
        .rtcw_n     (rtcw_n),
        .cdr_n      (cdr_n),
        .cdw_n      (cdw_n),
        .c4         (c4),
        .dtack_pull (dtack_pull),
        .reset_pull (reset_pull),
        .halt_pull  (halt_pull),
        .kres_n     (kres_n),
        .mtr_n      (mtr_n),
        .dkwd_n     (dkwd_n),
        .dkwe       (dkwe),
        .sel0_n     (sel0_n),
        .mtrxd      (mtrxd),
        .dkwdb      (dkwdb),
        .dkweb      (dkweb),
        .mtr0d      (mtr0d)
    );

    // Pull low or let go. Never drive high -- see the note above.
    assign dtack_n = dtack_pull ? 1'b0 : 1'bz;
    assign reset_n = reset_pull ? 1'b0 : 1'bz;
    assign halt_n  = halt_pull  ? 1'b0 : 1'bz;

endmodule

`default_nettype wire
