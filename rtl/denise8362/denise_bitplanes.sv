// denise_bitplanes.sv - the six bitplane shifters, scroll, and playfield
// assembly.
//
// Agnus fetches one 16-bit word per bitplane per fetch cycle and writes
// them to BPL1DAT..BPL6DAT. Denise shifts all six out in lockstep, MSB
// first, one bit per pixel, and the bit taken from each plane becomes
// one bit of the pixel's colour index.
//
//   BPL1DAT..BPL6DAT   $110..$11A
//   BPLCON0            $100   bit 15 HIRES, bits 14..12 BPU, bit 11 HOMOD,
//                             bit 10 DBLPF
//   BPLCON1            $102   bits 7..4 PF2 scroll, bits 3..0 PF1 scroll
//
// WRITING BPL1DAT IS WHAT STARTS A LINE. Agnus writes the planes in
// order and BPL1DAT last; that write is the trigger that loads every
// shifter at once. A core that loaded each shifter as its own register
// was written would shear the planes apart by a few pixels each, which
// looks like colour fringing on vertical edges.
//
// SCROLL. BPLCON1 delays each playfield by 0..15 pixels so a display can
// be scrolled smoothly without re-fetching. Odd planes (1, 3, 5) take
// PF1's delay and even planes (2, 4, 6) take PF2's -- which only makes
// sense once you know about dual playfield mode, where the odd planes
// are one independent playfield and the even planes another.
//
// DUAL PLAYFIELD. With BPLCON0's DBLPF set, the odd planes form
// playfield 1 (a 3-bit index into colours 0..7) and the even planes form
// playfield 2 (a 3-bit index that selects colours 8..15, i.e. with 8
// added). Priority between them is BPLCON2's job, not this module's.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_bitplanes #(
    // The wide-fetch grid's phase against the beam; see A WIDE FETCH IS
    // SHOWN ON A FETCH BOUNDARY below. Measured, not documented.
    parameter int W_PHASE = 0,
    // 6 up to ECS, 8 on AGA (Lisa). The dual-playfield halves grow with
    // it: four planes each instead of three.
    parameter int PLANES = 6
) (
    input  var logic        clk,
    input  var logic        rst,

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,

    // THE UPPER HALF OF A 32-BIT WRITE, and whether this part has one.
    // Lisa's data bus is D0-D31 -- the A4000 Rev B schematic's sheet 10
    // gives it 32 data pins where Denise has 16 -- so AGA's wide fetch
    // is a wider PATH and not only more cycles per slot: a 64-bit FMODE
    // fetch is TWO writes to BPLxDAT on the real part where a 16-bit
    // bus needs four.
    //
    // `wide` is Lisa's WIDE pin (11). With it clear the part behaves
    // exactly as a 16-bit one, which is what an A1200 with a 16-bit
    // chip bus wants and what every OCS and ECS build is.
    input  var logic        wide,
    input  var logic [15:0] din_hi,

    input  var logic        pix_en,      // one pulse per pixel
    // The beam, in COLOUR CLOCKS as the sprite comparator has it (see
    // denise_sprites.sv): where a wide fetch's load happened, for the
    // alignment below (AGA only; an OCS/ECS part ignores it).
    input  var logic [8:0]  hpos,
    // The start of a scanline: puts every plane's word count back to the
    // first word of a unit (see THE COUNT IS FRAMED BY THE LINE).
    input  var logic        line_start,

    output var logic [PLANES-1:0] planes, // one bit per plane, this pixel
    output var logic [3:0]  pf1,         // playfield 1 index (odd planes)
    output var logic [3:0]  pf2,         // playfield 2 index (even planes)
    output var logic [3:0]  bpu,         // BPLCON0 bits 14..12, extended
    output var logic        hires,
    output var logic        homod,
    output var logic        dblpf,

    // BPLCON0 in full, for the bits that are not this block's business:
    // 9 COLOR (composite colour enable), 8 GAUD, 3 LPEN, 2 LACE,
    // 1 ERSY, 0 ECSENA. They belong to the chip level and to the video
    // output, not to the shifters.
    output var logic [15:0] bplcon0_out
);

    localparam logic [8:0] A_BPLCON0 = 9'h100;
    localparam logic [8:0] A_BPLCON1 = 9'h102;
    localparam logic [8:0] A_BPL1DAT = 9'h110;
    localparam logic [8:0] A_FMODE   = 9'h1FC;   // AGA only

    // THE SHIFTERS ARE 64 BITS WIDE ON AGA, and that is what FMODE is
    // about. Alice fetches 16, 32 or 64 bits of each plane per slot,
    // writes them to BPLxDAT as consecutive words, and Lisa assembles
    // them into one shifter load -- which is where AGA's bandwidth
    // comes from: eight planes at 640 pixels do not fit in a 16-bit
    // fetch per slot, and the slot table has no room for more slots.
    //
    // So a load is 16, 32 or 64 pixels of each plane, and the assembly
    // has to left-align what arrives: the FIRST word written is the
    // leftmost pixels, so with FMODE 0 the single word belongs at the
    // TOP of the shifter and not the bottom.
    localparam int SW = (PLANES >= 8) ? 64 : 16;

    wire wr_bplcon0 = we & (addr == A_BPLCON0[8:1]);
    wire wr_bplcon1 = we & (addr == A_BPLCON1[8:1]);
    wire wr_fmode   = we & (addr == A_FMODE[8:1]) & (PLANES >= 8);

    logic [15:0] bplcon0;
    logic [15:0] fmode;
    // OCS BPLCON1 has only the two 4-bit scroll fields in bits 7..0. AGA
    // widens each to eight bits in units of a super-hires pixel (35 ns):
    // PF1H = {bits 11..10, 3..0, 9..8}, PF2H = {15..14, 7..4, 13..12} --
    // the old field in the middle, two more significant bits above it
    // for the wide fetch's 64-pixel reach, two finer ones below. Software
    // that scrolls a 64-bit fetch (Deluxe Galaga's playfield, $CC55) sat
    // up to 48 lores pixels from where it asked while only the old field
    // was read.
    logic [15:0] bplcon1;

    always_ff @(posedge clk) begin
        if (rst) begin
            bplcon0 <= 16'd0;
            bplcon1 <= 16'd0;
            fmode   <= 16'd0;
        end else begin
            if (wr_bplcon0) bplcon0 <= din;
            if (wr_bplcon1) bplcon1 <= (PLANES >= 8) ? din : {8'd0, din[7:0]};
            // Both halves of the chipset see FMODE: Alice to decide how
            // much to fetch, Lisa to know how much is coming.
            if (wr_fmode)   fmode   <= din;
        end
    end

    assign bplcon0_out = bplcon0;

    assign hires = bplcon0[15];
    // BPU is bits 14..12, plus BIT 4 as its top bit on AGA -- which is
    // nowhere near the other three, because by the time eight planes
    // were added bits 11..8 were taken. Alice has the same oddity for
    // the same reason; see rtl/agnus8367/agnus8367.sv.
    assign bpu   = {(PLANES >= 8) ? bplcon0[4] : 1'b0, bplcon0[14:12]};
    assign homod = bplcon0[11];
    assign dblpf = bplcon0[10];

    // Each playfield's delay in super-hires pixels (35 ns). On a 16-bit
    // part only the lores field exists, so it sits in bits 5..2.
    wire [7:0] pf1_h = {bplcon1[11:10], bplcon1[3:0], bplcon1[9:8]};
    wire [7:0] pf2_h = {bplcon1[15:14], bplcon1[7:4], bplcon1[13:12]};

    // ---- how many words a fetch is ------------------------------------------
    //
    // FMODE bits 1..0: 00 one word, 01 and 10 two, 11 four. Two codes
    // mean the same thing because the bits are really "32-bit bitplane
    // fetch" and "32-bit sprite fetch" taken together, and the bitplane
    // path treats either as 32-bit.
    logic [2:0] words;     // 1, 2 or 4

    always_comb begin
        if (PLANES < 8)
            words = 3'd1;
        else begin
            unique case (fmode[1:0])
                2'b00: words = 3'd1;
                2'b01: words = 3'd2;
                2'b10: words = 3'd2;
                2'b11: words = 3'd4;
            endcase
        end
    end

    // ---- the latches and shifters -------------------------------------------
    //
    // Each plane has an assembly latch, written by Agnus, and a shifter.
    // A write to BPL1DAT transfers every latch into every shifter at
    // once, so the planes stay aligned however Agnus ordered the writes
    // -- and with a multi-word fetch it is the LAST word of BPL1DAT
    // that does it, because the load has to wait for the whole of
    // plane 1 to arrive.
    logic [SW-1:0] latch   [PLANES];
    logic [SW-1:0] shifter [PLANES];
    // Each plane's top bit as the load leaves it, for the scroller when
    // a load and a strobe share a clock (see A WIDE LOAD ON A STROBE).
    logic [PLANES-1:0] load_top;
    // Pixels shifted out since the load (see A LOAD NEED NOT COME ON A
    // PIXEL STROBE below).
    logic [6:0] shifted;

    wire wr_bpldat = we & (addr[8:4] == A_BPL1DAT[8:4]);
    wire [2:0] bpldat_n = addr[3:1] - A_BPL1DAT[3:1];   // 0..7

    // How many words of the current fetch have arrived for each plane.
    // Per plane and not one shared counter, because Agnus writes the
    // planes one after another and a shared counter would be reset by
    // whichever plane was written last.
    //
    // A WIDE WRITE DELIVERS TWO OF THEM, which is the whole of what the
    // 32-bit bus changes here: the count is in 16-bit words either way,
    // so FMODE's arithmetic is untouched and only the step differs.
    //
    // THE COUNT IS FRAMED BY THE LINE. Nothing in a BPLxDAT write says
    // which word of a unit it is, so a count that only wrapped kept any
    // slip for good: one stray or short plane-1 fetch and every later
    // load fell on the wrong word. Worms Director's Cut's AGA title
    // (hires, eight planes, FMODE 3, four 16-bit writes a unit on the
    // smol68k A4000T) showed plane 1 two words late on every row and
    // the other seven planes right. A line's fetch starts with the first
    // word of a unit, so every plane's count restarts with the line --
    // a slip then costs at most the rest of that line -- and at a write
    // to FMODE, which changes how long a unit is.
    logic [2:0] wcount [PLANES];

    wire [2:0] step = wide ? 3'd2 : 3'd1;

    // The load happens on the last word of plane 1's fetch...
    wire p1_first = wr_bpldat & (bpldat_n == 3'd0) & (wcount[0] == 3'd0);
    wire p1_last  = wr_bpldat & (bpldat_n == 3'd0)
                  & (wcount[0] == words - step);

    // ...BUT A SUPER-HIRES WIDE FETCH STARTS ON ITS FIRST WORD. The grid
    // a wide load is shown on (A WIDE FETCH IS SHOWN ON A FETCH BOUNDARY,
    // below) is a whole number of colour clocks -- DDFSTRT and the fetch
    // unit are both counted in them -- and BPLCON1's delay is in
    // super-hires pixels, so with a delay of 0 a super-hires unit starts
    // on a lores pixel boundary and its pixel 4n is lores pixel n. A real
    // A4000 shows exactly that: at FMODE 3 pixel 399 ends at the sprite's
    // $0E3 and 400 meets $0E4, at FMODE 0 the same at $0D7 and $0D8 (acct
    // collide.shres.fm3.first400 and .fm0.first400). But a four-word
    // fetch written one word a clock lands its last word three clocks
    // after its first, and on a super-hires screen every clock is a
    // pixel, so a unit loaded on its last word sat three super-hires
    // pixels late -- which a lores or hires screen hides, its strobes
    // being four and two clocks apart. Nothing has to wait for the rest:
    // pixel 16 of plane 1 is not shown until sixteen clocks after pixel
    // 0, and every other plane was written in an earlier slot of the
    // same unit (plane 1's slot is the unit's last). So the unit is
    // loaded when plane 1's first word arrives, and each later word is
    // put into the shifter where the pixels it carries have got to by
    // then. Lores is as it was.
    //
    // ...AND SO DOES A HIRES ONE. A hires pixel is two clocks, so the
    // three clocks a four-word unit's last word lands after its first
    // are a whole hires pixel: loaded on the last word, a hires FMODE 3
    // unit was shown a hires pixel late against the sprites (its first
    // solid byte under sprite positions $080..$084, five, where a real
    // A4000 has $080..$083, as at hires FMODE 0 and 1: acct
    // lisa.hires8.fm3.lane0; lisa.hires*.phase has a lores pixel cover
    // hires pixels 2k and 2k+1 at every FMODE). The same streaming
    // puts it right: pixel 0 is on the first word's strobe. Lores
    // strobes are four clocks apart and hide it.
    wire stream = (PLANES >= 8) & (bplcon0[6] | bplcon0[15]) & (words > step);
    wire load   = stream ? p1_first : p1_last;
    wire fill   = stream & wr_bpldat & (bpldat_n == 3'd0)
                & (wcount[0] != 3'd0);

    // A LOAD ON A STROBE IS TAKEN AS IF IT CAME A CLOCK EARLIER.
    // Agnus writes a fetch's words one a clock just after a pixel strobe,
    // so a two-word fetch loads between strobes and a four-word one --
    // four 16-bit writes where Lisa's 32-bit bus takes two -- lands its
    // last word ON the next strobe. Loaded there and shifted only at the
    // strobe after, every FMODE 3 screen sat one lores pixel right of the
    // same screen at FMODE 0 or 1, in lores, hires and super-hires; a
    // real A4000 has them level (acct collide.fm3, 10 Dec 2026). So the
    // load and the strobe's shift happen together -- exactly the state a
    // load one clock earlier would have left -- and the unit before is
    // then always fully out by the load, as at FMODE 1.
    //
    // ON A SUPER-HIRES SCREEN EVERY CLOCK IS A STROBE, so every load is
    // on one, FMODE 0 included: the word written a clock after the lores
    // boundary put the whole playfield one super-hires pixel late. A real
    // A4000 has a super-hires sprite at $0D8 meet pixel 400 and not 399
    // (acct collide.shres.fm0.first400); this core met 399 too. So the
    // same rule applies there. Lores and hires FMODE 0 loads fall between
    // strobes and are not touched, nor are the 16-bit parts, where
    // nothing has been measured.
    wire load_strobe = load & pix_en & (PLANES >= 8)
                     & ((words != 3'd1) | bplcon0[6]);

    // Left-aligning shift: with one word the word goes to the top of
    // the shifter, with four it fills it. Written against SW and not
    // against a hard 64, because on a six-plane part the shifter is one
    // word wide and the alignment is then zero -- a shift of 48 into a
    // 16-bit register empties it, which is what the OCS suite caught
    // the moment this was written the other way.
    wire [6:0] align = 7'(SW) - 7'd16 * 7'({1'b0, words});

    for (genvar p = 0; p < PLANES; p++) begin : g_plane
        wire wr_this = wr_bpldat && bpldat_n == p[2:0];

        always_ff @(posedge clk) begin
            if (rst) begin
                latch[p]  <= '0;
                wcount[p] <= 3'd0;
            end else if (line_start || wr_fmode) begin
                wcount[p] <= 3'd0;
            end else if (wr_this) begin
                // The newest word goes in at the bottom and the earlier
                // ones move up, so the FIRST word written ends up
                // furthest left -- which is where the leftmost pixels
                // belong. A wide write brings two at once and the HIGH
                // half is the earlier of them, because that is how the
                // 68000 and everything after it sees a long word in
                // memory: shift the high half in first and the low one
                // after it, in the same clock.
                latch[p]  <= wide ? SW'({latch[p], din_hi, din})
                                  : SW'({latch[p], din});
                wcount[p] <= (wcount[p] == words - step) ? 3'd0
                                                         : wcount[p] + step;
            end
        end

        // What plane 1 has, including the word arriving on this clock:
        // the load is triggered by that write, so the latch itself has
        // not caught up yet.
        wire [SW-1:0] fresh = wide ? SW'({latch[p], din_hi, din})
                                   : SW'({latch[p], din});

        // A streamed load has only plane 1's first word (or two, on a
        // wide write): it goes at the top and the rest follows (`part`).
        wire [SW-1:0] lv = (stream && wr_this)
                         ? (wide ? SW'({din_hi, din, 32'h0} >> (64 - SW))
                                 : SW'({din, 48'h0} >> (64 - SW)))
                         : (wr_this ? fresh : latch[p]) << align;
        assign load_top[p] = lv[SW-1];

        // A later word of a streamed unit, at its place in the unit and
        // then shifted as far as the unit has gone, this clock's shift
        // included.
        wire [63:0]   at_unit = (wide ? {din_hi, din, 32'h0} : {din, 48'h0})
                                >> (7'd16 * 7'(wcount[p]));
        wire [SW-1:0] part    = SW'((at_unit << (shifted + 7'(pix_en)))
                                    >> (64 - SW));

        always_ff @(posedge clk) begin
            if (rst)
                shifter[p] <= '0;
            else if (load_strobe)
                shifter[p] <= {lv[SW-2:0], 1'b0};
            else if (load)
                shifter[p] <= lv;
            else if (fill && wr_this)
                shifter[p] <= (pix_en ? {shifter[p][SW-2:0], 1'b0}
                                      : shifter[p]) | part;
            else if (pix_en)
                shifter[p] <= {shifter[p][SW-2:0], 1'b0};
        end
    end

    // ---- scroll -------------------------------------------------------------
    //
    // A SECOND shift register per plane, fed by the first one's output.
    // The pixel leaving the main shifter enters the scroller, so the bit
    // that left n pixels ago is sitting at scroller[n-1] -- a tapped
    // delay line, which is how the real chip does it.
    //
    // The obvious alternative, tapping the main shifter further down
    // instead, cannot work: the shifter shifts TOWARDS its output, so a
    // lower bit is a bit that has not arrived yet rather than one that
    // has been held back, and with a single set bit in the word the tap
    // never sees it at all.
    // BPLCON1'S DELAY IS IN LORES PIXELS WHATEVER THE RESOLUTION: in
    // hires a step is two pixels and in super-hires four, so the line can
    // be up to 60 pixels deep. minimig's denise_bitplane_shifter.v selects
    // the same way (scroll[7:2] lores, [6:1] hires, [5:0] super-hires, of
    // a value whose bits 5..2 are BPLCON1's field). This core used to
    // count the field in pixels of the current mode, so a hires screen
    // sat half its scroll to the left -- Kickstart 3.1.4's insert-disk
    // screen (hires, BPLCON1 = $44, DIWSTRT $95) lost the first columns
    // of its text to the window edge.
    // A WIDE FETCH IS SHOWN ON A FETCH BOUNDARY. With FMODE 1..3 Lisa
    // loads her shifters once per fetch unit -- 32 or 64 bits of each
    // plane -- and the real part starts showing a load on a fixed grid of
    // the beam, one unit apart, whatever clock inside the unit the load
    // itself fell on. graphics.library counts on it: an AGA Workbench is
    // hires, FMODE 3, DDFSTRT $38 and BPLCON1 0 for a window at $81 --
    // four colour clocks earlier than the $3C an OCS hires screen uses,
    // because the wide fetch is four colour clocks later to the screen.
    // This core loaded and shifted at once, so that screen sat 24 hires
    // pixels left of its window and lost its left edge.
    //
    // So a wide load adds a delay that carries it to the next grid
    // point: (W_PHASE - the beam at the load, in lores pixels) modulo the
    // unit, the unit being what one load covers -- 16 x the fetch
    // width in pixels of the current resolution. minimig's
    // denise_bitplanes.v does the same (extra_delay_f12, _f3). W_PHASE
    // is the grid's phase against this chipset's beam, MEASURED: the
    // value that puts that Workbench screen in its window. FMODE 0 is
    // not touched; the OCS/ECS timing is verified as it stands.
    wire        shres_mode = bplcon0[6];
    logic [5:0] wext;                       // the extra delay, lores pixels
    wire  [8:0] unit_lo = (words == 3'd1) ? 9'd0
                        : shres_mode ? 9'(4 * 32'(words))
                        : hires      ? 9'(8 * 32'(words))
                                     : 9'(16 * 32'(words));
    always_ff @(posedge clk) begin
        if (rst || PLANES < 8)
            wext <= '0;
        else if (load) begin
            wext <= (unit_lo == 9'd0) ? 6'd0
                  : 6'((9'(W_PHASE) - 9'({hpos, 1'b0})) & (unit_lo - 9'd1));
        end
    end

    // A LOAD NEED NOT COME ON A PIXEL STROBE. It comes when BPL1DAT's
    // last word is written, and a lores pixel is several clocks long: in
    // the A4000 build a lores FMODE 1 fetch's last word arrives two
    // clocks after a strobe. By then the strobe has shifted the unit's
    // last pixel out, and a plane shown with no delay (tap 0, the
    // shifter's own output) showed the empty shifter until the load --
    // colour 0 for a hires pixel at every fetch boundary, which is what
    // put a black line every 64 hires pixels down Oscar's AGA title. So
    // between that strobe and the load the pixel before stays up. It is
    // the scroller's first stage, so it ends at the next strobe whether
    // a load came or not, and a strobe's own clock is never changed --
    // nor anything before a unit's last pixel has gone, which is what a
    // shifter loaded out of turn would hide behind.
    always_ff @(posedge clk) begin
        if (rst)
            shifted <= 7'h7F;
        else if (load)
            shifted <= load_strobe ? 7'd1 : 7'd0;
        else if (pix_en && shifted != 7'h7F)
            shifted <= shifted + 7'd1;
    end
    wire spent = !pix_en && shifted == 7'(16 * 32'(words));

    logic [255:0] scroller [PLANES];
    logic [PLANES-1:0] plane_bit;

    for (genvar p = 0; p < PLANES; p++) begin : g_scroll
        always_ff @(posedge clk) begin
            if (rst)
                scroller[p] <= '0;
            else if (pix_en)
                scroller[p] <= {scroller[p][254:0],
                                load_strobe ? load_top[p] : shifter[p][SW-1]};
        end

        // tap[0] is the main shifter's own output -- no delay at all --
        // and tap[n] is the bit from n pixels ago.
        // On a load's strobe the pixel shown is the new unit's first,
        // which is in the load and not yet in either register.
        wire [255:0] tap = {scroller[p][254:0],
                            load_strobe ? load_top[p]
                          : spent ? scroller[p][0] : shifter[p][SW-1]};
        wire [7:0]  dly = (p % 2 == 0) ? pf1_h : pf2_h;
        // BPLCON1's delay and the wide-fetch alignment (lores pixels),
        // together, in pixels of the current resolution: a super-hires
        // pixel is the delay's own unit, a hires one two of them, a lores
        // one four -- the bits below the unit are dropped, as the real
        // part drops them.
        // A WIDE LOAD IS COPIED INTO THE SHIFTERS ON A GRID WHOSE PHASE
        // IS THE SCROLL: WinUAE copies when the horizontal count, masked
        // to the fetch unit, equals BPLCON1's delay (drawing.cpp,
        // `dhv == bplcon1_shift_full`). So the scroll is not added after
        // the alignment but is part of it, modulo the unit. Adding it on
        // top put a scrolled wide screen up to a whole unit late: Banshee
        // (lores, FMODE 3, DDFSTRT \$48, BPLCON1 \$AA00) sat 49 pixels right
        // of its window with a black band between it and its panel.
        wire [9:0]  sh_sum = 10'(dly) + {2'b00, wext, 2'b00};
        wire [9:0]  sh  = (unit_lo == 9'd0) ? sh_sum
                        : (sh_sum & (10'({unit_lo, 2'b00}) - 10'd1));
        wire [7:0]  px  = shres_mode ? ((sh > 10'd255) ? 8'd255 : 8'(sh))
                        : hires      ? 8'(sh >> 1)
                                     : 8'(sh >> 2);
        // A plane BPLCON0 does not enable shows nothing. Its latch and
        // shifter keep whatever the last screen that used it left there --
        // a load copies every latch -- and showing that put Kickstart's
        // leftovers in plane 5 of a four-plane game screen (Lemmings'
        // title: one pixel of picture every sixteen, the rest colour 16+).
        assign plane_bit[p] = tap[px] & (4'(p) < bpu);
    end

    assign planes = plane_bit;

    // Playfield 1 is planes 1, 3, 5 (indices 0, 2, 4); playfield 2 is
    // planes 2, 4, 6 (indices 1, 3, 5).
    // The odd-numbered planes are one playfield and the even-numbered
    // ones the other. With eight planes that is four bits each; with
    // six, three and a zero on top -- so the port is the same width
    // either way and the priority resolver does not have to care.
    // Written by indexing a padded copy rather than by selecting bits
    // 6 and 7 behind a condition: a bit select out of range is an error
    // even in a branch that cannot be taken, and the padded form says
    // the same thing without one.
    wire [7:0] pb = 8'(plane_bit);

    assign pf1 = {(PLANES >= 8) ? pb[6] : 1'b0, pb[4], pb[2], pb[0]};
    assign pf2 = {(PLANES >= 8) ? pb[7] : 1'b0, pb[5], pb[3], pb[1]};

endmodule

`default_nettype wire
