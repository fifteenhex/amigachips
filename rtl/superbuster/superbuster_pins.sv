// superbuster_pins.sv - Super Buster's pads: the open-collector lines,
// the tri-stated bus group, and the buffer controls for a multiplexed
// bus.
//
// Read doc/pads.md first, and doc/zorro.md for the bus -- the drive
// types below are the Zorro III Bus Specification's §6.1 and not a
// reading of anything. The slot's 100 pins are in doc/zorro.md too.
//
// PIN TABLE (PLCC-84). Source: the Amiga 3000 Rev 9 schematic, sheet 14
// (U700, "FAT BUSTER"), read off the symbol with tools/sym_pins.py: 84
// of 84 pins, each exactly once.
//
//     1 _FCS        2 _CCS        3 A2
//     4 A1          5 A0          6 RW
//     7 SIZ0        8 SIZ1        9 _AS
//    10 _DS        11 _DSACK0    12 _DSACK1
//    13 _STERM     14 GND1       15 _RMC
//    16 _SBR       17 _SBG       18 _CIIN
//    19 _MTACK     20 _DTACK     21 DOE
//    22 _WAIT      23 _BR        24 _BG
//    25 _BGACK     26 _HLT       27 _BERR
//    28 GND2       29 _RESET     30 CPUCLK
//    31 C7M        32 _CDAC      33 _D2P
//    34 _DBOE1     35 _DBOE0     36 _DB16
//    37 DBLT       38 READ       39 _EDS2
//    40 _EDS3      41 EA1        42 VCC1
//    43 _ABOE2     44 _ABOE0     45 MS2
//    46 _MTCR      47 _CACHE     48 A3
//    49 _CBREQ     50 _CBACK     51 _IOZ2
//    52 _MEMZ2     53 _ADDRZ3    54 MS1
//    55 _OWN       56 GND3       57 _EBGACK
//    58 CLK90      59 _SLAVE4    60 EA2
//    61 EA3        62 _EDS0      63 _EBCLR
//    64 _SLAVE3    65 _SLAVE2    66 _SLAVE1
//    67 _SLAVE0    68 _BIGZ      69 _EBG4
//    70 GND4       71 _EBG3      72 _EBG2
//    73 _EBG1      74 _EBG0      75 _ABOE1
//    76 _EBR4      77 _EBR3      78 _EBR2
//    79 _EBR1      80 _EBR0      81 MS0
//    82 _BINT      83 _EDS1      84 VCC2
//
// WHAT THE TABLE CONFIRMS, which is the part worth having:
//
//   * **/MTCR is an output and /MTACK an input.** This core had them
//     the other way round until the Zorro III specification was read,
//     and the schematic agrees with the specification: pin 46 is
//     _MTCR and pin 19 is _MTACK, so for a CPU cycle the controller
//     really is the master's agent. Two independent documents on the
//     one correction that mattered most.
//
//   * **/SLAVEn is per slot and there are FIVE** -- _SLAVE0.._SLAVE4
//     (59, 64-67) -- with _EBR0..4 (76-80) and _EBG0..4 (69, 71-74) to
//     match. Which settles two things: the per-slot vector this core
//     takes is right (a bussed /SLAVE could not detect a bus
//     collision), and an A3000 has five slots where an A2000 has
//     seven. `SLOTS` is the parameter.
//
//   * /FCS (1), /CCS (2), DOE (21), READ (38), /OWN (55), /DTACK (20),
//     /BERR, /HLT, /RESET, /BR, /BG, /BGACK -- all present, all as
//     modelled.
//
//   * **/EDS0../EDS3** (62, 83, 39, 40) are the four data strobes this
//     core calls `ds_n`, and the numbering says the "E" is for
//     expansion: the CPU's own /DS is pin 10.
//
// AND WHAT IT ADDS, each a RECORDED GAP:
//
//   * **_CIIN (18)**, cache inhibit in. doc/superbuster.md lists /CINH
//     as not implemented; this is the pin it would arrive on.
//   * **_WAIT (22)**, the same cache hold-off the A4000/A3000 Hardware
//     Developer Notes §11.1 describes for Ramsey -- "Asserting this
//     signal will disable... Zorro II/III bus accesses by the BUSTER
//     chip". Implemented in Ramsey, not here.
//   * **the buffer control set is driven now**: _DBOE0/1 (34, 35),
//     _ABOE0..2 (43, 44, 75), _D2P (33), _DB16 (36), DBLT (37). The
//     core's one `doe` and one `ddir` fanned out onto the pins the
//     package has -- two data enables for the two halves of a 32-bit
//     path, three address enables for the groups a Zorro III address
//     is driven in. The GROUPING is a reading of the names and is the
//     part to check against a board; that they must be separate from
//     each other is what the pin count settles.
//   * **the space decodes**: _IOZ2 (51), _MEMZ2 (52), _ADDRZ3 (53),
//     _BIGZ (68). This core takes `z3_cycle` and `local_cycle` as
//     inputs, which is the same information arriving pre-decoded.
//   * **MS0..MS2** (81, 54, 45), _CACHE (47), _CBREQ/_CBACK (49, 50),
//     _RMC (15), _SBR/_SBG (16, 17), _EBCLR (63), _EBGACK (57),
//     _BINT (82), _D2P. The burst pair and the 68030's /RMC are the
//     CPU side of cycles this core does not run.
//
// Package: PLCC-84 by the symbol's pin count -- not the 160-pin PQFP
// this file used to guess at from photographs.
//
// Super Buster has no registers and no data bus of its own: the Zorro
// III data path goes through transceivers that it *controls* rather
// than through the chip. (Its autoconfig and the A4000's own registers
// are Fat Gary's job.)
//
// DRIVE TYPES.
//
//   /OWN,     OPEN DRAIN, from §6.1.3's list -- "shared via open
//   /BERR     collector or open drain outputs rather than via
//             tri-stated signals", with a backplane resistor pulling
//             them high. /OWN was pushed-pull in this file until the
//             specification was read; /BERR has three drivers (this
//             controller's collision and timeout detection, a card
//             that finds a fault, and the 68030 in a double bus
//             fault), which is why it cannot be anything else.
//
//   /BR       open drain, to the CPU, and the Developer Notes §12.4
//             confirm it for the A3000's local bus: "The /BR line is
//             for secondary bus masters, and it is a time multiplexed
//             open collector line shared with a similar /BR output
//             from the Buster chip."
//
//   /MTCR,    STANDARD tri-state bus signals (§6.1.1), driven while
//   /CCS,     this controller owns the cycle and released when a card
//   /DS0-3    masters one -- which is what `cpu_master` says. /MTACK
//             is in the same group and is an INPUT here: §3.3 has the
//             master driving /MTCR and the slave answering with
//             /MTACK, and for a CPU cycle this chip is the master's
//             agent on the backplane.
//
//   /BGn      push-pull, one per slot into a backplane pullup --
//             §6.1.4's non-bussed group. A grant is point to point.
//
//   DOE       a standard bussed signal; ADDR_LATCH, ADDR_HOLD, DDIR,
//             DATA_LATCH and PHASE are this controller's own control
//             of the board's latches and transceivers and are not
//             connector signals at all.
//
//   the automatic /DTACK is open drain for the same reason /DTACK is:
//             a card may drive it instead, or as well.
//
// THE ADDRESS LATCH IS THE ONE TO GET RIGHT. A Zorro III cycle
// multiplexes address and data on the same lines, so the address exists
// at the slot for a few nanoseconds and then is gone; §3.1.2 has slaves
// latching it on the falling edge of /FCS. `addr_latch` is that pulse.
// A pad layer that inverted it, or stretched it into the data phase,
// would latch data as an address and the card would read or write a
// location derived from the data it was given -- which on a write is a
// DMA to whatever the data happened to look like.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module superbuster_pins #(
    parameter int SLOTS   = 7,
    parameter int TIMEOUT = 128
) (
    input  var  logic             clk,
    input  var  logic             rst,

    // ---- the Zorro II clocks, from the backplane ----
    input  var  logic             c7m_rise,
    input  var  logic             c7m_fall,
    input  var  logic             cdac_fall,

    // ---- arbitration ----
    input  var  logic [SLOTS-1:0] br_n,
    output wire logic [SLOTS-1:0] bg_n,       // push-pull, one each
    output wire logic             cpu_br_n,   // open drain
    input  var  logic             cpu_bg_n,
    input  var  logic             bgack_n,
    input  var  logic             as_n,
    input  var  logic             dtack_n,

    // ---- the cycle ----
    input  var  logic             fcs_n,
    input  var  logic             z3_cycle,
    input  var  logic             local_cycle,
    input  var  logic             cpu_master,
    input  var  logic             rw,
    input  var  logic             xrdy,

    // ---- three more of the package's pins ----
    //
    // /WAIT (22) disables this chip's decoding while a cache decides
    // whether it owns the address -- the Developer Notes §11.1 word it
    // as disabling "Zorro II/III bus accesses by the BUSTER chip".
    // /LOCK is a master holding the bus across cycles (§3.2.1). _CIIN
    // (18) is a slave's cache inhibit, which belongs to whatever
    // caches and is passed through rather than acted on.
    //
    // All three are inputs with pull-ups on the backplane: they are in
    // the Zorro III specification's wired-OR group, so a card asserts
    // one and lets go.
    input  var  logic             wait_n,
    input  var  logic             lock_n,
    input  var  logic             ciin_n,
    output wire logic             cache_inhibit,

    // ---- the buffer control set, pins 33-37, 43, 44 and 75 ----------------
    //
    // Push-pull, every one: each drives one transceiver's enable or
    // direction and nothing else does. _DBOE0/1 are the two halves of
    // the 32-bit data path, _ABOE0..2 the three groups a Zorro III
    // address is driven in, _D2P the data direction, _DB16 "this
    // cycle's path is sixteen bits", DBLT the data latch.
    output wire logic             dboe0_n,
    output wire logic             dboe1_n,
    output wire logic             aboe0_n,
    output wire logic             aboe1_n,
    output wire logic             aboe2_n,
    output wire logic             d2p_n,
    output wire logic             db16_n,
    output wire logic             dblt,
    // /SLAVEn IS BIDIRECTIONAL, which only the quick interrupt cycle
    // needs: in every other cycle the cards drive it and this chip
    // counts, and in the vector phase this chip drives ONE of them
    // back. So it is a tri-state pad per slot and not an input --
    // which is the one place this project's pad layer has a
    // bidirectional line that is not a bus or a wired-OR.
    inout  tri   logic [SLOTS-1:0] slave_n,

    // ---- the quick interrupt cycle (§3.5) ----
    //
    // The space decode arrives pre-decoded, as the rest of this chip's
    // does. /DS0 is push-pull and is the vector phase's own strobe.
    input  var  logic             ivec_cycle,
    input  var  logic [2:0]       int_num,
    output wire logic             ds0_n,

    // ---- multiple transfers ----
    input  var  logic             mt_want,
    input  var  logic             mtack_n,    // an input: the slave's
    output wire logic             mtcr_n,     // tri-state
    input  var  logic             xfer_done,

    // ---- the board ----
    output wire logic             addr_latch,
    output wire logic             addr_hold,
    output wire logic             doe,
    output wire logic             ddir,
    output wire logic             own_n,      // open drain
    output wire logic             ccs_n,      // tri-state
    output wire logic [3:0]       ds_n,       // tri-state
    output wire logic             data_latch,
    output wire logic             dtack_out_n,// open drain: the automatic one
    output wire logic             berr_n,     // open drain

    // ---- the schedule, for a backplane's debugging ----
    output wire logic [SLOTS-1:0] registered,
    output wire logic [2:0]       granted,
    output wire logic [3:0]       phase
);

    logic cpu_br_core_n, own_core_n, mtcr_core_n;
    logic [SLOTS-1:0] slave_out_n, slave_oe;
    logic ccs_core_n, adtack_core_n, berr_core_n;
    logic [3:0] ds_core_n;

    superbuster #(.SLOTS(SLOTS), .TIMEOUT(TIMEOUT)) u_sbuster (
        .clk          (clk),
        .rst          (rst),
        .c7m_rise     (c7m_rise),
        .c7m_fall     (c7m_fall),
        .cdac_fall    (cdac_fall),
        .br_n         (br_n),
        .bg_n         (bg_n),
        .cpu_br_n     (cpu_br_core_n),
        .cpu_bg_n     (cpu_bg_n),
        .bgack_n      (bgack_n),
        .as_n         (as_n),
        .dtack_n      (dtack_n),
        .fcs_n        (fcs_n),
        .z3_cycle     (z3_cycle),
        .local_cycle  (local_cycle),
        .cpu_master   (cpu_master),
        .rw           (rw),
        .xrdy         (xrdy),
        .wait_n       (wait_n),
        .lock_n       (lock_n),
        .ciin_n       (ciin_n),
        .cache_inhibit(cache_inhibit),
        .dboe0_n      (dboe0_n),
        .dboe1_n      (dboe1_n),
        .aboe0_n      (aboe0_n),
        .aboe1_n      (aboe1_n),
        .aboe2_n      (aboe2_n),
        .d2p_n        (d2p_n),
        .db16_n       (db16_n),
        .dblt         (dblt),
        .slave_n      (slave_n),
        .ivec_cycle   (ivec_cycle),
        .int_num      (int_num),
        .slave_out_n  (slave_out_n),
        .slave_oe     (slave_oe),
        .ds0_n        (ds0_n),
        .mt_want      (mt_want),
        .mtack_n      (mtack_n),
        .mtcr_n       (mtcr_core_n),
        .xfer_done    (xfer_done),
        .addr_latch   (addr_latch),
        .addr_hold    (addr_hold),
        .doe          (doe),
        .ddir         (ddir),
        .own_n        (own_core_n),
        .ccs_n        (ccs_core_n),
        .ds_n         (ds_core_n),
        .data_latch   (data_latch),
        .auto_dtack_n (adtack_core_n),
        .berr_n       (berr_core_n),
        .registered   (registered),
        .granted      (granted),
        .phase        (phase)
    );

    // Pull low or let go; never drive high. See doc/pads.md.
    assign cpu_br_n    = cpu_br_core_n ? 1'bz : 1'b0;
    assign own_n       = own_core_n    ? 1'bz : 1'b0;
    assign berr_n      = berr_core_n   ? 1'bz : 1'b0;
    assign dtack_out_n = adtack_core_n ? 1'bz : 1'b0;

    // The standard group: driven while this controller is running the
    // cycle, released while a card masters one. A Zorro III card
    // driving /MTCR into a controller that was also driving it is two
    // F-series outputs on one line.
    assign mtcr_n = cpu_master ? mtcr_core_n : 1'bz;
    assign ccs_n  = cpu_master ? ccs_core_n  : 1'bz;
    assign ds_n   = cpu_master ? ds_core_n   : 4'bz;

    // Pull low or let go; never drive high. /SLAVEn is a wired-OR
    // line like the rest of this backplane's -- the cards pull it and
    // so, in the vector phase, does this chip. See doc/pads.md.
    for (genvar i = 0; i < SLOTS; i++) begin : g_slave
        assign slave_n[i] = (slave_oe[i] & ~slave_out_n[i]) ? 1'b0 : 1'bz;
    end

endmodule

`default_nettype wire
