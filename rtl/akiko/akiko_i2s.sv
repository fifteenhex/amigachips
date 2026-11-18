// akiko_i2s.sv - the CD32's audio output, which is Akiko's.
//
// Four pins, and this is the part of the CD interface that needs no
// guessing at all, because the device on the other end is documented
// and it is not Commodore's:
//
//   DA_BCLK (59)    the bit clock
//   DA_LRCLK (79)   the word clock: which channel this word is
//   DA_DATA (82)    the samples
//   DA_C2PO (83)    the C2 pointer
//
// The CD32's key-components table gives U31 as an **LC78835**, a
// 16-bit audio DAC. DA_BCLK, DA_LRCLK and DA_DATA are its serial
// input, and that interface is I2S: data is clocked on BCLK, MSB
// first, one BCLK after the LRCLK transition, with LRCLK low for the
// left channel. The DAC's datasheet specifies that; Akiko only has to
// produce it.
//
// DA_C2PO IS THE INTERESTING PIN and it is the reason a CD player is
// not just a DAC. CD audio is protected by two layers of
// Reed-Solomon, and when the second fails the decoder cannot correct
// the sample -- it can only say so. That flag is the **C2 pointer**,
// and what a player does with it is interpolate: use the neighbouring
// samples instead of the broken one. A pointer that was dropped turns
// a scratched disc's faint tick into a full-scale click, because an
// uncorrected sample is not a small error, it is a random number.
//
// So the flag travels with its sample, one bit per word, and this core
// carries it as such rather than as a status bit software polls. By
// the time software had read a status register the sample would be
// three thousand samples downstream.
//
// WHAT IS NOT HERE. The source of the samples: that is the CD decoder,
// and whatever register or DMA path feeds it is in the map that is not
// published (see doc/akiko.md). This block takes a sample pair and a
// flag on a simple ready/valid handshake, and `sample_req` says when
// it wants the next one -- which is the join to the part that is
// missing, stated as an interface rather than invented as a register.
//
// AND THE CD AUDIO NEVER TOUCHES THE CPU, which the pinout is what
// proves: the samples go drive -> Akiko -> DAC, and _MUTE (93) is on
// the same package for the same reason. A recreation does not have to
// carry audio data through a register at all.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module akiko_i2s #(
    parameter int WIDTH   = 16,
    // Core clocks per half period of BCLK.
    parameter int CLK_DIV = 2
) (
    input  var logic              clk,
    input  var logic              rst,

    // ---- the samples, from wherever the decoder puts them ----
    input  var logic [WIDTH-1:0]  left,
    input  var logic [WIDTH-1:0]  right,
    input  var logic              c2,          // this PAIR is unrecoverable
    input  var logic              valid,
    output var logic              sample_req,  // one clk, asks for the next

    // ---- the DAC ----
    output var logic              da_bclk,
    output var logic              da_lrclk,
    output var logic              da_data,
    output var logic              da_c2po
);

    localparam int CNTW = (WIDTH > 1) ? $clog2(WIDTH) + 1 : 2;

    logic [15:0]       divcnt;
    logic              bclk_q;
    logic [CNTW-1:0]   bitcnt;
    logic              chan;          // 0 = left, 1 = right
    logic [WIDTH-1:0]  shift;
    logic [WIDTH-1:0]  right_hold;
    logic              c2_hold, c2_q;

    wire tick = (divcnt == 16'(CLK_DIV - 1));

    always_ff @(posedge clk) begin
        if (rst) begin
            divcnt     <= 16'd0;
            bclk_q     <= 1'b0;
            bitcnt     <= '0;
            chan       <= 1'b0;
            shift      <= '0;
            right_hold <= '0;
            c2_hold    <= 1'b0;
            c2_q       <= 1'b0;
            sample_req <= 1'b0;
        end else begin
            sample_req <= 1'b0;
            divcnt     <= tick ? 16'd0 : divcnt + 16'd1;

            if (tick) begin
                bclk_q <= ~bclk_q;

                // Everything moves on the FALLING edge of BCLK so that
                // the data is stable across the rising one, which is
                // the edge the DAC samples on. Shifting on the same
                // edge the receiver samples is the classic way to get
                // an interface that works on the bench and not in the
                // field.
                if (bclk_q) begin
                    if (bitcnt == CNTW'(WIDTH - 1)) begin
                        bitcnt <= '0;
                        chan   <= ~chan;
                        if (chan) begin
                            // A right channel just finished, so the
                            // pair is done: take the next one.
                            // `valid` gates BOTH channels and the
                            // flag, not just the left: a core that
                            // zeroed the left and kept loading the
                            // right would send silence down one
                            // channel and whatever was on the input
                            // down the other, which is a fault that
                            // sounds like a broken amplifier.
                            shift      <= valid ? left  : '0;
                            right_hold <= valid ? right : '0;
                            c2_hold    <= valid ? c2    : 1'b0;
                            c2_q       <= valid ? c2    : 1'b0;
                            sample_req <= 1'b1;
                        end else begin
                            // Left finished: the right half of the SAME
                            // pair follows, held since it arrived.
                            // Reading `right` again here would take the
                            // right channel of the NEXT pair and put
                            // the two channels one sample apart, which
                            // is an interchannel delay nobody would
                            // hear and every measurement would catch.
                            shift <= right_hold;
                            c2_q  <= c2_hold;
                        end
                    end else begin
                        bitcnt <= bitcnt + 1'b1;
                        shift  <= {shift[WIDTH-2:0], 1'b0};
                    end
                end
            end
        end
    end

    assign da_bclk  = bclk_q;
    // LRCLK is LOW for the left channel, which is what I2S means by
    // left-justified on a low word clock.
    assign da_lrclk = chan;
    assign da_data  = shift[WIDTH-1];
    // The flag belongs to the word being clocked out, not to the one
    // being fetched.
    assign da_c2po  = c2_q;

endmodule

`default_nettype wire
