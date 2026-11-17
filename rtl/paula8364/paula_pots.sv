// paula_pots.sv - POTGO, the four paddle counters, and the two extra
// button inputs on each controller port.
//
// Each controller port has two "pot" pins. Paula can drive them as plain
// outputs, read them as plain inputs, or -- the thing they are named for
// -- time how long each takes to charge an external capacitor, which is
// how an analogue paddle reports its position.
//
// In practice almost nothing used paddles and almost everything uses
// these as the extra mouse buttons: on a standard Amiga mouse the RIGHT
// button is on port 0's Y pin and the MIDDLE button is on port 0's X
// pin, read through POTGOR. (The LEFT button is not here at all -- it
// goes to CIA-A PA6.) So the plain-input path matters far more than the
// counters, and it is the one software hits every time it looks at the
// mouse.
//
// REGISTERS
//
//   $012 POT0DAT  read   port 0 counters: high byte Y, low byte X
//   $014 POT1DAT  read   port 1 counters
//   $016 POTGOR   read   pin states and the output enables
//   $034 POTGO    write  output enables, output data, and START
//
// POTGO / POTGOR bit layout. The pairs run from bit 8 upwards, port 0
// then port 1, X then Y:
//
//   15 OUTRY  14 DATRY   port 1 Y
//   13 OUTRX  12 DATRX   port 1 X
//   11 OUTLY  10 DATLY   port 0 Y
//    9 OUTLX   8 DATLX   port 0 X
//    0 START   restart all four counters
//
// On a POTGOR read the OUT bits read back what was written and the DAT
// bits read the PINS -- not the output register. That distinction is the
// whole point for the mouse buttons, which are inputs pulled low by a
// switch.
//
// UNVERIFIED: the counters here increment once per scanline while their
// pin reads low and saturate at 255. The per-scanline rate is the
// documented behaviour (it is why a full-scale reading takes most of a
// frame), but whether the real counters saturate or wrap has not been
// confirmed; saturating is the choice that cannot make a paddle at one
// extreme read as the other.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module paula_pots (
    input  var logic        clk,
    input  var logic        rst,

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    output var logic        dout_oe,     // this block is answering

    input  var logic        hsync_tick,  // one pulse per scanline

    // Pins, ordered {RY, RX, LY, LX} -- port 1 Y, port 1 X, port 0 Y,
    // port 0 X -- which is the order their bit pairs appear in POTGO.
    input  var logic [3:0]  pot_in,
    output var logic [3:0]  pot_out,
    output var logic [3:0]  pot_oe
);

    localparam logic [8:0] A_POT0DAT = 9'h012;
    localparam logic [8:0] A_POT1DAT = 9'h014;
    localparam logic [8:0] A_POTGOR  = 9'h016;
    localparam logic [8:0] A_POTGO   = 9'h034;

    wire sel_pot0 = (addr == A_POT0DAT[8:1]);
    wire sel_pot1 = (addr == A_POT1DAT[8:1]);
    wire sel_gor  = (addr == A_POTGOR[8:1]);
    wire wr_go    = we & (addr == A_POTGO[8:1]);

    // Only bits 15..8 of POTGO are stored: bits 7..1 do not exist on the
    // chip and bit 0 (START) is a strobe. potgo_hi[n] is POTGO bit n+8.
    logic [7:0]  potgo_hi;
    logic [7:0]  count [4];      // {RY, RX, LY, LX}
    logic [3:0]  pin_q;          // pins, sampled per scanline

    // ---- POTGO ----------------------------------------------------------
    //
    // START (bit 0) is a strobe and is not stored, so it reads back 0.
    always_ff @(posedge clk) begin
        if (rst)
            potgo_hi <= 8'd0;
        else if (wr_go)
            potgo_hi <= din[15:8];
    end

    // START acts on the write cycle itself rather than being registered
    // for the next one. Registered, it could land on the same clock as a
    // scanline tick, and the counter clear takes priority -- so that
    // line's count was swallowed and every reading came out one low.
    // Bus writes and scanline ticks are independent events, so there is
    // no reason to delay this one into a collision with the other.
    wire start = wr_go & din[0];

    // Pairs: index 0 = LX (bits 9/8), 1 = LY (11/10), 2 = RX (13/12),
    // 3 = RY (15/14).
    for (genvar i = 0; i < 4; i++) begin : g_pin
        assign pot_oe[i]  = potgo_hi[1 + 2*i];
        assign pot_out[i] = potgo_hi[2*i];
    end

    // ---- the counters ----------------------------------------------------
    //
    // Sampled once per scanline, which is also the rate they count at.
    always_ff @(posedge clk) begin
        if (rst)
            pin_q <= 4'b1111;
        else if (hsync_tick)
            pin_q <= pot_in;
    end

    for (genvar i = 0; i < 4; i++) begin : g_count
        always_ff @(posedge clk) begin
            if (rst)
                count[i] <= 8'd0;
            else if (start)
                count[i] <= 8'd0;
            else if (hsync_tick && !pot_in[i] && !pot_oe[i]
                     && count[i] != 8'hFF)
                count[i] <= count[i] + 8'd1;
        end
    end

    // ---- reads -------------------------------------------------------------
    always_comb begin
        if (sel_pot0)
            dout = {count[1], count[0]};        // Y high, X low
        else if (sel_pot1)
            dout = {count[3], count[2]};
        else if (sel_gor)
            // OUT bits read back; DAT bits read the pins.
            dout = {potgo_hi[7], pin_q[3], potgo_hi[5], pin_q[2],
                    potgo_hi[3], pin_q[1], potgo_hi[1], pin_q[0],
                    8'h00};
        else
            dout = 16'h0000;
    end

    assign dout_oe = sel_pot0 | sel_pot1 | sel_gor;

endmodule

`default_nettype wire
