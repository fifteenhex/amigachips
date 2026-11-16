// dmac_a3000.sv - the DMAC as the A3000 wires it.
//
// The same chip as the A2091's and the A590's, with a different
// register map and -- according to the two Linux drivers -- different
// CNTR bit positions. Nothing found so far explains why the bit
// positions move, which is a thing worth knowing rather than a thing
// worth guessing about: see "open questions" in doc/dmac.md. Both
// layouts are implemented and this is the A3000 one.
//
// The A3000 also has an IO_DX bit at CNTR bit 0 which the A2091 map
// does not. It is stored and read back and nothing acts on it; what it
// does is not documented anywhere found so far.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module dmac_a3000 (

    input  var logic         clk,
    input  var logic         rst,

    // ---- the CPU's register accesses ----
    input  var logic         cs,          // the board is selected
    input  var logic         we,
    input  var logic [7:0]   addr,        // byte offset within the board
    input  var logic         uds_n,       // upper data strobe: D15..D8
    input  var logic         lds_n,       // lower: D7..D0
    input  var logic [15:0]  din,
    output var logic [15:0]  dout,

    // ---- bus mastering: where the data goes ----
    output var logic         mem_req,
    output var logic         mem_wr,
    output var logic [23:1]  mem_addr,
    output var logic [15:0]  mem_dout,
    input  var logic [15:0]  mem_din,
    input  var logic         mem_ack,

    // ---- the WD33C93, register side ----
    output var logic         scsi_cs,
    output var logic         scsi_we,
    output var logic         scsi_reg,    // 0 = SASR, 1 = SCMD
    output var logic [7:0]   scsi_dout,
    input  var logic [7:0]   scsi_din,
    input  var logic         scsi_int,    // its /INT pin, active high here
    output var logic         scsi_res,    // PREST: reset the SCSI chip

    // ---- the WD33C93, DMA side ----
    input  var logic         drq,         // it wants a byte moved
    output var logic         dack,
    input  var logic [7:0]   drq_din,     // from the device
    output var logic [7:0]   drq_dout,    // to the device

    // ---- the A590's XT controller ----
    input  var logic         intx,

    // ---- the board's interrupt ----
    output var logic         int_n        // open collector: /INT2
);

    dmac #(.A3000(1)) u_dmac (
        .clk(clk),
        .rst(rst),
        .cs(cs),
        .we(we),
        .addr(addr),
        .uds_n(uds_n),
        .lds_n(lds_n),
        .din(din),
        .dout(dout),
        .mem_req(mem_req),
        .mem_wr(mem_wr),
        .mem_addr(mem_addr),
        .mem_dout(mem_dout),
        .mem_din(mem_din),
        .mem_ack(mem_ack),
        .scsi_cs(scsi_cs),
        .scsi_we(scsi_we),
        .scsi_reg(scsi_reg),
        .scsi_dout(scsi_dout),
        .scsi_din(scsi_din),
        .scsi_int(scsi_int),
        .scsi_res(scsi_res),
        .drq(drq),
        .dack(dack),
        .drq_din(drq_din),
        .drq_dout(drq_dout),
        .intx(intx),
        .int_n(int_n)
    );

endmodule

`default_nettype wire
