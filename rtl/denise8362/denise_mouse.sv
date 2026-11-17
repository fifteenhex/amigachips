// denise_mouse.sv - the four quadrature counters behind JOY0DAT and
// JOY1DAT.
//
// Each controller port carries two pairs of quadrature lines, one per
// axis. Denise counts their transitions into an 8-bit counter per axis,
// and software reads the counters and subtracts to get movement. There
// is no interrupt and no "mouse moved" flag -- the whole mouse driver is
// a periodic read of these two registers.
//
//   JOY0DAT  $00A  read   port 0: 15..8 Y counter, 7..0 X counter
//   JOY1DAT  $00C  read   port 1
//   JOYTEST  $036  write  load all four counters
//
// The counters WRAP. Software reads them as a delta against the last
// read, so an 8-bit wrap is invisible as long as the mouse moved less
// than 128 counts between reads -- which at 200 counts per inch means
// reading at least a few times a second.
//
// THE LOW BIT TRACKS THE QUADRATURE LINE, and that is not an accident:
// it is how a DIGITAL JOYSTICK works on the same pins. A joystick's
// switches drive the quadrature lines directly, so software reads
// JOY0DAT and takes bit 1 XOR bit 0 for left/right and bit 9 XOR bit 8
// for forward/back. Any counter that changes by one on every transition
// of its primary line has this property for free; one that counted
// quadrature cycles instead would break every joystick game.
//
// DIRECTION. Which way is "right" is a convention set by how the port is
// wired, not by the chip. If a real mouse comes out inverted, swap the
// sense of the delta below -- it is one XOR. This has not been checked
// against hardware.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_mouse (
    input  var logic        clk,
    input  var logic        rst,

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    output var logic        dout_oe,     // this block is answering

    // Quadrature inputs, {port1 V, port1 H, port0 V, port0 H} with each
    // axis a pair: primary line and its quadrature partner.
    input  var logic [3:0]  quad_a,
    input  var logic [3:0]  quad_b
);

    localparam logic [8:0] A_JOY0DAT = 9'h00A;
    localparam logic [8:0] A_JOY1DAT = 9'h00C;
    localparam logic [8:0] A_JOYTEST = 9'h036;

    wire sel_joy0 = (addr == A_JOY0DAT[8:1]);
    wire sel_joy1 = (addr == A_JOY1DAT[8:1]);
    wire wr_test  = we & (addr == A_JOYTEST[8:1]);

    // Counters: 0 = port 0 X, 1 = port 0 Y, 2 = port 1 X, 3 = port 1 Y.
    logic [7:0] count [4];

    for (genvar i = 0; i < 4; i++) begin : g_axis
        logic a_m1, a_m2, a_prev, b_m1, b_m2;

        always_ff @(posedge clk) begin
            a_m1 <= quad_a[i];
            a_m2 <= a_m1;
            b_m1 <= quad_b[i];
            b_m2 <= b_m1;
            if (!rst) a_prev <= a_m2;
        end

        wire edge_a = a_m2 ^ a_prev;
        // On an edge of A, the direction is given by whether A's new
        // level differs from B. See the note above about which way round
        // that is.
        wire up = a_m2 ^ b_m2;

        always_ff @(posedge clk) begin
            if (rst)
                count[i] <= 8'd0;
            else if (wr_test)
                // JOYTEST loads every counter. Port 0 takes the low
                // byte for X and the high byte for Y, same as the read.
                count[i] <= (i == 0 || i == 2) ? din[7:0] : din[15:8];
            else if (edge_a)
                count[i] <= up ? count[i] + 8'd1 : count[i] - 8'd1;
        end
    end

    always_comb begin
        if (sel_joy0)
            dout = {count[1], count[0]};
        else if (sel_joy1)
            dout = {count[3], count[2]};
        else
            dout = 16'h0000;
    end

    assign dout_oe = sel_joy0 | sel_joy1;

endmodule

`default_nettype wire
