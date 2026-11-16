// denise_sprites.sv - the eight sprites.
//
// Each sprite is 16 pixels wide and 2 bits deep, so three colours plus
// transparent. They are numbered 0..7 and come in PAIRS, which matters
// for both colour and priority:
//
//   sprites 0,1 -> colours 17..19      sprites 4,5 -> colours 25..27
//   sprites 2,3 -> colours 21..23      sprites 6,7 -> colours 29..31
//
// REGISTERS, per sprite n at $140 + 8n:
//
//   SPRnPOS   +0   15..8 VSTART high bits, 7..0 HSTART bits 8..1
//   SPRnCTL   +2   15..8 VSTOP high bits, 7 ATT, 2 VSTART bit 0,
//                  1 VSTOP bit 0, 0 HSTART bit 0
//   SPRnDATA  +4   the low bitplane
//   SPRnDATB  +6   the high bitplane
//
// ARMING. A sprite is ARMED by a write to SPRnDATA and DISARMED by a
// write to SPRnCTL. An armed sprite displays when the beam reaches
// HSTART; a disarmed one does not. That is the whole mechanism, and it
// is why the standard way to turn a sprite off is to write its control
// register. The vertical comparison is Agnus's job -- it decides which
// lines to fetch sprite data on -- so there is no VSTART compare here.
//
// ATTACH. The ODD sprite of a pair carries the ATT bit, and setting it
// joins the pair into one 16-colour sprite: the four bitplanes together
// index colours 16..31. The bit on the even sprite does nothing. Getting
// this backwards gives a 16-colour sprite that only works when software
// sets the bit on the wrong register -- which no software does.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_sprites (
    input  var logic        clk,
    input  var logic        rst,

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,

    input  var logic        pix_en,
    input  var logic [8:0]  hpos,        // the beam's horizontal position

    output var logic [15:0] sprdat,      // 2 bits per sprite, 0..7
    output var logic [3:0]  attach,      // per PAIR: 1 = 16-colour mode
    output var logic [7:0]  active       // this sprite covers this pixel
);

    localparam logic [8:0] A_SPR0POS = 9'h140;

    // $140..$17F is the sprite block: addr[8:6] picks it out, addr[5:3]
    // is the sprite number and addr[2:1] the register within it.
    // addr[8:6] == 3'b101 is exactly $140..$17F. The sprite number is
    // addr[5:3] and the register within it addr[2:1], so all eight
    // sprites and all four registers decode with no spare combinations.
    wire       in_block = (addr[8:6] == A_SPR0POS[8:6]);
    wire [2:0] spr_n    = addr[5:3];
    wire [1:0] spr_r    = addr[2:1];

    for (genvar n = 0; n < 8; n++) begin : g_spr
        logic [8:0]  hstart;
        logic [15:0] shift_a, shift_b;
        logic [4:0]  count;     // 0 = idle, else pixels left + 1
        logic        armed;

        wire sel   = we & in_block & (spr_n == n[2:0]);
        wire wr_pos  = sel & (spr_r == 2'd0);
        wire wr_ctl  = sel & (spr_r == 2'd1);
        wire wr_data = sel & (spr_r == 2'd2);
        wire wr_datb = sel & (spr_r == 2'd3);

        always_ff @(posedge clk) begin
            if (rst) begin
                hstart <= 9'd0;
            end else begin
                // HSTART is split: bits 8..1 in POS, bit 0 in CTL.
                if (wr_pos) hstart[8:1] <= din[7:0];
                if (wr_ctl) hstart[0]   <= din[0];
            end
        end

        // Armed by a write to DATA, disarmed by a write to CTL.
        always_ff @(posedge clk) begin
            if (rst)
                armed <= 1'b0;
            else if (wr_data)
                armed <= 1'b1;
            else if (wr_ctl)
                armed <= 1'b0;
        end

        always_ff @(posedge clk) begin
            if (rst) begin
                shift_a <= 16'd0;
                shift_b <= 16'd0;
                count   <= 5'd0;
            end else begin
                if (wr_data) shift_a <= din;
                if (wr_datb) shift_b <= din;

                if (armed && count == 5'd0 && hpos == hstart) begin
                    // The beam has arrived: display 16 pixels.
                    count <= 5'd16;
                end else if (pix_en && count != 5'd0) begin
                    shift_a <= {shift_a[14:0], 1'b0};
                    shift_b <= {shift_b[14:0], 1'b0};
                    count   <= count - 5'd1;
                end
            end
        end

        assign sprdat[2*n]   = (count != 5'd0) ? shift_a[15] : 1'b0;
        assign sprdat[2*n+1] = (count != 5'd0) ? shift_b[15] : 1'b0;
        assign active[n]     = (count != 5'd0)
                             & (shift_a[15] | shift_b[15]);

        // The ATT bit on the ODD sprite of a pair is the one that
        // counts; the even sprite's is not stored because it does
        // nothing on the real chip either.
        if (n % 2 == 1) begin : g_att
            logic att;
            always_ff @(posedge clk) begin
                if (rst)
                    att <= 1'b0;
                else if (wr_ctl)
                    att <= din[7];
            end
            assign attach[n/2] = att;
        end
    end

endmodule

`default_nettype wire
