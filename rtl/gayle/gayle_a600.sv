// gayle_a600.sv - Gayle as the A600 has it: a 68000 bus, so /DTACK.
//
// The same chip and the same decode, terminating cycles the 68000's
// way. The A1200's Gayle answers with /DSACK0 and /DSACK1 -- a port
// SIZE, because a 68EC020 asks for up to 32 bits and has to be told
// how wide what it reached actually is -- and the A1200 Rev 2
// schematic's U5 has those two pins and no /DTACK at all. An A600 has
// a 68000, which has no such pin and no such question.
//
// So this is a tie-off rather than a chip of its own, in the same way
// `denise_super` is: one parameter, so that both halves of the
// termination logic have a top module and a testbench rather than one
// being dead code behind a default.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module gayle_a600 (
    input  var logic         clk,
    input  var logic         rst,

    input  var logic [23:1]  addr,
    input  var logic         as_n,
    input  var logic         uds_n,
    input  var logic         lds_n,
    input  var logic         rw,
    input  var logic [15:0]  din,
    output var logic [15:0]  dout,
    output var logic         dout_oe,
    input  var logic         ovl,
    input  var logic         ide_intrq,
    // An A600 has the same slot as an A1200: the six status pins and
    // the strobes pass straight through.
    input  var logic         cc_cd1_n,
    input  var logic         cc_cd2_n,
    input  var logic         cc_bvd1_n,
    input  var logic         cc_bvd2_n,
    input  var logic         cc_wp_n,
    input  var logic         cc_busy_n,
    input  var logic         ds_n,
    input  var logic         a0,
    output var logic         cc_ena_n,
    output var logic         cc_reset,
    output var logic         cc_a0,
    output var logic         cc_reg_n,
    output var logic         cc_oe_n,
    output var logic         cc_we_n,
    output var logic         cc_iord_n,
    output var logic         cc_iowr_n,
    output var logic         rame_n,
    output var logic         rome_n,
    output var logic         rgae_n,
    output var logic         vpa_n,
    output var logic         dtack_pull,
    output var logic         ide_cs1_n,
    output var logic         ide_cs2_n,
    output var logic [2:0]   ide_reg,
    output var logic         ide_slow,
    output var logic         int2_pull
);

    gayle #(.CPU32(0)) u_gayle (
        .clk(clk), .rst(rst),
        .addr(addr), .as_n(as_n), .uds_n(uds_n), .lds_n(lds_n), .rw(rw),
        .din(din), .dout(dout), .dout_oe(dout_oe),
        .ovl(ovl), .ide_intrq(ide_intrq),
        .cc_cd1_n(cc_cd1_n), .cc_cd2_n(cc_cd2_n),
        .cc_bvd1_n(cc_bvd1_n), .cc_bvd2_n(cc_bvd2_n),
        .cc_wp_n(cc_wp_n), .cc_busy_n(cc_busy_n),
        .ds_n(ds_n), .a0(a0),
        .cc_ena_n(cc_ena_n), .cc_reset(cc_reset), .cc_a0(cc_a0),
        .cc_reg_n(cc_reg_n), .cc_oe_n(cc_oe_n), .cc_we_n(cc_we_n),
        .cc_iord_n(cc_iord_n), .cc_iowr_n(cc_iowr_n),

        .rame_n(rame_n), .rome_n(rome_n), .rgae_n(rgae_n), .vpa_n(vpa_n),
        .dtack_pull(dtack_pull),
        // A 68000 has no port-size pins, so the pair is not brought
        // out: an A600's Gayle does not have them to bring.
        .dsack_n(),
        .ide_cs1_n(ide_cs1_n), .ide_cs2_n(ide_cs2_n),
        .ide_reg(ide_reg), .ide_slow(ide_slow),
        .int2_pull(int2_pull)
    );

endmodule

`default_nettype wire
