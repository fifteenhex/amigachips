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

    // One fetch per grant on OCS and ECS; on AGA a fetch can be two or
    // four words, and `dma_more` says the slot is not finished with the
    // memory yet.
    output var logic         dma_req,
    output var logic         dma_more,
    output var logic [20:1]  dma_addr,
    input  var logic         dma_ack,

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

    // FMODE bits 3..2, the SPRITE fetch width -- the same three widths
    // as the bitplane fetch and the same reason. Brought out for
    // agnus_sprdma, which holds its slot for the extra words exactly
    // as the bitplane engine does.
    output var logic [2:0]   spr_words,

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
    assign bpagem = (PLANES >= 8) & fmode[15];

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

            // End of a displayed line: advance every active pointer by
            // its modulo. In words, not bytes -- the registers are byte
            // offsets and a pointer is a word address.
            if (line_end && v_in) begin
                for (int i = 0; i < PLANES; i++)
                    if (4'(i) < bpu)
                        ptr[i] <= ptr[i] + mod_words(mod_for(i));
            end else if (dma_ack) begin
                ptr[fetch_plane] <= ptr[fetch_plane] + 20'd1;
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

    wire v_in = (vpos >= diw_vstart) & (vpos < diw_vstop);
    wire h_in = (hpos >= diw_hstart) & (hpos < diw_hstop);

    // Denise needs both axes: it may only put pixels inside the window
    // horizontally as well as vertically. The modulo, by contrast, is
    // added once per displayed LINE, so that uses the vertical test
    // alone -- `diw_line`.
    assign diw_line   = v_in;
    assign diw_active = v_in & h_in;

    // ---- the data fetch window ----------------------------------------------
    //
    // DDFSTRT and DDFSTOP are in units of two colour clocks, and the
    // fetch window must open BEFORE the display window: the data has to
    // be in the shifters before Denise can show it.
    wire [8:0] ddf_start = {ddfstrt, 1'b0};
    wire [8:0] ddf_stop  = {ddfstop, 1'b0};

    wire ddf_in = (hpos >= ddf_start) & (hpos <= ddf_stop);

    assign display_window = v_in & ddf_in & (bpu != 4'd0);

    // ---- the fetch sequence --------------------------------------------------
    //
    // Within the window, the planes are fetched in order and BPL1 LAST,
    // because Denise loads every shifter when BPL1DAT is written. So the
    // sequence counts DOWN from the highest active plane.
    logic [2:0] next_plane;
    logic [2:0] wcnt;        // words of this plane's fetch so far

    // The last word of a plane's fetch. With FMODE 0 that is every
    // word, which is what every part before AGA does.
    wire last_word = (wcnt == words - 3'd1);

    assign dma_more = ~last_word;

    always_ff @(posedge clk) begin
        if (rst) begin
            next_plane <= 3'd0;
            wcnt       <= 3'd0;
            dma_req    <= 1'b0;
        end else if (line_end) begin
            next_plane <= (bpu == 4'd0) ? 3'd0 : 3'(bpu - 4'd1);
            wcnt       <= 3'd0;
            dma_req    <= 1'b0;
        end else begin
            // The REQUEST follows the window; the ACKNOWLEDGEMENT is
            // handled whatever the window is doing, because it belongs
            // to a fetch that was already granted. Handling the ack
            // only inside the window leaves a multi-word fetch that
            // was interrupted by the window closing with its word
            // counter frozen -- so it never reaches its last word, the
            // memory stays selected for ever, and the same BPLxDAT is
            // written thousands of times. That is what happened here,
            // and the testbench found it by looking at how long each
            // plane's run of writes was.
            dma_req <= display_window;

            if (dma_ack) begin
                // A plane is finished only when all its words have
                // arrived. Moving on after the first would fetch one
                // word of each plane and three of nothing.
                if (last_word) begin
                    wcnt       <= 3'd0;
                    next_plane <= (next_plane == 3'd0) ? 3'(bpu - 4'd1)
                                                       : next_plane - 3'd1;
                end else begin
                    wcnt <= wcnt + 3'd1;
                end
            end
        end
    end

    assign fetch_plane = next_plane;

    // The address is COMBINATIONAL from the plane being fetched, not
    // registered. Registered, it lagged `fetch_plane` by a clock, so
    // the plane number handed to the chip level and the address the
    // word came from referred to different planes -- which would write
    // each plane's data into the next one's BPLxDAT.
    assign dma_addr = ptr[next_plane];

endmodule

`default_nettype wire
