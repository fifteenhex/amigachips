// agnus_copper.sv - the copper, Agnus's display coprocessor.
//
// A three-instruction processor that runs from chip RAM in its own DMA
// slots, synchronised to the beam. It is what makes an Amiga display
// change down the screen without the CPU doing anything: raster bars,
// split screens, a different palette per scanline, sprite multiplexing.
//
//   COP1LCH/L  $080/$082  write  first list address
//   COP2LCH/L  $084/$086  write  second list address
//   COPJMP1    $088       strobe jump to list 1 and start
//   COPJMP2    $08A       strobe jump to list 2 and start
//   COPINS     $08C              where a fetched instruction word lands
//   COPCON     $02E       write  bit 1 CDANG
//
// THE THREE INSTRUCTIONS, each two words:
//
//   MOVE   word1 bit 0 = 0.  word1[8:1] is a register offset, word2 the
//          value. The copper writes it, exactly as the CPU would.
//
//   WAIT   word1 bit 0 = 1, word2 bit 0 = 0.  Wait until the beam has
//          reached the given position. word1[15:8] is the vertical
//          position and word1[7:1] the horizontal; word2[14:8] and
//          word2[7:1] are "don't care" masks, and word2[15] is BFD.
//
//   SKIP   word1 bit 0 = 1, word2 bit 0 = 1.  Same comparison, but
//          instead of waiting it skips the NEXT instruction if the beam
//          has already passed.
//
// THE COMPARISON is on the beam position as one number, vertical above
// horizontal, through the mask -- so a WAIT is "wait until the beam is
// at or past here", with masked bits ignored. The vertical mask's top
// bit is forced to 1, which is why no copper list can wait past line
// 255 without a trick.
//
// BFD, bit 15 of the second word, means "blitter finished disable". With
// it CLEAR the wait also requires the blitter to be idle -- so a copper
// list can wait for a blit to finish without polling. That is the
// opposite sense to what the name suggests and is a classic source of
// copper lists that hang.
//
// CDANG, COPCON bit 1, is "copper danger": the copper may normally only
// write registers from $080 upwards. With CDANG an OCS Agnus may also
// write $040..$07E -- the blitter -- and an ECS or AGA one may write
// everything (minimig's agnus_copper.v, "ECS/OCS CDANG behaviour").
//
// A MOVE TO A REGISTER IT MAY NOT WRITE HALTS THE COPPER until the next
// COPJMP strobe or the next vertical blank; it does not skip the move
// and carry on. That is the restriction's whole point: a list that has
// gone wrong -- a pointer into memory that is not a copper list --
// stops at its first illegal move instead of executing whatever words
// follow. Zool 2 AGA points the copper at a list in fast RAM, which
// Alice reads as chip RAM garbage; carrying on past the first illegal
// move reached a write of BPLCON0 with ERSY set, which holds the beam
// counters for a genlock that is not there, and no vertical blank ever
// came again. minimig halts too ("when an illegal register is loaded
// by MOVE, the copper must halt until the next strobe or vertical
// blank").
//
// THE RESOLUTION LIMITS ARE REAL. The beam position is compared as
// {vpos[7:0], hpos[7:0]} -- the horizontal counter is already in colour
// clocks -- against {VP, HP, 0}. So HP's seven bits cover the
// horizontal byte with its low bit forced to zero: a copper wait lands
// on an EVEN colour clock, never an odd one. And vpos[8] takes no part,
// so a list cannot wait past line 255 without the usual trick of
// waiting twice. Both are properties of the chip, not omissions here.
//
// There is no colour-clock enable input either. The copper advances when
// it is GRANTED A DMA SLOT, so dma_ack is its pacing; adding a cck
// would let it run when it had no bus.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_copper #(
    // 0 = OCS: CDANG opens $040..$07E. 1 = ECS or AGA: CDANG opens all.
    parameter int ECS = 0
) (
    input  var logic         clk,
    input  var logic         rst,

    // Register writes from the CPU (and from the copper itself, fed
    // back by the chip level).
    input  var logic         we,
    input  var logic [8:1]   addr,
    input  var logic [15:0]  din,

    input  var logic         dma_ena,       // DMACON COPEN and DMAEN
    input  var logic [8:0]   vpos,
    input  var logic [8:0]   hpos,
    input  var logic         blitter_busy,
    input  var logic         vblank_start,  // restart from COP1LC

    // Instruction fetch. One word per grant.
    output var logic         dma_req,
    output var logic [20:1]  dma_addr,
    input  var logic [15:0]  dma_data,
    input  var logic         dma_ack,

    // The register write a MOVE performs.
    output var logic         cop_we,
    output var logic [8:1]   cop_addr,
    output var logic [15:0]  cop_data
);

    localparam logic [8:0] A_COP1LCH = 9'h080;
    localparam logic [8:0] A_COP1LCL = 9'h082;
    localparam logic [8:0] A_COP2LCH = 9'h084;
    localparam logic [8:0] A_COP2LCL = 9'h086;
    localparam logic [8:0] A_COPJMP1 = 9'h088;
    localparam logic [8:0] A_COPJMP2 = 9'h08A;
    localparam logic [8:0] A_COPCON  = 9'h02E;

    logic [20:1] cop1lc, cop2lc, pc;
    logic        cdang;
    logic [15:0] ir1;

    wire wr_1ch = we & (addr == A_COP1LCH[8:1]);
    wire wr_1cl = we & (addr == A_COP1LCL[8:1]);
    wire wr_2ch = we & (addr == A_COP2LCH[8:1]);
    wire wr_2cl = we & (addr == A_COP2LCL[8:1]);
    wire jmp1   = we & (addr == A_COPJMP1[8:1]);
    wire jmp2   = we & (addr == A_COPJMP2[8:1]);
    wire wr_con = we & (addr == A_COPCON[8:1]);

    always_ff @(posedge clk) begin
        if (rst) begin
            cop1lc <= '0;
            cop2lc <= '0;
            cdang  <= 1'b0;
        end else begin
            // The high words carry the top address bits; a 512 KB chip
            // RAM needs 19, and the registers are 3 bits wider than
            // that for the 2 MB machines.
            if (wr_1ch) cop1lc[20:16] <= din[4:0];
            if (wr_1cl) cop1lc[15:1]  <= din[15:1];
            if (wr_2ch) cop2lc[20:16] <= din[4:0];
            if (wr_2cl) cop2lc[15:1]  <= din[15:1];
            if (wr_con) cdang <= din[1];
        end
    end

    // ---- the state machine ------------------------------------------------
    typedef enum logic [2:0] {
        ST_FETCH1,     // get the first word
        ST_FETCH2,     // get the second word
        ST_EXEC,       // decide what it was
        ST_WAIT,       // hold until the beam arrives
        ST_WAKE,       // the cycle a finished WAIT costs before the next fetch
        ST_SKIPPED,    // throw away the next instruction
        ST_HALT        // an illegal MOVE: wait for COPJMP or vertical blank
    } state_t;

    state_t state;
    logic   skip_next;

    // ---- the beam comparison ------------------------------------------------
    //
    // Vertical above horizontal as one 16-bit number, compared through
    // the mask. The vertical mask's top bit is always set.
    wire [15:0] beam  = {vpos[7:0], hpos[7:0]};
    wire [15:0] want  = {ir1[15:8], ir1[7:1], 1'b0};
    wire [15:0] mask  = {1'b1, dma_data[14:8], dma_data[7:1], 1'b0};
    wire        bfd   = dma_data[15];

    wire beam_reached = ((beam & mask) >= (want & mask))
                      & (bfd | ~blitter_busy);

    // For a WAIT already in progress the mask and BFD come from the
    // latched second word rather than the bus.
    logic [15:0] wait_mask;
    logic        wait_bfd;

    wire wait_done = ((beam & wait_mask) >= (want & wait_mask))
                   & (wait_bfd | ~blitter_busy);

    // ---- CDANG -------------------------------------------------------------
    //
    // $080 and above always; with CDANG, $040 and above on OCS and
    // everything on ECS. The addresses here are word addresses (bits
    // 8..1), so $040 is 8'h20 and $080 is 8'h40.
    wire [8:1] move_dest = ir1[8:1];
    wire       dest_ok   = (move_dest >= 8'h40)
                         | (cdang & ((ECS != 0) | (move_dest >= 8'h20)));

    always_ff @(posedge clk) begin
        if (rst) begin
            state     <= ST_FETCH1;
            pc        <= '0;
            ir1       <= 16'd0;
            skip_next <= 1'b0;
            dma_req   <= 1'b0;
            cop_we    <= 1'b0;
            cop_addr  <= 8'd0;
            cop_data  <= 16'd0;
            wait_mask <= 16'd0;
            wait_bfd  <= 1'b0;
        end else begin
            cop_we <= 1'b0;

            // A strobe to either COPJMP loads the PC and restarts. So
            // does the start of vertical blank, from list 1 -- which is
            // why a copper list runs again every frame without being
            // told to.
            if (jmp1 || vblank_start) begin
                pc        <= cop1lc;
                state     <= ST_FETCH1;
                skip_next <= 1'b0;
                dma_req   <= 1'b0;
            end else if (jmp2) begin
                pc        <= cop2lc;
                state     <= ST_FETCH1;
                skip_next <= 1'b0;
                dma_req   <= 1'b0;
            end else if (!dma_ena) begin
                // Copper DMA off: stop asking, and stay where we are.
                dma_req <= 1'b0;
            end else begin
                unique case (state)

                ST_FETCH1: begin
                    dma_addr <= pc;
                    dma_req  <= 1'b1;
                    if (dma_ack) begin
                        ir1     <= dma_data;
                        pc      <= pc + 20'd1;
                        dma_req <= 1'b0;
                        state   <= ST_FETCH2;
                    end
                end

                ST_FETCH2: begin
                    dma_addr <= pc;
                    dma_req  <= 1'b1;
                    if (dma_ack) begin
                        pc      <= pc + 20'd1;
                        dma_req <= 1'b0;

                        if (skip_next) begin
                            // This whole instruction is thrown away.
                            skip_next <= 1'b0;
                            state     <= ST_FETCH1;
                        end else if (!ir1[0]) begin
                            // MOVE. The write happens unless CDANG
                            // forbids the destination, and then the
                            // copper halts.
                            if (dest_ok) begin
                                cop_we   <= 1'b1;
                                cop_addr <= move_dest;
                                cop_data <= dma_data;
                                state    <= ST_FETCH1;
                            end else begin
                                state    <= ST_HALT;
                            end
                        end else if (!dma_data[0]) begin
                            // WAIT. Latch the mask and hold.
                            wait_mask <= mask;
                            wait_bfd  <= bfd;
                            state     <= ST_WAIT;
                        end else begin
                            // SKIP: if the beam is already past, the
                            // next instruction is discarded.
                            skip_next <= beam_reached;
                            state     <= ST_FETCH1;
                        end
                    end
                end

                ST_WAIT: begin
                    dma_req <= 1'b0;
                    if (wait_done)
                        state <= ST_WAKE;
                end

                // A FINISHED WAIT COSTS A COPPER CYCLE before the next
                // fetch: the comparison is registered and the copper
                // wakes up in its next slot, not in the cycle the beam
                // arrives (minimig's agnus_copper.v keeps the same dummy
                // cycle, "needed for copperlists that wait for vertical
                // beamcounter rollover"). That is what makes the PAL
                // idiom WAIT $FFDF / WAIT $2C01 work: woken at $DE, the
                // copper spends $E0, fetches at $E2 and the next line,
                // and compares the second WAIT on line 256 -- low byte
                // $00, still short of $2C. Without the cycle the second
                // WAIT was compared on line 255, passed at once, and
                // Super Stardust's "display off at line $12C" landed on
                // line 256, cutting the bottom 45 lines off its screen.
                // The slot is taken and not used, as minimig's is not
                // given to anyone else either.
                ST_WAKE: begin
                    dma_addr <= pc;
                    dma_req  <= 1'b1;
                    if (dma_ack) begin
                        dma_req <= 1'b0;
                        state   <= ST_FETCH1;
                    end
                end

                ST_HALT: dma_req <= 1'b0;

                default: state <= ST_FETCH1;

                endcase
            end
        end
    end

endmodule

`default_nettype wire
