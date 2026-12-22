// agnus_bpldma.sv - bitplane DMA: the pointers, the modulos, and the two
// windows that decide where a display is.
//
//   BPL1PTH/L..BPL6PTH/L  $0E0..$0F6  the six bitplane pointers
//   BPL1MOD               $108        added after each line, ODD planes
//   BPL2MOD               $10A        added after each line, EVEN planes
//   DIWSTRT               $08E        display window start
//   DIWSTOP               $090        display window stop
//   DDFSTRT               $092        data fetch start
//   DDFSTOP               $094        data fetch stop
//
// TWO WINDOWS, AND THEY ARE NOT THE SAME THING. This is the part that
// confuses people, and getting it wrong gives a display that is the
// right size in the wrong place or the wrong size in the right place.
//
//   The DISPLAY WINDOW (DIWSTRT/DIWSTOP) is where Denise is allowed to
//   put pixels on the screen. It is in screen coordinates and it is
//   what decides how big the picture looks.
//
//   The DATA FETCH WINDOW (DDFSTRT/DDFSTOP) is where Agnus fetches
//   bitplane words from memory. It has to start EARLIER than the
//   display window, because the data has to be fetched before it can be
//   shown -- the shifters need loading first.
//
// So a display is set up by choosing the display window for the picture
// you want, then setting the fetch window a little to the left of it.
// The usual values are DIWSTRT $2C81 and DDFSTRT $0038, and the gap
// between them is not slack: it is the pipeline.
//
// THE +256 RULE on DIWSTOP. The stop register holds only eight bits per
// axis, so the hardware supplies the ninth: the horizontal stop's bit 8
// is always 1, and the vertical stop's bit 8 is the COMPLEMENT of its
// bit 7. That is why a display window can stop at line 312 with an
// 8-bit register, and why DIWSTOP values look arbitrary.
//
// THE MODULOS are added to each pointer at the end of every displayed
// line, so a bitplane can be wider than the display -- which is how
// hardware scrolling works. Odd-numbered planes take BPL1MOD and
// even-numbered ones BPL2MOD, which is the same split as BPLCON1's two
// scroll fields and exists for the same reason: dual playfield mode.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_bpldma #(
    // 0 = OCS, 1 = ECS. ECS adds DIWHIGH: the display window's high
    // bits as real register bits instead of made-up ones.
    parameter int ECS = 0,

    // Bitplanes, and therefore pointers: 6 up to ECS, 8 on AGA. The
    // two extra pointers are at $0F8 and $0FC, which is why the
    // pointer block is decoded by length rather than by a list.
    parameter int PLANES = 6
) (
    input  var logic         clk,
    input  var logic         rst,

    input  var logic         we,
    input  var logic [8:1]   addr,
    input  var logic [15:0]  din,

    input  var logic [8:0]   hpos,
    input  var logic [10:0]  vpos,
    input  var logic         line_end,     // last colour clock of a line
    input  var logic [3:0]   bpu,          // BPLCON0 bits 14..12

    // BPLCON0's HIRES, which decides how long a word period is: four
    // colour clocks instead of eight. The engine needs it to know
    // where the last fetch group ends.
    input  var logic         hires,
    // BPLCON0's SHRES: a word period of two colour clocks. Tied low on
    // an OCS part.
    input  var logic         shres,

    // One fetch per grant on OCS and ECS; on AGA a fetch can be two or
    // four words, and `dma_more` says the slot is not finished with the
    // memory yet.
    output var logic         dma_req,
    output var logic         dma_more,
    output var logic [20:1]  dma_addr,
    input  var logic         dma_ack,
    // The slot allocator's grant, and the plane its slot belongs to
    // (agnus_dma.sv: the slot decides the plane).
    input  var logic         dma_grant,
    input  var logic [2:0]   slot_plane,

    // Which plane the word just fetched belongs to, so the chip level
    // can write it to the right BPLxDAT.
    output var logic [2:0]   fetch_plane,

    // BPAGEM, FMODE bit 15: chip RAM PAGE MODE. Successive words of
    // one wide fetch are in the same DRAM row, so with this set the row
    // does not have to be re-addressed between them -- which is what
    // makes a 64-bit fetch affordable in the slot a 16-bit one used to
    // take. The memory controller is what acts on it; see
    // rtl/agnus8367/agnus_fat.sv.
    //
    // Bit 15 and not bit 2: bits 3..2 are the SPRITE fetch width. That
    // assignment is the one this project already recorded, in
    // rtl/amigachips.vlt's waiver for this file, and it is followed
    // here rather than re-derived.
    output var logic         bpagem,
    output var logic         sscan2,        // FMODE bit 15, for agnus_sprdma

    // FMODE bits 3..2, the SPRITE fetch width -- the same three widths
    // as the bitplane fetch and the same reason. Brought out for
    // agnus_sprdma, which holds its slot for the extra words exactly
    // as the bitplane engine does.
    output var logic [2:0]   spr_words,

    // ...and the BITPLANE fetch width, for the slot allocator: a wide
    // fetch takes one slot and covers two or four word periods, so
    // the slots are that much further apart. The allocator cannot see
    // FMODE either.
    output var logic [2:0]   bpl_words,

    // ...and WHERE THE FETCH UNITS START, which is the window's own
    // start and not the start of the line. A 64-bit fetch is sixteen
    // colour clocks wide and Kickstart's DDFSTRT is $38, which is not
    // a multiple of sixteen: a slot pattern aligned to the line would
    // put the first fetch eight colour clocks late and lose one off
    // the end of the window.
    output var logic [4:0]   bpl_start,

    // BEAMCON0's HARDDIS, already resolved against the programmable
    // enables: the HARDWARE limits of the fetch window are off. Tied
    // off on an OCS part, which has no BEAMCON0.
    input  var logic         hard_disable,

    output var logic         display_window,  // for the DMA allocator
    output var logic         diw_active,      // for Denise: both axes
    output var logic         diw_line         // this LINE is displayed
);

    localparam logic [8:0] A_BPL1PTH = 9'h0E0;
    localparam logic [8:0] A_DIWSTRT = 9'h08E;
    localparam logic [8:0] A_DIWSTOP = 9'h090;
    localparam logic [8:0] A_DIWHIGH = 9'h1E4;   // ECS only
    localparam logic [8:0] A_FMODE   = 9'h1FC;   // AGA only
    localparam logic [8:0] A_DDFSTRT = 9'h092;
    localparam logic [8:0] A_DDFSTOP = 9'h094;
    localparam logic [8:0] A_BPL1MOD = 9'h108;
    localparam logic [8:0] A_BPL2MOD = 9'h10A;

    logic [20:1] ptr [PLANES];
    logic [15:0] mod1, mod2;
    logic [15:0] diwstrt, diwstop;
    logic [7:0]  ddfstrt, ddfstop;

    // FMODE, and how many words a bitplane fetch is: 16, 32 or 64 bits.
    // THIS IS WHERE AGA'S BANDWIDTH COMES FROM. Eight planes at 640
    // pixels do not fit in a 16-bit fetch per slot and the slot table
    // has no room for more slots, so the fetch got wider instead. Lisa
    // assembles the words into one shifter load -- see
    // rtl/denise8362/denise_bitplanes.sv, which has the other half.
    logic [15:0] fmode;
    logic [2:0]  words;

    always_comb begin
        if (PLANES < 8)
            words = 3'd1;
        else begin
            unique case (fmode[1:0])
                2'b00: words = 3'd1;
                2'b01: words = 3'd2;   // both codes are a 32-bit
                2'b10: words = 3'd2;   // bitplane fetch
                2'b11: words = 3'd4;
            endcase
        end
    end

    // Only an AGA part has it, for the same reason it is the only one
    // with a wide fetch: there is nothing to page through otherwise.
    assign bpl_words = words;

    assign bpagem = (PLANES >= 8) & fmode[1];
    assign sscan2 = (PLANES >= 8) & fmode[15];

    always_comb begin
        if (PLANES < 8)
            spr_words = 3'd1;
        else begin
            unique case (fmode[3:2])
                2'b00: spr_words = 3'd1;
                2'b01: spr_words = 3'd2;   // both codes are a 32-bit
                2'b10: spr_words = 3'd2;   // sprite fetch
                2'b11: spr_words = 3'd4;
            endcase
        end
    end

    // THE DISPLAY WINDOW'S HIGH BITS, which on OCS are not stored
    // anywhere: the hardware makes them up (see the +256 rule above).
    // ECS keeps them in DIWHIGH at $1E4 -- and the rule that matters is
    // that writing DIWSTRT or DIWSTOP puts the made-up values BACK.
    // That is what makes DIWHIGH optional: software written for an OCS
    // machine sets the display window the old way and gets the old
    // behaviour on an ECS chip, because its DIWSTRT write undoes
    // whatever was in DIWHIGH.
    logic [2:0] vstrt_hi, vstop_hi;
    logic       hstrt_hi, hstop_hi;

    // Pointers are high word then low word per plane, from $0E0.
    wire [7:0] ptr_off = addr - A_BPL1PTH[8:1];
    wire       in_ptr  = (ptr_off < 8'(2 * PLANES));
    wire [2:0] ptr_n   = ptr_off[3:1];
    wire       ptr_low = ptr_off[0];

    always_ff @(posedge clk) begin
        if (rst) begin
            mod1    <= 16'd0;
            mod2    <= 16'd0;
            diwstrt  <= 16'd0;
            diwstop  <= 16'd0;
            fmode    <= 16'd0;
            vstrt_hi <= 3'd0;
            vstop_hi <= 3'd1;    // = {2'b00, ~diwstop[15]} for $0000
            hstrt_hi <= 1'b0;
            hstop_hi <= 1'b1;
            ddfstrt <= 8'd0;
            ddfstop <= 8'd0;
            for (int i = 0; i < PLANES; i++) ptr[i] <= '0;
        end else begin
            if (we) begin
                if (in_ptr) begin
                    if (!ptr_low) ptr[ptr_n][20:16] <= din[4:0];
                    else          ptr[ptr_n][15:1]  <= din[15:1];
                end
                if (addr == A_BPL1MOD[8:1]) mod1    <= din;
                if (addr == A_BPL2MOD[8:1]) mod2    <= din;
                if (addr == A_DIWSTRT[8:1]) begin
                    diwstrt  <= din;
                    vstrt_hi <= 3'd0;
                    hstrt_hi <= 1'b0;
                end
                if (addr == A_DIWSTOP[8:1]) begin
                    diwstop  <= din;
                    vstop_hi <= {2'b00, ~din[15]};
                    hstop_hi <= 1'b1;
                end
                // DIWHIGH's layout is not guessable and is taken from
                // minimig: V10..V8 of the START in bits 2..0 and H8 of
                // the start in bit 5; V10..V8 of the STOP in bits 10..8
                // and H8 of the stop in bit 13.
                if (ECS != 0 && addr == A_DIWHIGH[8:1]) begin
                    vstrt_hi <= din[2:0];
                    hstrt_hi <= din[5];
                    vstop_hi <= din[10:8];
                    hstop_hi <= din[13];
                end
                if (PLANES >= 8 && addr == A_FMODE[8:1]) fmode <= din;
                if (addr == A_DDFSTRT[8:1]) ddfstrt <= din[7:0];
                if (addr == A_DDFSTOP[8:1]) ddfstop <= din[7:0];
            end

            // THE MODULO GOES ON AT THE END OF THE FETCH, AND ONLY IF
            // THERE WAS ONE: when the fetch window has closed and the last
            // word of the last fetch is in, if bitplane DMA ran on this
            // line at all (WinUAE domod, minimig mod). In words, not bytes
            // -- the registers are byte offsets and a pointer is a word
            // address. It used to go on at line end whatever happened, so
            // a copper split that reloads BPLxPT after DDFSTOP (WAIT
            // $xxE1, MOVE BPLxPT) got the modulo added on top of its new
            // value, and pointers crept on lines inside the window with
            // bitplane DMA off. A word fetched in the same clock still
            // counts: both are added.
            for (int i = 0; i < PLANES; i++)
                if ((dma_ack && 3'(i) == fetch_plane) || (mod_apply && 4'(i) < bpu))
                    ptr[i] <= ptr[i]
                            + ((dma_ack && 3'(i) == fetch_plane) ? 20'd1 : 20'd0)
                            + ((mod_apply && 4'(i) < bpu) ? mod_words(mod_for(i)) : 20'd0);
        end
    end

    // Whether bitplane DMA ran on this line, and a modulo owed since the
    // window closed; it is paid when no wide fetch is part way through.
    // Paid once a line: words of the last group still arriving after it
    // are the line's own fetches, not a reason to pay again.
    logic win_q, fetched, mod_pend, paid;
    wire  mod_due   = ~paid & (mod_pend | (fetched & ((win_q & ~display_window) | line_end)));
    wire  mod_apply = mod_due & ((wcnt == 3'd0) | line_end);
    always_ff @(posedge clk) begin
        if (rst) begin
            win_q    <= 1'b0;
            fetched  <= 1'b0;
            mod_pend <= 1'b0;
            paid     <= 1'b0;
        end else if (line_end) begin
            win_q    <= display_window;
            fetched  <= 1'b0;
            mod_pend <= 1'b0;
            paid     <= 1'b0;
        end else begin
            win_q <= display_window;
            if (dma_ack) fetched <= 1'b1;
            if (mod_apply) begin
                mod_pend <= 1'b0;
                paid     <= 1'b1;
            end else begin
                mod_pend <= mod_due;
            end
        end
    end

    function automatic logic [20:1] mod_words(logic [15:0] m);
        mod_words = {{5{m[15]}}, m[15:1]};
    endfunction

    // WHICH MODULO A PLANE TAKES. Normally the odd-numbered planes take
    // BPL1MOD and the even-numbered ones BPL2MOD, which is the same
    // split as BPLCON1's two scroll fields and exists for the same
    // reason: dual playfield mode.
    //
    // BSCAN2 (FMODE bit 14, AGA only) changes the question from "which
    // plane?" to "which line?": every plane takes BPL1MOD on one line
    // and BPL2MOD on the next. That is what a scan-doubled display
    // needs -- two interleaved fields in one bitmap, where consecutive
    // displayed lines are a long way apart in memory -- and it is why
    // the two modulos stop being a per-playfield thing there. The
    // alternation is against the display window's own parity, so it
    // does not shift when the window moves. (From minimig's
    // agnus_bitplanedma.v, which is the only place it is written down.)
    function automatic logic [15:0] mod_for(int i);
        if ((PLANES >= 8) && fmode[14])
            mod_for = ((diw_vstart[0] ^ vpos[0]) != 1'b0) ? mod2 : mod1;
        else
            mod_for = (i % 2 == 0) ? mod1 : mod2;
    endfunction

    // ---- the display window -----------------------------------------------
    //
    // The start registers supply eight bits and a zero ninth; the stop
    // registers supply eight bits and a ninth the hardware makes up --
    // always 1 horizontally, and the complement of bit 7 vertically.
    //
    // On OCS the four high fields are not registers: they hold the
    // made-up values for good, so this is the same expression it always
    // was. On ECS they are DIWHIGH.
    wire [10:0] diw_vstart = {vstrt_hi, diwstrt[15:8]};
    wire [10:0] diw_vstop  = {vstop_hi, diwstop[15:8]};
    wire [8:0]  diw_hstart = {hstrt_hi, diwstrt[7:0]};
    wire [8:0]  diw_hstop  = {hstop_hi, diwstop[7:0]};

    // ---- THE UNITS, which are NOT the same in the two windows ---------------
    //
    // This cost a day to find and is worth stating in full, because
    // nothing fails loudly when it is wrong -- the picture is simply the
    // wrong width, and every testbench that compares addresses rather
    // than positions still passes.
    //
    // DIWSTRT/DIWSTOP's horizontal fields are in LORES PIXELS. The
    // standard values are $81 and $C1, and with the +256 rule the stop
    // is $1C1: 449 - 129 = 320, which is the standard display width in
    // lores pixels exactly. Nothing else makes that arithmetic come out.
    //
    // DDFSTRT/DDFSTOP are in COLOUR CLOCKS -- two lores pixels each. The
    // standard values are $38 and $D0, which is 152 colour clocks; a
    // lores word is 16 pixels and so 8 colour clocks, so that window is
    // 19 fetches of each plane plus the one that starts at DDFSTOP: 20
    // words, 320 lores pixels. Again the only reading that fits. It also
    // reproduces the relation every Amiga programming book gives --
    // DDFSTRT = (DIWSTRT - 17) / 2 -- because 56 colour clocks is lores
    // pixel 112, which is 17 pixels before the window opens at 129, the
    // lead the shifters need.
    //
    // AND THIS COUNTER IS IN COLOUR CLOCKS (doc/agnus8367.md: VHPOSR
    // reports it directly, and the copper's position compare is in
    // colour clocks for the same reason). So the DISPLAY window has to
    // be scaled to it and the FETCH window does not. An earlier version
    // here did the opposite -- it compared the display window's lores
    // pixels straight against the colour-clock counter and doubled the
    // fetch registers to match -- which put both windows twice as far
    // right as they belong, so a standard display ran from colour clock
    // 129 to the end of the line instead of from 64 to 224: 97 colour
    // clocks of picture where there should be 160, with the right-hand
    // third of every screen off the end of the line.
    wire [9:0] hpos_lores = {hpos, 1'b0};

    // A colour clock is in the window if EITHER of its two lores pixels
    // is: the standard $81 opens on the clock holding pixels 128 and
    // 129, and $1C1 closes after the one holding 448 and 449. The
    // pixel itself is Denise's to resolve -- she has DIWSTRT, DIWSTOP
    // and DIWHIGH too, and her own comparison at pixel resolution
    // (denise8362.sv) -- so what is sent here must be the superset.
    // Rounding both edges the same way instead put every window one
    // lores pixel right: the first pixel was lost, and a sprite parked
    // at HSTART = DIWSTOP showed as a one-pixel column at the right
    // edge (Pinball Illusions).
    wire v_in = (vpos >= diw_vstart) & (vpos < diw_vstop);
    wire h_in = ({hpos, 1'b1} >= {1'b0, diw_hstart})
              & (hpos_lores   <  {1'b0, diw_hstop});

    // Denise needs both axes: it may only put pixels inside the window
    // horizontally as well as vertically. The modulo, by contrast, is
    // added once per displayed LINE, so that uses the vertical test
    // alone -- `diw_line`.
    assign diw_line   = v_in;
    assign diw_active = v_in & h_in;

    // ---- the data fetch window ----------------------------------------------
    //
    // In COLOUR CLOCKS, which is what this counter counts -- see the
    // note on units above. The window must open BEFORE the display
    // window: the data has to be in the shifters before Denise can show
    // it, and at the standard values it opens 17 lores pixels early.
    wire [8:0] ddf_start = {1'b0, ddfstrt};
    wire [8:0] ddf_stop  = {1'b0, ddfstop};

    // THE LAST GROUP FINISHES. DDFSTOP names the group the fetch ends
    // IN, not the last colour clock of it: a word period is eight
    // colour clocks in lores and four in hires, and every plane takes
    // a slot in each of them. Closing the window on DDFSTOP itself
    // gives the first plane its word and leaves the others without
    // one, so a three-plane screen comes out two words short on every
    // line -- and the published arithmetic for a 320-pixel display,
    // ($D0 - $38) / 8 + 1 = 20 words a plane, is exactly the count
    // that needs the group to finish.
    //
    // AND HIRES FETCHES ONE GROUP MORE THAN THE ARITHMETIC SUGGESTS.
    // The published word counts are not symmetrical: a lores display
    // is (DDFSTOP - DDFSTRT) / 8 + 1 words a plane and a hires one is
    // (DDFSTOP - DDFSTRT) / 4 + TWO. The standard 640-pixel screen
    // -- $38 to $D8 -- is 42 words by that rule and 41 by the group
    // count, and 41 is a word short on every line: the picture slides
    // sideways as it goes down the screen, which is what Workbench
    // looked like when this chip first fetched for an emulator.
    //
    // AND A WIDE FETCH IS A WIDE GROUP. With FMODE a fetch is two or
    // four words, which covers two or four word periods of screen in
    // one slot, so the fetch unit is 8, 16 or 32 colour clocks in
    // lores and 4, 8 or 16 in hires -- and the extra group above
    // belongs to the WORD period, so a wide fetch has it inside its
    // last unit already. The counts are then:
    //
    //     lores, any width:  (DDFSTOP - DDFSTRT) / unit + 1 fetches
    //     hires, 16-bit:     ...                        + 2
    //     hires, wider:      ...                        + 1
    //
    // The 64-bit hires case is an AGA Workbench: $38 to $D8 with
    // FMODE 3 is eleven fetches of four words, 44 words a plane,
    // which is what that screen's modulo expects.
    //
    // THE UNITS ARE COUNTED FROM DDFSTRT, not from the start of the
    // line. It makes no difference to a 16-bit fetch, whose unit
    // divides every DDFSTRT a machine uses, and all the difference to
    // a 64-bit one: Kickstart asks for $38, which is not a multiple
    // of sixteen, and a fetch pattern aligned to the line would start
    // it eight colour clocks late and lose a fetch off the end.
    wire [1:0] word_sh = words[2] ? 2'd2 : words[1] ? 2'd1 : 2'd0;
    // A word period is 8, 4 or 2 colour clocks (lores, hires, super-hires).
    wire [3:0] unit_sh = 4'(word_sh) + (shres ? 4'd1 : hires ? 4'd2 : 4'd3);
    // THE FETCH UNIT, which is what DDFSTOP is counted in, is never less
    // than eight colour clocks (WinUAE's fetchunits, custom.cpp): a 16-bit
    // hires fetch's unit is two word periods and a super-hires one's four,
    // and that is where the "+2" of hires comes from. Super-hires gets "+4":
    // $3C to $D4 is 76 words and the 1280-pixel line wants 80.
    wire [3:0] fu_sh      = (unit_sh > 4'd3) ? unit_sh : 4'd3;
    wire [8:0] fetch_unit = 9'd1 << fu_sh;

    // THE STOPS SAY WHERE A FETCH MAY START, and a fetch that has
    // started runs to the end of its unit. That is one rule for both
    // of them and it is what makes the counts come out: a CD32's
    // animation asks for $28 to $D8 with 64-bit fetches, and the
    // twelfth unit starts exactly ON the hard limit -- 48 words a
    // plane, which is what that screen's modulo expects. Reading the
    // limit as "no fetching past $D8" instead cuts that unit in half
    // and leaves three of the eight planes four words short, which
    // is a screen with coloured streaks through it.
    wire [8:0] unit_off  = hpos - win_start;
    // The BLOCK the beam is in: fetch units of at least eight colour
    // clocks, counted from where the fetch starts.
    wire [8:0] block_base = win_start + ((unit_off >> fu_sh) << fu_sh);

    // A DDFSTOP INSIDE A WIDE UNIT ROUNDS UP. The stop is seen at the end
    // of the eight-colour-clock group it falls in, and a wide fetch then
    // runs on to the next unit boundary and fetches that unit too, so
    // the last unit is the first one starting at or after DDFSTOP rather
    // than the last one starting at or before it. On a boundary the two
    // agree (the Workbench and CD32 counts above); off one they differ
    // by a unit. Galaga AGA's game screen is the case: lores, FMODE 3,
    // $38 to $C8, six 40-byte planes interleaved (pointers 40 apart) and
    // a modulo of 192 -- so a line advances 240 bytes and the fetch is
    // 48 bytes a plane, six units where the old rule gave five and the
    // picture slid 64 pixels a line. minimig's sequencer counts the same
    // (agnus_bitplanedma.v: ddfend at the group end after the stop, then
    // the run to the next ddfseq_match). A 16-bit fetch keeps the rule
    // above: its unit IS the group.
    //
    // AND SO DOES A 16-BIT ONE, IN BLOCKS OF EIGHT. WinUAE's sequencer
    // (custom.cpp, decide_bpl and generate_bpl) counts fetch blocks from
    // the start; when DDFSTOP passes, the block in progress finishes and
    // exactly one more block runs. The last block is therefore the first
    // one starting at or after DDFSTOP, in every mode -- the rule above for
    // a wide fetch is the same rule. Rounding a 16-bit fetch down instead
    // gave a hires screen with DDFSTOP in the middle of a block one word
    // a plane too few: Body Blows' and Alien Breed II's Team 17 boot menus,
    // hires $38..$CC, fetched 39 words a line for an 80-byte row and showed
    // their text sheared. 40 is the count. The standard hires $3C..$D4 (40),
    // $38..$D8 (42) and the lores ones are unchanged; a lores DDFSTOP in the
    // middle of a block ($CC) now fetches 20 words, not 19.
    wire [8:0] ddf_lim = ddf_stop + fetch_unit - 9'd1;
    wire ddf_in = (hpos >= ddf_open) & (block_base <= ddf_lim);

    // ---- THE DDF FLIP-FLOP, AND A DDFSTOP THE LINE NEVER REACHES (AGA) ----
    //
    // DDFSTRT and DDFSTOP are not a range compared afresh on every line:
    // they SET and CLEAR a flip-flop, and nothing clears it at the end of
    // a line. WinUAE models the ECS/AGA sequencer that way (custom.cpp,
    // decide_bpl: ddf_enable_on set on the DDFSTRT match, cleared on the
    // DDFSTOP match, and the fetch starts when it is set and the hard
    // start limit has opened), and the real A4000 shows it: with DDFSTOP
    // $E8, which no line reaches (a line is $E3 colour clocks), lores and
    // hires fetch 25 and 50 words a plane a line -- the units $18..$D8 --
    // where DDFSTRT $38 alone would give 21 and 42. The flop was still set
    // when the line began, so the fetch began at the hard start. The first
    // displayed line did the same (the flop runs whether or not a line is
    // displayed), and the hard stop at $D8 still ended every line: a unit
    // after $D8 would put its BPL1 slot past the end of the line in both
    // modes, so the count cannot say whether the fetch would have run on,
    // and WinUAE says it does not.
    //
    // Modelled for the case that was measured: the stop lies AFTER the
    // start and the line ends before it. With the stop before the start
    // the same flop would carry as well, and WinUAE then fetches from $18
    // to the stop AND from the start to the hard stop; that is unmeasured
    // and is left as it was (nothing fetched). AGA only: the readings are
    // from Alice, and OCS sets the flop differently (WinUAE's OCS path
    // needs the DDFSTRT match on every line).
    logic ddf_on, ddf_carry;
    wire  ddf_on_d = (hpos == ddf_stop)  ? 1'b0
                   : (hpos == ddf_start) ? 1'b1 : ddf_on;
    always_ff @(posedge clk) begin
        if (rst) begin
            ddf_on    <= 1'b0;
            ddf_carry <= 1'b0;
        end else begin
            ddf_on <= ddf_on_d;
            if (line_end)
                ddf_carry <= ddf_on_d;
        end
    end
    wire carry_in = (PLANES >= 8) & ddf_carry & (ddf_stop > ddf_start);
    // Where the software window opens on this line: DDFSTRT, or the very
    // start of the line when the flop came into it set.
    wire [8:0] ddf_open = carry_in ? 9'd0 : ddf_start;

    // The window's effective start: the hard limit is as much a start
    // as DDFSTRT is, and the units are counted from whichever of them
    // the fetch actually begins at.
    wire [8:0] win_start = (hard_disable || (ddf_open > HARD_DDF_START))
                         ? ddf_open : HARD_DDF_START;

    assign bpl_start = win_start[4:0];

    // ---- THE HARDWARE LIMITS, and HARDDIS ------------------------------------
    //
    // The fetch window has hardware stops as well as the software ones:
    // a fetch cannot begin before colour clock $18 and cannot continue
    // past $D8, whatever DDFSTRT and DDFSTOP say. They are why a program
    // that sets DDFSTRT to zero gets a display that starts at $18
    // anyway, and they protect the slots that are not the bitplanes' --
    // refresh, disk, audio and the sprites all live to the left of $18.
    //
    // BEAMCON0's HARDDIS removes them, and so does either programmable
    // enable: software that has taken the beam over has already said
    // what its display window is, and the hard limits exist to protect a
    // FIXED one. That resolution is `harddis_out = harddis || varbeamen
    // || varvben` in minimig's agnus_beamcounter.v, which is also where
    // the two positions come from; agnus_beam.sv does the OR and hands
    // the answer down.
    //
    // On an OCS part there is no BEAMCON0 at all, so `hard_disable` is
    // tied off and the limits always apply -- which is the behaviour of
    // every machine before the A3000.
    //
    // AND ON AGA, SUPER-HIRES OPENS THE STOP. Measured on a real A4000
    // (Alice and Lisa, BEAMCON0 0, DDFSTRT $38): lores and hires with
    // DDFSTOP $E0 fetch exactly what $D8 does (21 and 42 words a plane a
    // line), but super-hires with $DA, $DC, $DE or $E0 -- FMODE 0, 1 and 3
    // -- leaves the $D8 picture entirely, where a clamp would make it
    // identical. WinUAE has this (check_harddis, custom.cpp: SHRES or
    // UHRES opens the horizontal limits) and minimig does not. How far the
    // fetch then runs was not countable on the machine; here it runs to
    // DDFSTOP's rule or the end of the line, whichever is first.
    //
    // Still UNVERIFIED, and kept as they were: whether SHRES opens the
    // hard START as well (WinUAE says yes, with the same term); UHRES,
    // which WinUAE also counts and which is not modelled here; VARVBEN,
    // which minimig counts in the horizontal term and WinUAE only in the
    // vertical one; and ECS, which was not measured.
    wire hard_stop_open = hard_disable | ((PLANES >= 8) & shres);
    localparam logic [8:0] HARD_DDF_START = 9'h18;
    localparam logic [8:0] HARD_DDF_STOP  = 9'hD8;

    // THE HARD LIMIT ENDS WHERE A GROUP DOES, for the same reason
    // DDFSTOP does: it names the last group a fetch may start in, not
    // the last colour clock of it. Cutting it mid-group gives the
    // first plane its word and leaves the others short, which on a
    // 640-pixel screen with DDFSTOP at the limit is a word a line --
    // and a word a line is a picture that slides sideways as it goes
    // down the screen.
    wire hard_start_in = (hpos >= HARD_DDF_START);
    wire hard_stop_in  = (block_base <= HARD_DDF_STOP + fetch_unit - 9'd1);

    assign display_window = v_in & ddf_in
                          & (hard_start_in | hard_disable)
                          & (hard_stop_in | hard_stop_open)
                          & (bpu != 4'd0);

    // ---- the fetch sequence --------------------------------------------------
    //
    // WHICH PLANE IS FETCHED IS THE SLOT'S, not a count of the planes
    // (agnus_dma.sv, "WHICH PLANE A SLOT FETCHES"): each plane has its
    // own slot in a fetch unit and BPL1's is the last, which is what
    // Denise needs, since writing BPL1DAT loads every shifter. The plane
    // is taken at the grant and held for the rest of the fetch: the
    // memory may answer a clock or more later, by when the beam -- and
    // so the slot's plane -- has moved on, and a wide fetch's later
    // words belong to the plane of its first.
    logic [2:0] held_plane;
    logic [2:0] wcnt;        // words of this plane's fetch so far

    // The last word of a plane's fetch. With FMODE 0 that is every
    // word, which is what every part before AGA does.
    wire last_word = (wcnt == words - 3'd1);

    assign dma_more = ~last_word;

    wire [2:0] cur_plane = dma_grant ? slot_plane : held_plane;

    always_ff @(posedge clk) begin
        if (rst) begin
            held_plane <= 3'd0;
            wcnt       <= 3'd0;
        end else begin
            if (dma_grant)
                held_plane <= slot_plane;
            // The REQUEST follows the window; the ACKNOWLEDGEMENT is
            // handled whatever the window is doing, because it belongs
            // to a fetch that was already granted. Handling the ack
            // only inside the window leaves a multi-word fetch that
            // was interrupted by the window closing with its word
            // counter frozen -- so it never reaches its last word, the
            // memory stays selected for ever, and the same BPLxDAT is
            // written thousands of times. A fetch that has started
            // always finishes: the CHIP LEVEL holds the memory selected
            // for the whole of a wide fetch (`c_bpl <= c_bpl &
            // bpl_dma_more` in agnus8367.sv), tested in tb_agnus_alice
            // as "a fetch that has started finishes".
            if (line_end)
                wcnt <= 3'd0;
            else if (dma_ack)
                wcnt <= last_word ? 3'd0 : wcnt + 3'd1;
        end
    end

    // THE REQUEST IS THE WINDOW, in the same colour clock and not the
    // next one. It used to be registered, and the lag cost a word a
    // line: the slot pattern is aligned to the line, DDFSTRT opens the
    // window ON a group boundary, and a request that arrives a clock
    // later misses that group's slot -- nineteen words where a
    // standard screen fetches twenty, on every line, for ever. On the
    // real part the engine and the slot allocator are the same
    // silicon and there is no such hand-off; the split is this
    // project's, and the lag was an artefact of it.
    //
    // `line_end` still clears it, because a fetch cannot start on the
    // clock the line is ending.
    assign dma_req = display_window & ~line_end;

    assign fetch_plane = cur_plane;

    // The address is COMBINATIONAL from the plane being fetched, not
    // registered. Registered, it lagged `fetch_plane` by a clock, so
    // the plane number handed to the chip level and the address the
    // word came from referred to different planes -- which would write
    // each plane's data into the next one's BPLxDAT.
    assign dma_addr = ptr[cur_plane];

endmodule

`default_nettype wire
