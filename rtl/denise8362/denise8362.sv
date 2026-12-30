// denise8362.sv - Denise: the display encoder.
//
// A pixel pipeline with five blocks in it. Bitplane data and sprite data
// come in from Agnus, a colour comes out.
//
//   denise_bitplanes   six shifters, BPLCON1 scroll, playfield assembly
//   denise_sprites     eight sprites, arming, attach
//   denise_priority    who is in front: BPLCON2
//   denise_collision   CLXCON/CLXDAT
//   denise_colortable  32 colour registers, HAM, EHB
//   denise_mouse       JOY0DAT/JOY1DAT quadrature counters
//
// The pipeline is: planes and sprites -> priority -> a 6-bit colour
// index -> the colour table -> 12-bit RGB. Collision watches the same
// planes and sprites but sits to one side of the path.
//
// EHB AND HAM ARE MUTUALLY EXCLUSIVE AND BOTH NEED SIX PLANES. EHB is
// "six bitplanes, not HAM, not dual playfield"; HAM is HOMOD with six
// planes. Deriving those conditions here rather than in the colour
// table keeps the mode decoding in one place, which is where BPLCON0
// is read.
//
// NOT HERE: the beam counters, the display window, and every DMA
// pointer. Agnus owns all of those. Denise is told when a pixel is due
// (`pix_en`), where the beam is (`hpos`, for the sprite comparison) and
// when a line starts (`line_start`, which resets HAM's hold register).
//
// NO PIN WRAPPER YET: Denise's interface is the RGA bus plus a shared
// 16-bit data bus and the analogue RGB outputs, so it needs Agnus's
// side settled first.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise8362 #(
    // 0 = OCS Denise (8362), 1 = ECS Super Denise (8373): the
    // identification, BPLCON3's border bits, KILLEHB and SHRES. See
    // denise_super.sv, which is that part.
    parameter int ECS = 0,

    // 0 = six bitplanes and 32 colours of 12 bits; 1 = AGA (Lisa):
    // eight bitplanes, 256 colours of 24 bits, HAM8, BPLCON4. See
    // denise_lisa.sv.
    parameter int AGA = 0
) (
    input  var logic        clk,
    input  var logic        rst,

    // ---- chipset register bus (RGA bits 8..1 from Agnus) ----
    input  var logic [8:1]  addr,
    input  var logic        we,
    input  var logic [15:0] din,
    // The upper half of a 32-bit write and the pin that says the bus
    // is that wide. Lisa's only; an 8362 and an 8373 have sixteen data
    // pins and `wide` is tied low for them.
    input  var logic [15:0] din_hi,
    input  var logic        wide,
    output var logic [15:0] dout,
    // WHETHER THIS CHIP IS ANSWERING. The read bus is an OR of blocks
    // that return zero for an address that is not theirs, and CLXDAT
    // reads zero whenever nothing collided -- so `dout` cannot tell
    // "my register, reading zero" from "not mine", and only the first
    // may drive the chip bus. The pad layer needs the difference; see
    // doc/pads.md.
    output var logic        dout_oe,

    // ---- timing, from Agnus ----
    input  var logic        pix_en,      // one pulse per pixel
    // One pulse per SUPER-HIRES pixel, eight a colour clock: the rate a
    // sprite FASTER than the playfield shifts at (AGA's SPRES on a lower
    // resolution screen). A part with no SPRES ties it to pix_en.
    input  var logic        fast_en,
    input  var logic [8:0]  hpos,        // the beam's horizontal position
    input  var logic        line_start,  // start of a scanline

    // The display window, from Agnus. Outside it is the border.
    input  var logic        window,

    // ---- controller ports ----
    input  var logic [3:0]  quad_a,
    input  var logic [3:0]  quad_b,

    // ---- video out ----
    output var logic [11:0] rgb,         // 4 bits each of R, G, B

    // ---- what the rest of the machine needs to know ----
    output var logic [15:0] bplcon0_out,
    output var logic        hires,

    // ECS. SHRES asks the pixel clock for four pixels per colour clock
    // instead of two; blank asks the pad layer for black rather than a
    // colour. Both read zero on an OCS part.
    output var logic        shres,
    output var logic        blank,

    // AGA. The 24-bit colour is what Lisa's pins carry; `rgb` above is
    // the top nibble of each component, which is what an OCS or ECS
    // part has and what every earlier testbench checks.
    output var logic [23:0] rgb24,
    output var logic [1:0]  spres,       // AGA: the sprite pixel rate

    // ---- genlock, ECS and later ----
    //
    // /ZD is Super Denise's one extra pin and the whole point of
    // genlock: it tells external video hardware when the Amiga is
    // showing BACKGROUND, so another picture can be keyed through
    // there. BPLCON3's three remaining bits say what it carries.
    output var logic        zd,
    input  var logic        ext_blank,   // an external source's blanking

    // ---- the colour burst ----
    //
    // BURST* is pin 18 of the DIP-48 and 58 of Lisa's PLCC-84: every
    // Denise has it, and it is the COLOUR burst -- the reference a
    // composite receiver phase-locks its subcarrier oscillator to, on
    // the back porch of every line. See denise_burst.sv, which is
    // shared with Lisa.
    //
    // `vsync` comes in as a signal rather than off a pin, which is the
    // same arrangement as `hpos` and `window`: this chip is given the
    // beam's state by Agnus and does not derive it. The 8362's /CSYNC
    // pin (32) is an input and is a recorded gap for that reason --
    // there is nothing in here that wants to be told the sync it is
    // already given.
    input  var logic        vsync,
    output var logic        burst
);

    localparam int PLANES = (AGA != 0) ? 8 : 6;

    logic [PLANES-1:0] planes;
    logic [3:0]  pf1, pf2;
    logic [3:0]  bpu;
    logic        homod, dblpf;
    logic [15:0] sprdat;
    logic [3:0]  attach;
    logic [7:0]  spr_active;
    logic [7:0]  index;
    logic        idx_spr;
    logic [7:0]  idx_pf;
    logic [15:0] dout_collision, dout_mouse, dout_colour;
    logic        oe_collision, oe_mouse, oe_colour;
    logic        killehb, rdram;

    denise_bitplanes #(.PLANES(PLANES)) u_bpl (
        .wide(wide & (AGA != 0)), .din_hi(din_hi),
        .clk(clk), .rst(rst),
        .addr(addr), .we(we), .din(din),
        .pix_en(pix_en), .hpos(hpos), .line_start(line_start),
        .planes(planes), .pf1(pf1), .pf2(pf2),
        .bpu(bpu), .hires(hires), .homod(homod), .dblpf(dblpf),
        .bplcon0_out(bplcon0_out)
    );

    // The sprite pixel enable and the lores pixel boundary: see SPRES
    // below, where they are made.
    logic spr_en, spr_lo_en, spr_lo_end;

    // 64-bit shifters on AGA, where FMODE can make a sprite fetch
    // four words; sixteen on every earlier part, which has no FMODE.
    // HDELAY 1: a sprite shows one lores pixel right of the window and
    // playfield position with its number (a real A4000; see the module).
    denise_sprites #(.WIDTH((AGA != 0) ? 64 : 16), .HDELAY(1)) u_spr (
        .clk(clk), .rst(rst),
        .addr(addr), .we(we), .din(din),
        .pix_en(spr_en), .lo_en(spr_lo_en), .lo_end(spr_lo_end), .hpos(hpos),
        .sprdat(sprdat), .attach(attach), .active(spr_active)
    );

    // NOTHING IS SHOWN ON A LINE UNTIL ITS FIRST BPL1DAT WRITE: the
    // playfield and the sprites both wait for it, and it lasts to the end
    // of the line (WinUAE bpl1dat_enable_sprites and the playfield's
    // bpl1dat_trigger; minimig's display_ena, "sprites are visible between
    // first write to BPL1DAT and end of scanline"). BRDSPRT still lets
    // sprites into the border. Without it, a sprite on a line with no
    // bitplane DMA -- a parked one, or a gap in the fetch -- was shown.
    localparam logic [8:0] A_BPL1DAT = 9'h110;
    logic bpl_on;
    always_ff @(posedge clk) begin
        if (rst || line_start)               bpl_on <= 1'b0;
        else if (we && addr == A_BPL1DAT[8:1]) bpl_on <= 1'b1;
    end

    denise_priority #(.PLANES(PLANES)) u_pri (
        .clk(clk), .rst(rst),
        .addr(addr), .we(we), .din(din),
        .planes(planes), .pf1(pf1), .pf2(pf2), .dblpf(dblpf),
        .sprdat(sprdat), .attach(attach),
        .pf_ena(win_pix & bpl_on), .spr_ena((win_pix & bpl_on) | brdsprt),
        .pf2of(pf2of), .bplam(bplam),
        .esprm(esprm), .osprm(osprm),
        .index(index), .killehb(killehb), .rdram(rdram),
        .spr_sel(idx_spr), .pf_idx(idx_pf)
    );

    // Collision detection is over six planes up to ECS and eight on
    // AGA, where CLXCON2 carries the two extra planes' enable and match
    // bits.
    denise_collision #(.PLANES(PLANES)) u_clx (
        .clk(clk), .rst(rst),
        .addr(addr), .we(we), .din(din), .dout(dout_collision),
        .dout_oe(oe_collision),
        // Only what is inside the window after the line's first BPL1DAT
        // collides, bitplanes and sprites alike (WinUAE counts bitplane
        // collisions only under denise_hdiw and bpl1dat_trigger). A
        // parked sprite over a hidden fetched word reported a hit. BRDSPRT
        // shows sprites in the border but does NOT make them collide
        // there: a real A4000 (acct diw.brdsprt.on) gives no sprite
        // collision left of the window with BRDSPRT set.
        .pix_en(pix_en),
        .planes(planes & {PLANES{win_pix & bpl_on}}),
        .spr_active(spr_active & {8{win_pix & bpl_on}}),
        .dblpf(dblpf)
    );

    // ---- the mode decode -------------------------------------------------
    //
    // Both of these need six bitplanes. HAM additionally needs HOMOD;
    // EHB is what six planes mean when HAM and dual playfield are both
    // off, which is why it has no enable bit of its own.
    // HAM needs six planes, or eight on AGA -- and the two are decoded
    // differently, which is what `ham8` says.
    wire six_planes   = (bpu == 4'd6);
    wire eight_planes = (bpu == 4'd8) & (AGA != 0);
    wire ham_mode     = (six_planes | eight_planes) & homod;
    wire ham8_mode    = eight_planes & homod;

    // KILLEHB (BPLCON2 bit 9, ECS) turns extra-half-brite off, which is
    // the only way to get a plain 6-plane screen without it: EHB has no
    // enable bit of its own, so before Super Denise six planes ALWAYS
    // meant EHB unless HAM or dual playfield was on.
    wire ehb_mode   = six_planes & ~homod & ~dblpf
                    & ~(killehb & (ECS != 0));

    denise_colortable #(.AGA(AGA)) u_col (
        .clk(clk), .rst(rst),
        .addr(addr), .we(we), .din(din),
        .pix_en(pix_en), .index(index), .spr_sel(idx_spr), .pf_idx(idx_pf),
        .ham(ham_mode), .ham8(ham8_mode),
        .ehb(ehb_mode), .line_start(line_start),
        .bank(bank), .loct(loct), .rdram(rdram),
        .rgb(rgb), .rgb24(rgb24), .dout(dout_colour),
        .dout_oe(oe_colour)
    );

    denise_mouse u_mouse (
        .clk(clk), .rst(rst),
        .addr(addr), .we(we), .din(din), .dout(dout_mouse),
        .dout_oe(oe_mouse),
        .quad_a(quad_a), .quad_b(quad_b)
    );

    // ---- the ECS additions -------------------------------------------------
    //
    // BPLCON3 at $106 holds them, and ECSENA -- BPLCON0 bit 0 -- gates
    // every one. That is deliberate in the real chip: an ECS machine
    // running OCS software must behave like an OCS machine, and OCS
    // software leaves BPLCON0 bit 0 clear.
    localparam logic [8:0] A_BPLCON3  = 9'h106;
    localparam logic [8:0] A_DENISEID = 9'h07C;

    logic [15:0] bplcon3;

    always_ff @(posedge clk) begin
        if (rst)
            bplcon3 <= 16'h0C00;         // the documented reset value
        else if (we && addr == A_BPLCON3[8:1] && ECS != 0)
            bplcon3 <= din;
    end

    wire ecsena   = bplcon0_out[0] & (ECS != 0);
    wire brdrblnk = bplcon3[5] & ecsena;   // border black, not colour 0
    wire brdntran = bplcon3[4] & ecsena;   // the border is NOT background
    wire zdclken  = bplcon3[2] & ecsena;   // /ZD carries a clock
    wire brdsprt  = bplcon3[1] & ecsena;   // sprites in the border
    wire extblken = bplcon3[0] & ecsena;   // /ZD carries the blanking

    assign shres = bplcon0_out[6] & (ECS != 0);

    // ---- the AGA additions ---------------------------------------------------
    //
    // BPLCON3 carries the colour bank and the 12-bit/24-bit select as
    // well as the border bits; BPLCON4 at $10C is new.
    //
    //   BPLCON3  15..13 BANK, 12..10 PF2OF, 9 LOCT
    //   BPLCON4  15..8  BPLAM, 7..4 ESPRM, 3..0 OSPRM
    localparam logic [8:0] A_BPLCON4 = 9'h10C;

    logic [15:0] bplcon4;

    always_ff @(posedge clk) begin
        if (rst)
            bplcon4 <= 16'h0011;         // the documented reset value
        else if (we && addr == A_BPLCON4[8:1] && AGA != 0)
            bplcon4 <= din;
    end

    wire [2:0] bank  = (AGA != 0) ? bplcon3[15:13] : 3'd0;
    wire [2:0] pf2of = (AGA != 0) ? bplcon3[12:10] : 3'd0;
    wire       loct  = (AGA != 0) ? bplcon3[9]     : 1'b0;
    wire [7:0] bplam = (AGA != 0) ? bplcon4[15:8]  : 8'h00;

    // The sprites' palette offsets. One each for the even and the odd
    // sprite of a pair, and they are the HIGH NIBBLE of a sprite's
    // colour index -- so AGA's sprites can use any block of sixteen
    // colours instead of 16..31. A value of 1 IS 16..31, which is why
    // BPLCON4 resets to $0011 and why a part without BPLCON4 drives
    // ones here.
    wire [3:0] esprm = (AGA != 0) ? bplcon4[7:4] : 4'd1;
    wire [3:0] osprm = (AGA != 0) ? bplcon4[3:0] : 4'd1;

    // SPRES, the sprite resolution: 00 follows the bitplanes, 01 is
    // lores, 10 hires and 11 super-hires. Reported rather than acted
    // on, for the same reason as SHRES -- the pixel rate comes from
    // outside this chip.
    assign spres = (AGA != 0) ? bplcon3[7:6] : 2'd0;

    // A SPRITE IS LORES WHATEVER THE PLAYFIELD IS: sixteen 140 ns pixels
    // on every part, and on AGA unless SPRES says otherwise (00 is the
    // ECS behaviour: lores, or hires on a super-hires screen). Shifting the
    // sprites on the playfield's pixel enable drew them half as wide on
    // a hires screen and a quarter on super-hires -- Lemmings' 32-pixel
    // pointer, two attached pairs side by side, came out as two 8-pixel
    // halves with a gap between them. So the playfield's enable is
    // divided down: count its pulses within each colour clock (hpos
    // steps once a clock) and keep one in `ratio`.
    wire [1:0] pf_res  = shres ? 2'd3 : hires ? 2'd2 : 2'd1;   // as SPRES codes
    wire [1:0] spr_res = (spres != 2'd0) ? spres : (shres ? 2'd2 : 2'd1);
    // pulses a clock: lores 2, hires 4, super-hires 8; the ratio is the
    // playfield's over the sprites', and a sprite faster than the
    // playfield (which no mode asks for) runs at the playfield's rate.
    wire [1:0] sh = (pf_res > spr_res) ? 2'(pf_res - spr_res) : 2'd0;
    // When sprites run slower than the playfield, the playfield pulses of
    // each colour clock are counted (spr_k) and every `1 << sh`th is a
    // sprite pixel -- see "A SPRITE PIXEL STARTS ON THE LORES GRID" below.
    // At the playfield's own rate nothing changes.
    logic [8:0] spr_hq;
    logic [2:0] spr_k;
    wire        spr_new = (hpos != spr_hq);
    always_ff @(posedge clk) begin
        if (rst) begin
            spr_hq <= '0;
            spr_k  <= 3'd0;
        end else if (spr_new) begin
            spr_hq <= hpos;
            spr_k  <= pix_en ? 3'd1 : 3'd0;
        end else if (pix_en) begin
            spr_k  <= spr_k + 3'd1;
        end
    end
    // A SPRITE FASTER THAN THE PLAYFIELD -- what AGA Intuition asks for
    // when it puts a hires or super-hires pointer on a lores screen -- is
    // counted out of fast_en the same way: the clock itself, then every
    // (8 >> its resolution)th super-hires pulse. It used to be clamped to
    // the playfield's rate, which drew such a pointer two or four times as
    // wide as it is.
    logic [2:0] fk;
    wire  [2:0] fkk = spr_new ? 3'd0 : fk;
    always_ff @(posedge clk) begin
        if (rst)          fk <= 3'd0;
        else if (spr_new) fk <= fast_en ? 3'd1 : 3'd0;
        else if (fast_en) fk <= fk + 3'd1;
    end
    wire [1:0] fsh = 2'(2'd3 - spr_res);          // log2 pulses per sprite pixel
    wire       fast_spr_en = spr_new | (fast_en & (fkk != 3'd0)
                                        & ((fkk & ((3'd1 << fsh) - 3'd1)) == 3'd0));

    // A SPRITE PIXEL STARTS ON THE LORES GRID. The last playfield pulse
    // of a colour clock is a lores pixel boundary, so counting a clock's
    // pulses from 1, every (1 << sh)th is one: pulses 2 and 4 of a hires
    // clock, 4 and 8 of a super-hires one. Shifting on the clock hpos
    // changes as well (spr_new), as this did, put an extra step one master
    // clock after the boundary: on the A4000 build a one-pixel sprite on a
    // hires screen was one hires pixel wide at an odd HSTART and three at
    // an even one, and the collision search found the hires playfield a
    // lores pixel left of where it is (acct's collide.hires).
    wire [3:0] pf_idx = 4'(spr_new ? 3'd0 : spr_k) + 4'd1;     // this pulse's number
    assign spr_en = (spr_res > pf_res) ? fast_spr_en
                  : (sh == 2'd0) ? pix_en
                  : pix_en & ((pf_idx & ((4'd1 << sh) - 4'd1)) == 4'd0);

    // ---- THE HORIZONTAL WINDOW, AT PIXEL RESOLUTION --------------------
    //
    // DIWSTRT, DIWSTOP and (ECS) DIWHIGH are Denise's registers too: the
    // horizontal fields are in lores pixels and the beam counter Agnus
    // sends is in colour clocks, two lores pixels each. `window` from
    // Agnus covers every colour clock holding a window pixel, so it is a
    // superset by up to a pixel at each edge; the pixel is decided here,
    // the way a sprite's HSTART is -- even, on the clock hpos reaches
    // it; odd, on the next lores pixel. So a sprite parked at
    // HSTART = DIWSTOP starts on the pixel the window closes on and is
    // never seen, which is what software parking sprites relies on. The
    // window used to be whole colour clocks, one lores pixel right of
    // where it belongs: Pinball Illusions' parked sprites showed as a
    // dashed column at the right edge.
    localparam logic [8:0] A_DIWSTRT = 9'h08E;
    localparam logic [8:0] A_DIWSTOP = 9'h090;
    localparam logic [8:0] A_DIWHIGH = 9'h1E4;   // ECS
    logic [8:0] dw_start, dw_stop;
    always_ff @(posedge clk) begin
        if (rst) begin
            dw_start <= 9'h000;
            dw_stop  <= 9'h100;
        end else if (we) begin
            // Writing either register restores the OCS ninth bit, as on
            // Agnus: DIWHIGH is optional and software that never writes
            // it gets the OCS window.
            if (addr == A_DIWSTRT[8:1]) dw_start <= {1'b0, din[7:0]};
            if (addr == A_DIWSTOP[8:1]) dw_stop  <= {1'b1, din[7:0]};
            if (ECS != 0 && addr == A_DIWHIGH[8:1]) begin
                dw_start[8] <= din[5];
                dw_stop[8]  <= din[13];
            end
        end
    end
    // A lores pixel enable, made the way spr_en is: the clock itself
    // and then every (pulses a clock / 2)th playfield pulse.
    wire [1:0] lo_sh = 2'(pf_res - 2'd1);
    wire       lo_en = (lo_sh == 2'd0) ? pix_en
                     : pix_en & ((pf_idx & ((4'd1 << lo_sh) - 4'd1)) == 4'd0);
    assign spr_lo_en = lo_en;
    // WHICH PIXEL IS ON SCREEN. A sprite at an even HSTART starts on the
    // edge that ends the clock's first cycle (spr_new), and one at an odd
    // HSTART on the next lores pixel; so after the spr_new edge the
    // clock's first lores pixel is showing and after its next lores
    // pixel, the second. spr_hq and h2 both change on those edges and
    // together name the pixel showing -- including during spr_new
    // itself, when hpos has already moved on but the previous clock's
    // second pixel is still out.
    logic h2;
    always_ff @(posedge clk) begin
        if (rst)          h2 <= 1'b0;
        else if (spr_new) h2 <= 1'b0;
        else if (lo_en)   h2 <= 1'b1;
    end
    // The clock's second lores boundary, its last: an even HSTART's start.
    // Not for a sprite faster than the playfield, whose pixels are
    // counted from the clock hpos changes on (fast_spr_en) and start
    // there.
    assign spr_lo_end = lo_en & h2 & ~spr_new & ~(spr_res > pf_res);
    // An ODD edge falls inside a colour clock: the opening clock's first
    // pixel and the closing clock's second are not in the window. And in
    // the spr_new cycle of the opening clock Agnus already says "in"
    // while the pixel before the window is still showing.
    wire h_kill = (dw_start[0] && spr_hq == {1'b0, dw_start[8:1]} && !h2)
                | (spr_new     && hpos   == {1'b0, dw_start[8:1]})
                | (dw_stop[0]  && spr_hq == {1'b0, dw_stop[8:1]}  &&  h2);
    wire win_pix = window & ~h_kill;

    // BRDRBLNK blanks the border instead of filling it with COLOR00 --
    // which is what a Workbench screen on an A600 looks like, and what
    // genlock needs. The colour table still produces colour 0; the
    // blank is a separate output, because on the real chip it is the
    // /ZD pin's business and not a colour.
    assign blank = (brdrblnk & ~win_pix) | ext_blanked;

    // ---- /ZD, and what it carries ---------------------------------------------
    //
    // The default is ZERO DETECT: the pin is asserted where the Amiga
    // is showing background -- colour 0 -- so genlock hardware can key
    // another picture through. The border counts as background, which
    // is what lets an external source fill it, and BRDNTRAN is the bit
    // that says it does not.
    //
    // UNVERIFIED, and this is the honest state of it: that /ZD's three
    // modes are zero-detect, a clock (ZDCLKEN) and the blanking
    // (EXTBLKEN) is INFERRED from the bits' names and from what a
    // genlock needs. The Hardware Reference Manual does not describe
    // them, and minimig declares all three and acts on none, with a
    // comment that reads "zd pin ??". What is certain is that the pin
    // exists, that these three bits select what it does, and that the
    // default is zero detect; the rest is named here so that the next
    // person knows what to check rather than having to guess what was
    // meant.
    wire background = (index == 8'd0);

    wire zd_zero = win_pix ? background : ~brdntran;

    assign zd = (ECS == 0) ? 1'b0
              : zdclken    ? pix_en        // a clock for the genlock
              : extblken   ? blank         // the blanking, programmable
                           : zd_zero;      // zero detect, the default

    // EXTBLKEN also lets an external source blank the display, which is
    // the other half of keying two pictures together: the source says
    // "mine here" and the Amiga's output goes away.
    wire ext_blanked = extblken & ext_blank;

    // Only collision, the mouse counters and -- on Super Denise -- the
    // identification are readable; everything else is write-only. They
    // answer disjoint addresses, so the OR is a mux -- tb_denise8362
    // checks that rather than assuming.
    //
    // DENISEID reads $FFFC on Super Denise and $00F8 on Lisa. There is
    // no such register on OCS Denise at all: a read gets whatever the
    // bus happens to be holding, which on a real machine is $FFFF. This
    // core answers zero there and leaves the floating value to the pad
    // layer, which is the only place that can honestly produce one.
    // DENISEID: $00F8 on Lisa, $FFFC on Super Denise. Software tells
    // the two apart by it, and an AGA program that read $FFFC would
    // decide it was on an ECS machine and offer none of the AGA modes.
    wire [15:0] dout_id =
        (AGA != 0 && addr == A_DENISEID[8:1]) ? 16'h00F8 :
        (ECS != 0 && addr == A_DENISEID[8:1]) ? 16'hFFFC : 16'h0000;

    assign dout = dout_collision | dout_mouse | dout_id | dout_colour;

    // The identification is the one answer decided here rather than in
    // a block, and it is also the one that an OCS part must NOT give:
    // there is no such register on an 8362, so the bus is left alone
    // and whatever was last on it is what software reads. That is the
    // behaviour ECS detection depends on -- a core that answered zero
    // there would read as "some chip, not Super Denise", which is the
    // right answer for the wrong reason and stops being right the
    // moment somebody checks for $FFFF.
    wire oe_id = (ECS != 0 || AGA != 0) && (addr == A_DENISEID[8:1]);

    assign dout_oe = oe_collision | oe_mouse | oe_id | oe_colour;

    denise_burst u_burst (
        .clk        (clk),
        .rst        (rst),
        .pix_en     (pix_en),
        .line_start (line_start),
        .vsync      (vsync),
        .burst      (burst)
    );

endmodule

`default_nettype wire
