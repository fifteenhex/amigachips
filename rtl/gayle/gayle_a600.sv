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
    input  var logic         cc_present,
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
        .ovl(ovl), .ide_intrq(ide_intrq), .cc_present(cc_present),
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
