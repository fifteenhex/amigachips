// ramsey_pins.sv - Ramsey's pads: the register data bus, the wired-OR
// burst acknowledgement, and the DRAM strobes.
//
// Read doc/pads.md first. The short version: this layer says which pins
// are bidirectional, what drive type each shared line has, and nothing
// about pin NUMBERS -- Ramsey's pinout is not in any document on this
// machine, so the mapping belongs in a constraints file written by
// somebody who has one.
//
// PIN TABLE (PLCC-84). Source: the Amiga 3000 Rev 9 schematic, sheet 18
// ("DRAM AND DMA ADDRESS MANAGEMENT CHIP"), U890. Fetched with Daniel's
// permission; a copy is in
// /workspace/files/amigachips-refs/schematics/A3000_R9_schematic.pdf,
// and the script that read the symbol off it is tools/sym_pins.py in
// this repository -- the pin numbers and names are extracted, not
// transcribed by eye, which is why they can be checked.
//
//     1 _BUFEN        2 _CBREQ        3 _CBACK
//     4 _STERM        5 _AS           6 _DSACK0'
//     7 _DISRAM       8 SIZE0         9 SIZE1
//    10 CPUCLK       11 RW           13 _DMAEN
//    14 VSS1         15 _PWRUP       16 FC0
//    17 FC1          18 FC2          19 A0
//    20 A1           21 A2           22 A3
//    23 A4           24 A5           25 A6
//    26 A7           27 A8           28 VSS2
//    29 A9           30 A10          31 A11
//    32 A12          33 A13          34 A14
//    35 A15          36 A16          37 A17
//    38 A18          39 A19          40 A20
//    41 A21          42 VCC1         43 A22
//    44 A23          45 A24          46 A25
//    47 A26          48 A27          49 A28
//    50 A29          51 A30          52 A31
//    53 D24          54 D25          55 D26
//    56 VSS3         57 D27          58 D28
//    59 D29          60 D30          61 D31
//    62 _WR          63 CLK90        64 _CASLL
//    65 _CASLH       66 _CASHL       67 _CASHH
//    68 _RAS0        69 _RAS1        70 VSS4
//    71 _RAS2        72 _RAS3        73 RSPEED
//    74 MA0          75 MA1          76 MA2
//    77 MA3          78 MA4          79 MA5
//    80 MA6          81 MA7          82 MA8
//    83 MA9          84 VCC2
//
// PIN 12 IS NOT DRAWN on the symbol: the left column runs 11, 63, 13,
// because the CAD symbol groups pins by function rather than by number.
// Every other pin of the 84 is present exactly once. Reproduced as
// found rather than guessed at.
//
// WHAT THE TABLE SETTLES, and the first three correct this core:
//
//   * **there are FOUR /CAS pins** -- _CASLL, _CASLH, _CASHL, _CASHH --
//     and **FOUR /RAS** -- _RAS0..3. The /CAS pins are the four byte
//     lanes of a 32-bit word and the /RAS pins are four banks, which is
//     how an A3000 reaches 16 MB in four 4 MB rows. This core has one
//     of each: a build needs the byte lanes from the data strobes and
//     the bank from the top address bits. RECORDED GAP.
//
//   * **the multiplexed address is TEN bits**, MA0-MA9, where this core
//     emits eleven. Ten addresses a 1M x 4 DRAM, which is what an A3000
//     is fitted with. RECORDED GAP, and a parameter would be the way to
//     fix it.
//
//   * **the data bus connection is D31-D24 only.** Ramsey's registers
//     are byte-wide and live at $00DExxxx, and on a 32-bit bus a byte
//     register appears on the TOP byte -- so this core's 8-bit `d` is
//     D31-D24 and not D7-D0. Worth knowing before wiring one up.
//
//   * **/STERM and /CBACK and /CBREQ are real pins** (4, 3, 2), which
//     is the schematic agreeing with the A4000/A3000 Hardware Developer
//     Notes §11.1 -- see doc/ramsey.md.
//
//   * **_DISRAM is pin 7**, and is almost certainly the signal the
//     Developer Notes call /WAIT: "disable RAM". The two names are not
//     reconciled anywhere found, so this core's port is `wait_n` after
//     the document and the pin is noted here. An open question in
//     doc/ramsey.md.
//
//   * **_BUFEN (1), CLK90 (63) and RSPEED (73) are implemented now.**
//     /BUFEN is the memory data buffers' enable -- on through every
//     state of a cycle including a refresh, off in idle and precharge,
//     because precharge is where the array stops driving. CLK90 is the
//     CPU clock a quarter period late, which is the edge a DRAM
//     controller places its strobes against. RSPEED is the RAM speed
//     strap that goes with the J851 jumper on the same sheet: slow RAM
//     gets an extra clock in the row phase, and which jumper position
//     means slow is a parameter because no document found says.
//
//   * _PWRUP (15) and FC0-FC2 (16-18) have no equivalent here. The
//     function codes would let this chip see a CPU-space cycle, which
//     it has no register in; _PWRUP is a cold-start indication with no
//     stated effect on anything Ramsey does.
//
//   * _DMAEN (13) is the DMA counter the Developer Notes §12.8 list as
//     an A4000 local bus slot signal and mark **"Reserved"**. What it
//     counts is not stated there or anywhere else found, so this one is
//     blocked on a document rather than waiting to be built -- see
//     doc/ramsey.md.
//
// Package: PLCC-84, from the symbol's pin count.
//
// DRIVE TYPES.
//
//   D[7:0]   tri-state. Driven only while this chip's own register is
//            being read. Ramsey has four registers and shares the bus
//            with every other device in $00DExxxx; a bus driven one
//            cycle past the end of a read is a collision with whatever
//            answers next.
//
//   /CBACK,  TRI-STATE, both of them, and this replaces a guess. This
//   /STERM   file used to drive /CBACK open-drain on the reasoning that
//            several memories might answer a burst request. The
//            A4000/A3000 Hardware Developer Notes §11.1 settles it:
//            "Assertion of /WAIT will keep /STERM, /CBACK, etc.
//            tristated by BUSTER or RAMSEY and may be controlled by the
//            cache control logic." Tri-stated, by name, with /WAIT as
//            the enable -- so the pads are a tri-state pair and the
//            core supplies `term_oe`.
//
//            Why it matters: a 68030 allows 18 ns to decide a cache
//            hit, so a local-bus cache asserts /STERM before it knows
//            and reruns the cycle with /HALT and /BERR if it missed.
//            An open-drain /STERM could not be taken over that way.
//
//   /RAS[3:0],  push-pull. These go to the DRAM and to nothing else,
//   /CAS[3:0],  and Ramsey is their only driver -- that is the whole
//   RRW,        point of a DRAM controller. /RAS is per BANK and /CAS
//   MA[9:0]     is per BYTE LANE; a refresh strobes all four banks,
//               because the alternative is three quarters of memory
//               quietly decaying.
//
// WHAT THIS LAYER CANNOT SUPPLY. The core takes its memory accesses as
// a `mem_req`/`mem_ack` pair, and the real chip does not have those
// pins: it watches the 68030 bus and the selects from Fat Gary and
// works out the access itself. Those are carried straight through here
// rather than invented, because the real interface is bus timing and
// bus timing is what the missing document contains. See doc/ramsey.md.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module ramsey_pins #(
    parameter logic [7:0] VERSION   = 8'h0F,
    parameter int         REFRESH_0 = 154,
    parameter int         REFRESH_1 = 238,
    parameter int         REFRESH_2 = 380
) (
    input  var  logic        clk,
    input  var  logic        rst,

    // ---- the register port ----
    //
    // A0 is pin 19 and both registers are at odd addresses, so the
    // whole 24 bits come in: see the note in ramsey.sv.
    input  var  logic [23:0] addr,
    input  var  logic        as_n,
    input  var  logic        rw,          // 1 = read
    inout  tri   logic [7:0] d,           // tri-state

    // ---- the access, which on the real part comes off the bus ----
    input  var  logic        mem_req,
    input  var  logic        mem_wr,
    input  var  logic [23:2] mem_addr,
    input  var  logic [3:0]  mem_be,     // which bytes, for the lanes
    output wire logic        mem_ack,

    // ---- the 68030's burst handshake and termination ----
    input  var  logic        cbreq_n,
    output wire logic        cback_n,     // tri-state, /WAIT releases it
    output wire logic        sterm_n,     // tri-state, likewise
    input  var  logic        wait_n,      // a cache is claiming the cycle

    // ---- the DRAM ----
    //
    // The real part's pins: four /RAS (banks) and four /CAS (byte
    // lanes), ten multiplexed address lines, and RRW for the write.
    output wire logic [3:0]  ras_n,      // _RAS0.._RAS3, pins 68,69,71,72
    output wire logic [3:0]  cas_n,      // _CASLL.._CASHH, pins 64-67
    output wire logic        we_n,       // RRW
    output wire logic [9:0]  ma,         // MA0-MA9, pins 74-83
    output wire logic        refresh_cyc,

    // ---- three more of the package's pins ----
    //
    // /BUFEN and CLK90 are push-pull, one load each; RSPEED is a strap
    // and so an input, with a pull-up on the board.
    output wire logic        bufen_n,
    input  var  logic        cpuclk,
    output wire logic        clk90,
    input  var  logic        rspeed
);

    logic [7:0]  dout;
    logic        dout_oe;
    logic        cback_core_n, sterm_core_n, term_oe;
    logic [10:0] dram_addr;

    ramsey #(
        .VERSION   (VERSION),
        .REFRESH_0 (REFRESH_0),
        .REFRESH_1 (REFRESH_1),
        .REFRESH_2 (REFRESH_2)
    ) u_ramsey (
        .clk         (clk),
        .rst         (rst),
        .addr        (addr),
        .as_n        (as_n),
        .rw          (rw),
        .din         (d),
        .dout        (dout),
        .dout_oe     (dout_oe),
        .mem_req     (mem_req),
        .mem_wr      (mem_wr),
        .mem_addr    (mem_addr),
        .mem_ack     (mem_ack),
        .cbreq_n     (cbreq_n),
        .cback_n     (cback_core_n),
        .wait_n      (wait_n),
        .sterm_n     (sterm_core_n),
        .term_oe     (term_oe),
        .mem_be      (mem_be),
        // The single pair is the TIMING and is not brought out: the
        // real part has only the four of each. Left unconnected on
        // purpose -- a pin that does not exist should not appear in a
        // pad layer.
        .ras_n       (),
        .cas_n       (),
        .ras_bank_n  (ras_n),
        .cas_lane_n  (cas_n),
        .we_n        (we_n),
        .dram_addr   (dram_addr),
        .refresh_cyc (refresh_cyc),
        .bufen_n     (bufen_n),
        .cpuclk      (cpuclk),
        .clk90       (clk90),
        .rspeed      (rspeed)
    );

    // The data bus, driven only while answering a read of one of this
    // chip's own registers -- which is what `dout_oe` means.
    assign d = dout_oe ? dout : 8'bz;

    // MA0-MA9 ARE TEN PINS and the core computes eleven bits, because
    // RAMWIDTH's wider configuration needs the eleventh. The A3000 is
    // fitted with 1M x 4 parts, which use ten, so the top bit has
    // nowhere to go on this package -- a 4M x 4 build needs a part with
    // the pin, which this one is not. The bit is dropped here rather
    // than inside the core, where it is still correct.
    assign ma = dram_addr[9:0];

    // Driven both ways while this chip owns them, released while a
    // cache does. Not open drain: see the note above.
    assign cback_n = term_oe ? cback_core_n : 1'bz;
    assign sterm_n = term_oe ? sterm_core_n : 1'bz;

endmodule

`default_nettype wire
