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

// THE WIDE SPRITE FETCH (FMODE 3..2). An AGA sprite is still sixteen
// sprite-pixels wide, but at the super-hires pixel rate each is a
// quarter the width -- so covering the same screen distance takes four
// times the data, which is what the wide fetch supplies. Alice sends
// the extra words as SUCCESSIVE WRITES to the same register, exactly
// as it does for a wide bitplane fetch, and this module assembles
// them: see rtl/denise8362/denise_bitplanes.sv for the other instance
// of the same mechanism.
//
// `WIDTH` is the widest a build supports: 16 on OCS and ECS, where
// there is no FMODE at all, and 64 on AGA. `wide` says how many words
// a fetch actually is, and a sprite shown at that width shows that
// many pixels.
module denise_sprites #(
    parameter int WIDTH = 16,
    // LORES PIXELS BETWEEN HSTART AND WHERE THE SPRITE IS SHOWN, against
    // the display window and the playfield. The HRM has a sprite and a
    // window edge with the same number at the same place; a real A4000
    // (Lisa, acct 10 Dec 2026) has the window's first pixel met by a
    // sprite at DIWSTRT's HSTART LESS ONE, and every playfield position
    // one lower than this core gave, both parities, so the sprite shows
    // one lores pixel right of its number. Measured on Lisa only; OCS
    // and ECS Denise are taken to be the same until a machine says not.
    // The chip (denise8362.sv) sets it; this block's own default and
    // testbench keep the sprite at the beam position it names.
    parameter int HDELAY = 0
) (
    input  var logic        clk,
    input  var logic        rst,

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,

    input  var logic        pix_en,      // a sprite pixel
    // A LORES PIXEL BOUNDARY, which is where a sprite at an odd HSTART
    // starts: half a colour clock in, whatever its own pixel rate. On a
    // super-hires screen a sprite pixel is hires, and starting it on the
    // next sprite pixel put an odd HSTART a quarter of a colour clock
    // right instead of half.
    input  var logic        lo_en,
    // THE LORES BOUNDARY THAT ENDS A COLOUR CLOCK, which is where a
    // sprite at an EVEN HSTART starts: the beam's new value arrives a
    // master clock later, and on a super-hires screen that clock is a
    // playfield pixel, so a sprite started on it was a super-hires pixel
    // late and its first pixel one short. Tied low, the start is taken
    // when hpos arrives, as before -- the same pixels wherever no
    // playfield pixel falls between the boundary and the new hpos.
    input  var logic        lo_end,
    input  var logic [8:0]  hpos,        // the beam's horizontal position

    output var logic [15:0] sprdat,      // 2 bits per sprite, 0..7
    output var logic [3:0]  attach,      // per PAIR: 1 = 16-colour mode
    output var logic [7:0]  active       // this sprite covers this pixel
);

    // FMODE is decoded HERE rather than passed in, which is the same
    // arrangement denise_bitplanes.sv uses for its own half of the
    // register: both halves of this chip see the register bus, so
    // plumbing a width through the parent would be a wire where a
    // decode already is.
    localparam logic [8:0] A_FMODE_S = 9'h1FC;

    logic [15:0] fmode_s;
    always_ff @(posedge clk) begin
        if (rst)
            fmode_s <= 16'd0;
        else if (we && addr == A_FMODE_S[8:1] && WIDTH > 16)
            fmode_s <= din;
    end

    // Bits 3..2: one, two or four words a DATA fetch. A build with
    // 16-bit shifters has no FMODE and is always one.
    logic [2:0] wide;
    always_comb begin
        if (WIDTH <= 16)
            wide = 3'd1;
        else begin
            unique case (fmode_s[3:2])
                2'b00: wide = 3'd1;
                2'b01: wide = 3'd2;
                2'b10: wide = 3'd2;
                2'b11: wide = 3'd4;
            endcase
        end
    end

    localparam logic [8:0] A_SPR0POS = 9'h140;

    // $140..$17F is the sprite block: addr[8:6] picks it out, addr[5:3]
    // is the sprite number and addr[2:1] the register within it.
    // addr[8:6] == 3'b101 is exactly $140..$17F. The sprite number is
    // addr[5:3] and the register within it addr[2:1], so all eight
    // sprites and all four registers decode with no spare combinations.
    wire       in_block = (addr[8:6] == A_SPR0POS[8:6]);
    wire [2:0] spr_n    = addr[5:3];
    wire [1:0] spr_r    = addr[2:1];

    // hpos one clock ago: a match is taken on the clock it changes.
    logic [8:0] hq;
    always_ff @(posedge clk) hq <= hpos;

    for (genvar n = 0; n < 8; n++) begin : g_spr
        logic [8:0]  hstart;
        logic [WIDTH-1:0] shift_a, shift_b;
        // THE HOLDING REGISTERS. DATA and DATB are written here, and an
        // HSTART match copies them into the shifters, which then empty
        // as they display. Writing straight into the shifters (as this
        // did) left nothing to show at a second match on the same line --
        // copper sprite reuse -- and made a CPU-written sprite (DMA off,
        // DATA written once) show on one line instead of every line.
        logic [WIDTH-1:0] hold_a, hold_b;
        // Words of this fetch assembled so far, per half.
        logic [2:0]       wc_a, wc_b;
        // Wide enough for 64 pixels on AGA, not just 16.
        logic [6:0]  count;     // 0 = idle, else pixels left + 1
        logic        armed;
        // HSTART's odd lores pixel: the match has happened and the
        // sprite starts on the NEXT pixel. See the comparison below.
        logic        pend;
        // Started at the boundary before hpos reached HSTART (lo_end):
        // the match when it does reach it is the same one.
        logic        early_q;
        // Where it is shown: HSTART and the delay above.
        wire [8:0]   hs = hstart + 9'(HDELAY);
        wire         early = armed && !pend && lo_end && !hs[0]
                             && (9'(hpos + 9'd1) == {1'b0, hs[8:1]});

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

        logic armed_q;
        always_ff @(posedge clk) armed_q <= !rst && armed;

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
                shift_a <= '0;
                shift_b <= '0;
                hold_a  <= '0;
                hold_b  <= '0;
                wc_a    <= 3'd0;
                wc_b    <= 3'd0;
                count   <= 7'd0;
                pend    <= 1'b0;
                early_q <= 1'b0;
            end else begin
                if (early)
                    early_q <= 1'b1;
                else if (hpos != hq)
                    early_q <= 1'b0;
                // ASSEMBLED FROM SUCCESSIVE WRITES, newest at the
                // bottom: the first word of a fetch is the leftmost
                // pixels, so it has to end up at the top of the
                // shifter by the time the last word arrives.
                if (wr_data) begin
                    hold_a  <= WIDTH'({hold_a, din});
                    wc_a    <= (wc_a + 3'd1 >= wide) ? 3'd0 : wc_a + 3'd1;
                end
                if (wr_datb) begin
                    hold_b  <= WIDTH'({hold_b, din});
                    wc_b    <= (wc_b + 3'd1 >= wide) ? 3'd0 : wc_b + 3'd1;
                end

                // THE BEAM ARRIVES. HSTART IS IN LORES PIXELS AND
                // `hpos` IS IN COLOUR CLOCKS -- two lores pixels each
                // -- so the comparison is against HSTART's upper eight
                // bits, which is exactly the byte SPRxPOS holds. The
                // ninth bit, the one in SPRxCTL, is the ODD LORES
                // PIXEL: it moves the sprite half a colour clock right,
                // which is one pixel at the lores rate and two at the
                // hires one, and it is why that bit is in a register at
                // all. Comparing the whole nine bits against a
                // colour-clock counter, which is what this did, put
                // every sprite at twice its programmed position and
                // made anything past lores pixel 454 unreachable.
                // The match is taken once, on the clock hpos arrives at
                // HSTART (or the sprite is armed while it is there) --
                // not on every clock of that colour clock -- and
                // a match while the shifter is still emptying restarts it
                // from the holding registers, as the hardware does.
                if (early) begin
                    count   <= 7'(wide) * 7'd16;
                    shift_a <= hold_a;
                    shift_b <= hold_b;
                end else if (armed && !pend && !early_q && (hpos != hq || !armed_q)
                    && hpos == {1'b0, hs[8:1]}) begin
                    if (hs[0])
                        // Half a clock later: the next lores pixel.
                        pend <= 1'b1;
                    else begin
                        count   <= 7'(wide) * 7'd16;
                        shift_a <= hold_a;
                        shift_b <= hold_b;
                    end
                end else if (pend && lo_en) begin
                    pend    <= 1'b0;
                    count   <= 7'(wide) * 7'd16;
                    shift_a <= hold_a;
                    shift_b <= hold_b;
                end else if (pix_en && count != 7'd0) begin
                    shift_a <= {shift_a[WIDTH-2:0], 1'b0};
                    shift_b <= {shift_b[WIDTH-2:0], 1'b0};
                    count   <= count - 7'd1;
                end
            end
        end

        // THE TAP FOLLOWS THE WIDTH ACTUALLY FETCHED, not the widest
        // the build supports. Words are assembled newest-at-the-bottom,
        // so after a fetch of `wide` words the first pixel sits at bit
        // `wide*16 - 1` -- which for a one-word fetch on a 64-bit build
        // is bit 15 and not bit 63. Tapping the top of the register
        // instead would show a 16-bit sprite as 48 blank pixels
        // followed by its data, which is what the first version of this
        // did and what Lisa's own testbench caught at once.
        // Sized to the register, so a 16-bit build indexes with four
        // bits and a 64-bit one with six.
        localparam int TW = (WIDTH > 1) ? $clog2(WIDTH) : 1;
        wire [TW-1:0] tap = TW'(7'(wide) * 7'd16 - 7'd1);

        assign sprdat[2*n]   = (count != 7'd0) ? shift_a[tap] : 1'b0;
        assign sprdat[2*n+1] = (count != 7'd0) ? shift_b[tap] : 1'b0;
        assign active[n]     = (count != 7'd0)
                             & (shift_a[tap] | shift_b[tap]);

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
