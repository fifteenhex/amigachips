// dmac_pins.sv - the DMAC's pads: the Zorro data bus, the SCSI chip's
// bus, and /INT2.
//
// Read doc/pads.md first.
//
// PIN TABLE (PLCC-84), THE A3000'S PART. Source: the Amiga 3000 Rev 9
// schematic, sheet 15 ("SUPER DMAC"), read off the symbol with
// tools/sym_pins.py: 84 of 84 pins, each exactly once.
//
//     1 D0          2 D1          3 D2
//     4 D3          5 D4          6 D5
//     7 D6          8 D7          9 D8
//    10 D9         11 D10        12 D11
//    13 D12        14 D13        15 D14
//    16 D15        17 D16        18 D17
//    19 D18        20 D19        21 VCC1
//    22 D20        23 D21        24 D22
//    25 D23        26 D24        27 D25
//    28 D26        29 D27        30 D28
//    31 D29        32 D30        33 D31
//    34 INTB       35 _INT       36 SIZE1
//    37 RW         38 _AS        39 _DS
//    40 _DSACK1    41 _DSACK0    42 VSS1
//    43 _STERM     44 SCLK       45 _CS
//    46 _RESET     47 _BERR      48 PD0
//    49 PD1        50 PD2        51 PD3
//    52 PD4        53 PD5        54 PD6
//    55 PD7        56 NC0        57 NC1
//    58 NC2        59 NC3        60 NC4
//    61 NC5        62 NC6        63 VCC2
//    64 NC7        65 _DREQ      66 _DACK
//    67 _CSS       68 _IOW       69 _IOR
//    70 _CSX0      71 _CSX1      72 _IORDY
//    73 INTA       74 INC_ADD    75 _DMAEN
//    76 A2         77 A3         78 A4
//    79 A5         80 A6         81 _BR
//    82 _BG        83 _BGACK     84 VSS2
//
// THIS IS THE A3000's SUPER DMAC (`A3000 = 1`), and the numbering does
// not transfer to the A590/A2091's 8727: that part has a 68000 bus
// where this one has a 68030's, and no document here gives its pinout.
//
// WHAT THE TABLE SETTLES, and the first is a RECORDED GAP of some size:
//
//   * **the data bus is 32 bits** (D0-D31, pins 1-33 around VCC1),
//     with a 68030 slave interface: SIZE1, R/W, /AS, /DS, /DSACK1,
//     /DSACK0, /STERM, SCLK, /CS, /RESET, /BERR (34-47). This core has
//     a 16-bit `d` and the A2091's /UDS and /LDS, which is the A590's
//     view -- so the A3000 variant's bus is wider than what is
//     modelled, and `dmac_a3000` differs from `dmac` only in
//     behaviour. See doc/dmac.md.
//
//   * **PD0-PD7** (48-55) is the peripheral data bus to the WD33C93,
//     eight bits, separate from the host's -- which is this core's
//     `sd`. So the two 8-bit paths this wrapper kept apart really are
//     apart, and the open question about whether `sd` and `dd` are the
//     same pins is answered for this part: there is one peripheral bus
//     and the DMA moves bytes across it.
//
//   * /DREQ and /DACK (65, 66) are the SCSI handshake, as modelled.
//
//   * **/CSS, /IOW, /IOR, /CSX0, /CSX1, /IORDY** (67-72) are an
//     8-bit I/O port this core has nothing for -- the A3000's DMAC
//     also drives the board's other peripherals. RECORDED GAP.
//
//   * INTA and INTB (73, 34) alongside /INT (35): three interrupt
//     pins, where this core has one. RECORDED GAP.
//
//   * INC_ADD (74) and /DMAEN (75) are the address counter's controls;
//     A2-A6 (76-80) are the register select; /BR, /BG, /BGACK (81-83)
//     are the bus arbitration, as modelled.
//
//   * NC0-NC7 (56-62, 64) are eight no-connects, which is unusual
//     enough to be worth recording: a PLCC-84 with eight pins doing
//     nothing is a part that was laid out for something it did not end
//     up needing.
//
// Package: PLCC-84 by the symbol's pin count.
//
// ONE WRAPPER FOR BOTH VARIANTS. `A3000 = 1` is the A3000's DMAC, which
// differs from the A590/A2091 part in its core behaviour and not in its
// pads -- see doc/dmac.md. A separate wrapper would be two copies of
// this file differing in a parameter default.
//
// DRIVE TYPES.
//
//   D[15:0]   tri-state, and driven in TWO directions for two different
//             reasons, which is what makes this chip's pad layer unlike
//             the others here:
//
//               * as a SLAVE, answering a read of its own registers --
//                 the ordinary case, qualified by `cs` and the strobes;
//                 and the strobes matter, because a byte read of an
//                 odd address must not drive the upper half of a bus
//                 somebody else may be using.
//
//               * as a BUS MASTER, during DMA, when it drives the data
//                 for a write to memory. That is a different cycle, a
//                 different qualifier, and the one a slave-only pad
//                 layer silently omits.
//
//   SD[7:0]   tri-state: the SCSI controller's data bus, driven while
//             writing to it (`scsi_cs & scsi_we`) and released
//             otherwise so it can answer a read.
//
//   DD[7:0]   tri-state: the DMA byte path, driven towards the device
//             on a write. SEE THE OPEN QUESTION below -- on a real
//             A2091 these may be the same eight lines as SD.
//
//   /INT2     open drain, and the core calls it so itself. /INT2 is the
//             line every Zorro card's interrupt arrives on, together
//             with CIA-A's: there is no arbitration, just a wired-OR
//             and a handler that asks each card in turn. A card driving
//             it high stops every other card's interrupts and the
//             keyboard's.
//
//   the SCSI strobes and PREST, push-pull: point to point to the
//             controller chip.
//
// OPEN QUESTION, recorded rather than guessed: whether the DMA byte
// path and the SCSI register bus are physically the same eight pins.
// The WD33C93 has one data bus and DACK transfers move bytes across it,
// which suggests they are; the core keeps them separate because that is
// what can be tested, and tying them together here would be a claim
// about the A2091's wiring that no document on this machine supports.
// Tie `sd` and `dd` together in the constraints file if the board does.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module dmac_pins #(
    parameter int A3000      = 0,
    parameter int FIFO_WORDS = 16
) (
    input  var  logic         clk,
    input  var  logic         rst,

    // ---- the Zorro side, as a slave ----
    input  var  logic         cs,
    input  var  logic         we,
    input  var  logic [7:0]   addr,
    input  var  logic         uds_n,
    input  var  logic         lds_n,
    inout  tri   logic [15:0] d,          // tri-state, both roles

    // ---- the Zorro side, as a master ----
    output wire logic         mem_req,
    output wire logic         mem_wr,
    output wire logic [23:1]  mem_addr,
    input  var  logic         mem_ack,

    // ---- the SCSI controller ----
    output wire logic         scsi_cs,
    output wire logic         scsi_we,
    output wire logic         scsi_reg,
    inout  tri   logic [7:0]  sd,         // tri-state
    input  var  logic         scsi_int,
    output wire logic         scsi_res,

    // ---- the DMA byte path ----
    input  var  logic         drq,
    output wire logic         dack,
    inout  tri   logic [7:0]  dd,         // tri-state

    input  var  logic         intx,

    output wire logic         int_n       // open drain
);

    logic [15:0] dout, mem_dout;
    logic [7:0]  scsi_dout, drq_dout;
    logic        int_core_n;

    dmac #(.A3000(A3000), .FIFO_WORDS(FIFO_WORDS)) u_dmac (
        .clk       (clk),
        .rst       (rst),
        .cs        (cs),
        .we        (we),
        .addr      (addr),
        .uds_n     (uds_n),
        .lds_n     (lds_n),
        .din       (d),
        .dout      (dout),
        .mem_req   (mem_req),
        .mem_wr    (mem_wr),
        .mem_addr  (mem_addr),
        .mem_dout  (mem_dout),
        .mem_din   (d),
        .mem_ack   (mem_ack),
        .scsi_cs   (scsi_cs),
        .scsi_we   (scsi_we),
        .scsi_reg  (scsi_reg),
        .scsi_dout (scsi_dout),
        .scsi_din  (sd),
        .scsi_int  (scsi_int),
        .scsi_res  (scsi_res),
        .drq       (drq),
        .dack      (dack),
        .drq_din   (dd),
        .drq_dout  (drq_dout),
        .intx      (intx),
        .int_n     (int_core_n)
    );

    // The two ways this chip drives the data bus. A slave read is
    // qualified by the strobes as well as by the select, so a byte
    // access does not drive the half of the bus it was not asked for;
    // a master write is this chip's own cycle and drives the whole
    // word.
    wire slave_rd = cs & ~we & ~(uds_n & lds_n);
    wire [15:0] slave_half = {uds_n ? 8'bz : dout[15:8],
                              lds_n ? 8'bz : dout[7:0]};

    assign d = mem_req ? (mem_wr ? mem_dout : 16'bz)
             : slave_rd ? slave_half
                        : 16'bz;

    assign sd = (scsi_cs & scsi_we) ? scsi_dout : 8'bz;

    // The DMA byte path has a direction, and `mem_wr` is it: a transfer
    // INTO memory is the device driving and this chip listening, so the
    // byte path is driven only on the other kind -- memory out to the
    // device. Driving it on both is the mistake that makes a SCSI read
    // work and a write return the data it just sent.
    assign dd = (dack & ~mem_wr) ? drq_dout : 8'bz;

    // Pull low or let go; never drive high. See doc/pads.md.
    assign int_n = int_core_n ? 1'bz : 1'b0;

endmodule

`default_nettype wire
