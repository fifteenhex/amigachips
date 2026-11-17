// dmac_pins.sv - the DMAC's pads: the Zorro data bus, the SCSI chip's
// bus, and /INT2.
//
// Read doc/pads.md first. Pin NUMBERS are absent.
//
// Package: 100-pin PQFP (from photographs of A2091 and A3000 boards).
// Pin numbering: ABSENT.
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
