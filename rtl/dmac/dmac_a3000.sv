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
// AND IT HAS A 68030'S SLAVE INTERFACE, which is the other thing the
// pin table settles (rtl/dmac/dmac_pins.sv, 84 of 84 pins): the data
// bus is D0-D31 and the cycle is terminated with /DSACK1, /DSACK0 and
// /STERM, where an A2091's is a 68000's /UDS and /LDS. So the two
// variants differ in their BUS as well as in their register map, and
// this one used to differ only in the map.
//
// A 16-BIT PORT ON A 68030 IS WIRED TO D31..D16, which is the rule
// doc/bridgette.md works out and the third chip here to need it: the
// CPU aligns every operand to the most significant end of the
// transfer. The DMAC's registers are 16 bits, so they sit in the top
// half of the 32-bit bus and the cycle is acknowledged as a 16-BIT
// PORT -- /DSACK1 asserted, /DSACK0 released.
//
// /STERM IS NOT ASSERTED FOR THEM, and that follows rather than being
// chosen: /STERM is the synchronous termination of a 32-BIT port, and
// a 16-bit port cannot use it. Asserting both /STERM and /DSACK would
// be telling the CPU two different things about one cycle.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module dmac_a3000 (

    input  var logic         clk,
    input  var logic         rst,

    // ---- the CPU's register accesses, 68030 style ----
    input  var logic         cs,          // the board is selected
    input  var logic         as_n,
    input  var logic         ds_n,
    input  var logic         rw,          // 1 = read
    input  var logic [7:0]   addr,        // byte offset within the board
    input  var logic [31:0]  d_in,        // the whole 32-bit bus
    output var logic [31:0]  d_out,
    output var logic         d_oe,

    // ---- and 68030 style termination ----
    output var logic [1:0]   dsack_n,     // {DSACK1, DSACK0}
    output var logic         sterm_n,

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

    // The inner core is the A2091's 68000-style slave, so this layer
    // translates: a 32-bit cycle to a 16-bit port is both byte strobes
    // asserted, and the data is the top half of the bus.
    logic [15:0] reg_dout;

    wire acc = cs & ~as_n & ~ds_n;

    dmac #(.A3000(1)) u_dmac (
        .clk(clk),
        .rst(rst),
        .cs(cs),
        .we(~rw),
        .addr(addr),
        // A 16-bit port takes the whole word or nothing: there is no
        // byte-lane choice to make, because the 68030 has already
        // aligned the operand to the top of the transfer.
        .uds_n(~acc),
        .lds_n(~acc),
        .din(d_in[31:16]),
        .dout(reg_dout),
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

    // The register in the top half, and nothing in the bottom: the port
    // is not wired to it. Driven to zero rather than left to float so a
    // testbench can tell "not driven" from "driven wrongly".
    assign d_out = {reg_dout, 16'h0000};
    assign d_oe  = acc & rw;

    // A 16-BIT PORT: /DSACK1 asserted and /DSACK0 released. Getting
    // this pair the wrong way round tells the CPU the port is 8 bits
    // and it comes back for the other halves of everything, which
    // works and halves the speed -- the kind of fault that gets
    // blamed on the drive.
    assign dsack_n = acc ? 2'b10 : 2'b11;

    // Never, for the reason at the top: a 16-bit port cannot use the
    // synchronous termination of a 32-bit one.
    assign sterm_n = 1'b1;

    // The low half of the bus genuinely takes no part: a 16-bit
    // port is not wired to it, and a 32-bit access is split by the
    // CPU into two cycles that each present their half at the top.
    wire _unused_low = ^d_in[15:0];

endmodule

`default_nettype wire
