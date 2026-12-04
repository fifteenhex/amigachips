// agnus_sprdma.sv - the sprite DMA engine: Agnus's half of the sprites.
//
// Denise draws the sprites; AGNUS RUNS THEM. Each sprite is a list in
// memory -- a position word, a control word, then two words of data per
// line, then the next entry -- and this is what walks it: two DMA slots
// per sprite per line, and the fetched words written over the RGA bus
// into Denise's SPRxPOS, SPRxCTL, SPRxDATA and SPRxDATB.
//
// Which pair of registers a line's two words go into is the whole
// mechanism, and it is a vertical comparison:
//
//     if vertical blank, or this line is VSTOP:  stop the data
//     else if this line is VSTART:               start the data
//
//     if the last line of vblank, or this line is VSTOP and we are not
//     in vblank:                      the words are SPRxPOS and SPRxCTL
//     else if the data is running:    the words are SPRxDATA and SPRxDATB
//
// So a sprite's list is self-describing: the control words say where
// the sprite starts and stops, and when it stops the next two words
// fetched are the next entry's control words. One sprite channel can
// therefore show several sprites down the screen, which is how an
// Amiga game gets more than eight objects out of eight sprites.
//
// VSTOP TAKES PRECEDENCE over VSTART, which matters: a sprite whose
// VSTART is at or below the current line never starts, and the engine
// waits for VSTOP instead -- which is how software disables a sprite
// without turning DMA off, by pointing it at a list whose positions are
// already past.
//
// SOURCE. The algorithm above is quoted from the notes at the top of
// minimig's agnus_spritedma.v, which were worked out from the hardware
// -- it is not in the Hardware Reference Manual, which describes the
// sprite list from software's side and leaves the engine's rules to be
// inferred. The comparisons are checked here against a testbench that
// walks a list and looks at what reaches Denise.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_sprdma (
    input  var logic         clk,
    input  var logic         rst,

    // Register writes, so a CPU or copper write to SPRxPOS or SPRxCTL
    // updates the comparison too. The real engine watches them: a write
    // to SPRxCTL while a sprite is running changes its VSTOP, which is
    // how software moves a sprite off the bottom of itself.
    input  var logic         we,
    input  var logic [8:1]   addr,
    input  var logic [15:0]  din,

    // ---- where the beam is ----
    input  var logic [8:0]   vpos,
    input  var logic         line_start,  // the first colour clock of a line
    input  var logic         vblank,
    input  var logic         vblend,      // the LAST line of vertical blank

    input  var logic         dma_ena,     // DMACON SPREN and DMAEN

    // ---- the sprite fetch width (FMODE 3..2) ----
    //
    // A DATA fetch is one, two or four words on an AGA part: the sprite
    // is the same sixteen sprite-pixels wide, but at the super-hires
    // pixel rate each is a quarter the width, so covering the same
    // screen distance needs four times the data. Lisa assembles the
    // words -- see rtl/denise8362/denise_sprites.sv, which has the
    // other half.
    //
    // THE CONTROL WORDS ARE FETCHED AS WIDE AS THE DATA. SPRxPOS and
    // SPRxCTL are 16-bit registers, so each takes the FIRST word of its
    // fetch and the rest are dropped, but the pointer still moves a whole
    // fetch: a 64-bit sprite's list is POS,0,0,0,CTL,0,0,0 then the data,
    // which is what minimig's pointer arithmetic implies (its sprite
    // pointer advances by the FMODE width on every fetch, control words
    // included). Fetched one word each, as this core first did, a wide
    // sprite takes CTL from a padding word and its data from the middle
    // of its list -- the suspect for Galaga AGA's garbled game screen.
    input  var logic [2:0]   words_wide,
    // FMODE bit 15, SSCAN2: a sprite with SPRxPOS bit 7 set fetches its
    // data only on lines of its VSTART's parity, and Lisa shows each line
    // twice from her holding registers (WinUAE: `dblscan && fmode & 0x8000
    // && (vpos & 1) != (vstart & 1)` skips the fetch).
    input  var logic         sscan2,

    // ---- the slot allocator ----
    output var logic [7:0]   dma_req,
    // The slot is not finished with the memory: the extra words of a
    // wide fetch belong to the slot that was granted, exactly as a
    // wide bitplane fetch's do.
    output var logic         dma_more,
    input  var logic [7:0]   dma_ack,
    input  var logic [15:0]  dma_din,     // the fetched word

    // ---- to Denise, over the RGA bus ----
    output var logic         rga_we,
    output var logic [8:1]   rga_addr,
    output var logic [15:0]  rga_data
);

    localparam logic [8:0] A_SPR0POS = 9'h140;

    // Per sprite: where it starts and stops, whether its data is
    // running, and how many of this line's two words are still to come.
    logic [8:0] vstart [8];
    logic [8:0] vstop  [8];
    logic [7:0] active;
    logic [1:0] words  [8];

    // Words still to come of the CURRENT fetch, for a wide one. Zero
    // means this fetch is finished and the next word is the next
    // register.
    logic [2:0] sub    [8];

    logic [7:0] ctl_line;    // this line's words are POS and CTL

    // A register write from the CPU or the copper. The sprite number is
    // bits 5..3 of the byte address and the register is bits 2..1.
    wire [7:0] spr_off = addr - A_SPR0POS[8:1];
    wire       in_spr  = (spr_off < 8'd32);
    wire [2:0] spr_n   = spr_off[4:2];
    wire [1:0] spr_r   = spr_off[1:0];

    // ---- the vertical comparison, once per line ------------------------------
    //
    // Worked out at the START of a line, because the two slots that
    // follow have to know where their words are going before the first
    // of them arrives.
    logic [7:0] next_active;
    logic [7:0] next_ctl;
    // The line that has just ended. A VSTART that names it arrived
    // DURING it -- in the control words fetched at the previous sprite's
    // VSTOP, or from a copper or CPU write -- after this line's start had
    // already been compared. The hardware compares continuously (WinUAE
    // sprstartstop on every POS/CTL write), so such a sprite starts on
    // the next line; comparing only at line start, a multiplexed sprite
    // whose VSTART is the previous one's VSTOP never started at all.
    logic [8:0] vprev;
    logic [7:0] dbl;         // SPRxPOS bit 7: scan doubling, under SSCAN2

    always_comb begin
        for (int n = 0; n < 8; n++) begin
            // VSTOP first: it takes precedence, and a sprite whose
            // VSTART is already behind the beam therefore never starts.
            if (vblank || vpos == vstop[n])
                next_active[n] = 1'b0;
            else if (vpos == vstart[n])
                next_active[n] = 1'b1;
            else if (vprev == vstart[n] && vprev != vstop[n])
                next_active[n] = 1'b1;
            else
                next_active[n] = active[n];

            // The last line of vblank is where a sprite list is picked
            // up from the start: it is the only line on which POS and
            // CTL are fetched without a VSTOP match, which is why a
            // program that enables sprite DMA after it gets nothing
            // until the next frame.
            next_ctl[n] = vblend | (~vblank & (vpos == vstop[n]));
        end
    end

    always_ff @(posedge clk) begin
        if (rst) begin
            active   <= 8'h00;
            ctl_line <= 8'h00;
            vprev    <= 9'h1FF;
            dbl      <= 8'h00;
            for (int n = 0; n < 8; n++) begin
                vstart[n] <= 9'd0;
                vstop[n]  <= 9'd0;
                words[n]  <= 2'd0;
                sub[n]    <= 3'd1;
            end
        end else begin
            if (line_start) begin
                active   <= next_active;
                ctl_line <= next_ctl;
                vprev    <= vpos;
                for (int n = 0; n < 8; n++) begin
                    words[n] <= (dma_ena && (next_ctl[n] ||
                                             (next_active[n] &&
                                              !(sscan2 && dbl[n] && (vpos[0] != vstart[n][0])))))
                              ? 2'd2 : 2'd0;
                    // Every fetch is as wide as FMODE says, control
                    // words included.
                    sub[n]   <= words_wide;
                end
            end

            // A fetched word: count it off and, if it is a control
            // word, keep what the comparison needs.
            for (int n = 0; n < 8; n++) begin
                if (dma_ack[n] && words[n] != 2'd0) begin
                    // A wide fetch takes several words before the
                    // register moves on.
                    if (sub[n] > 3'd1) begin
                        sub[n] <= sub[n] - 3'd1;
                    end else begin
                        sub[n]   <= words_wide;
                        words[n] <= words[n] - 2'd1;
                    end
                    // A control register takes the first word of its
                    // fetch; the others are padding.
                    if (ctl_line[n] && sub[n] == words_wide) begin
                        if (words[n] == 2'd2) begin
                            // SPRxPOS carries VSTART's LOW eight bits.
                            vstart[n][7:0] <= dma_din[15:8];
                            dbl[n]         <= dma_din[7];
                        end else begin
                            // SPRxCTL carries VSTOP's low eight, and
                            // the NINTH bit of each: bit 2 is VSTART's
                            // and bit 1 is VSTOP's. That is the kind of
                            // packing that happens when a register is
                            // full -- and it is why a sprite can be
                            // positioned below line 255 at all.
                            vstop[n][7:0] <= dma_din[15:8];
                            vstart[n][8]  <= dma_din[2];
                            vstop[n][8]   <= dma_din[1];
                        end
                    end
                end
            end

            // ...and the same from a CPU or copper write, because the
            // engine watches the registers as well as its own fetches.
            if (we && in_spr) begin
                if (spr_r == 2'd0) begin
                    vstart[spr_n][7:0] <= din[15:8];
                    dbl[spr_n]         <= din[7];
                end
                if (spr_r == 2'd1) begin
                    vstop[spr_n][7:0] <= din[15:8];
                    vstart[spr_n][8]  <= din[2];
                    vstop[spr_n][8]   <= din[1];
                end
            end
        end
    end

    // ---- the requests --------------------------------------------------------
    //
    // No SPREN test here: the word count above is already gated by it,
    // so a sprite with DMA off has nothing to ask for. Testing it twice
    // would be a statement no mutation could contradict, which the
    // suite would then report as uncovered -- and rightly.
    always_comb begin
        for (int n = 0; n < 8; n++)
            dma_req[n] = (words[n] != 2'd0);
    end

    // ---- and the writes to Denise --------------------------------------------
    //
    // The register is decided by which word of the pair this is and by
    // whether the line is a control line: POS then CTL, or DATA then
    // DATB. Getting the order round the other way puts a sprite's
    // position in its data and its data in its position, which draws
    // nothing and moves nothing.
    logic [2:0] ack_n;
    logic       ack_any;

    always_comb begin
        ack_n   = 3'd0;
        ack_any = 1'b0;
        for (int n = 0; n < 8; n++)
            if (dma_ack[n] && words[n] != 2'd0) begin
                ack_n   = 3'(n);
                ack_any = 1'b1;
            end
    end

    wire first_word = (words[ack_n] == 2'd2);
    // The first word of this fetch: the only one a control line writes.
    wire unit_head  = (sub[ack_n] == words_wide);

    // The slot is held while this fetch has words to come. One signal
    // for all eight, because only one sprite is granted at a time.
    assign dma_more = ack_any & (sub[ack_n] > 3'd1);
    wire [1:0] reg_sel = ctl_line[ack_n]
                       ? (first_word ? 2'd0 : 2'd1)    // POS, CTL
                       : (first_word ? 2'd2 : 2'd3);   // DATA, DATB

    always_ff @(posedge clk) begin
        if (rst) begin
            rga_we   <= 1'b0;
            rga_addr <= 8'd0;
            rga_data <= 16'd0;
        end else begin
            rga_we <= 1'b0;
            if (ack_any && (unit_head || !ctl_line[ack_n])) begin
                rga_we   <= 1'b1;
                rga_addr <= A_SPR0POS[8:1] + 8'({ack_n, reg_sel});
                rga_data <= dma_din;
            end
        end
    end

endmodule

`default_nettype wire
