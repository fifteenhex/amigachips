// paula_audio_channel.sv - one of Paula's four audio channels.
//
// Each channel is a small DMA engine and a two-byte shift-out: Agnus
// fetches a 16-bit word into AUDxDAT, and the channel plays its high
// byte then its low byte, each for AUDxPER colour clocks, scaled by
// AUDxVOL. When AUDxLEN words have gone by it raises its interrupt and
// starts the sample again.
//
// REGISTERS (per channel; channel 0 is at $DFF0A0, and the channels are
// 16 bytes apart, so the same three address bits select within each)
//
//   $x4 AUDxLEN  length in WORDS, not bytes
//   $x6 AUDxPER  period: colour clocks per sample
//   $x8 AUDxVOL  volume, 0..64
//   $xA AUDxDAT  the data word (written by DMA, or by the CPU)
//
// AUDxLCH/AUDxLCL -- the sample pointer at $x0/$x2 -- are not here.
// They live in Agnus, which owns every DMA pointer in the machine; this
// channel asks for a word with dma_req and asks for the pointer to be
// reloaded with dma_special.
//
// THE STATE MACHINE is the one in the Hardware Reference Manual's audio
// state diagram, and the state encodings below are the ones the real
// machine uses rather than a tidy 0,1,2,3,4 -- they are a Gray code, so
// only one bit changes per transition. Keeping them means a logic
// analyser trace from a real Paula can be compared against this
// directly.
//
// Two things in it are easy to get wrong and are tested:
//
//   * THE FIRST WORD AFTER DMA IS SWITCHED ON IS THROWN AWAY. It is
//     fetched only so that Agnus reloads the pointer from AUDxLCH/LCL,
//     which is why state 1 sets no pbufld. A channel that played it
//     would emit one word of whatever preceded the sample in memory at
//     the start of every note.
//   * THE HIGH BYTE PLAYS FIRST. Getting this backwards does not sound
//     obviously wrong -- it is a sample played with its byte pairs
//     swapped, which is noise at the right pitch.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module paula_audio_channel #(
    // A FAST CPU'S DMA WAIT. A real Paula sees AUDxEN only at the end
    // of a sample period: switched off and back on inside one, the
    // channel never went idle and carries on with the sample it had,
    // so the new AUDxLC is not taken until that sample ends -- by when
    // a replay routine has usually written the loop pointers over it,
    // and the note is lost. Replays written for a 7 MHz 68000 rely on
    // the code between the two DMACON writes taking longer than that;
    // on a fast CPU it does not. With this set, a channel that saw its
    // DMA go off and back on while playing restarts at once, as WinUAE
    // does for a fast CPU (audio.cpp, the "DMA wait hack"). Off is the
    // chip; the A4000 build sets it, because its 68040 is quick enough
    // to lose Oscar's notes.
    parameter bit DMAOFF_RESTART = 1'b0
) (
    input  var logic        clk,
    input  var logic        rst,        // synchronous, active high

    input  var logic        cck,        // colour clock enable (3.55 MHz)

    // ---- register writes ----
    input  var logic        we,
    input  var logic [3:1]  addr,       // register offset bits 3..1
    input  var logic [15:0] din,

    input  var logic        dmaena,     // this channel's DMA enable
    input  var logic        int_pending,// AUDxIP, from the interrupt controller
    input  var logic        strhor,     // horizontal strobe: clears dma_req

    // ---- outputs ----
    output var logic [6:0]  volume,
    output var logic [7:0]  sample,     // signed
    output var logic        int_req,
    output var logic        dma_req,    // to Agnus: fetch a word
    output var logic        dma_special // to Agnus: reload the pointer
);

    localparam logic [3:0] A_LEN = 4'h4;
    localparam logic [3:0] A_PER = 4'h6;
    localparam logic [3:0] A_VOL = 4'h8;
    localparam logic [3:0] A_DAT = 4'hA;

    wire wr_len = we & (addr == A_LEN[3:1]);
    wire wr_per = we & (addr == A_PER[3:1]);
    wire wr_vol = we & (addr == A_VOL[3:1]);
    wire wr_dat = we & (addr == A_DAT[3:1]);

    logic [15:0] audlen, audper, auddat, datbuf;
    logic [6:0]  audvol;
    logic [15:0] percnt, lencnt;
    logic        datready;     // AUDxDAT has been written since the last cck

    // ---- registers -----------------------------------------------------
    always_ff @(posedge clk) begin
        if (rst) begin
            audlen <= 16'd0;
            audper <= 16'd0;
            audvol <= 7'd0;
            auddat <= 16'd0;
        end else begin
            if (wr_len) audlen <= din;
            if (wr_per) audper <= din;
            if (wr_vol) audvol <= din[6:0];
            if (wr_dat) auddat <= din;
        end
    end

    assign volume = audvol;

    // AUDxDAT-was-written, held until the next colour clock so the state
    // machine -- which only moves on cck -- cannot miss it.
    always_ff @(posedge clk) begin
        if (rst)
            datready <= 1'b0;
        else if (wr_dat)
            datready <= 1'b1;
        else if (cck)
            datready <= 1'b0;
    end

    // ---- the state machine ---------------------------------------------
    //
    // Gray-coded, as in the real chip. STATE_3 and STATE_4 are the two
    // halves of a word being played.
    typedef enum logic [2:0] {
        ST_IDLE    = 3'b000,   // nothing playing
        ST_DMA1    = 3'b001,   // waiting for the word that reloads the pointer
        ST_DMA2    = 3'b011,   // waiting for the first word of sample
        ST_PLAY_HI = 3'b010,   // high byte on the output
        ST_PLAY_LO = 3'b110    // low byte on the output
    } state_t;

    state_t state, next;

    // Control signals decoded from the state. Declared here because the
    // counters below use them.
    logic dr;          // AUDxDR: ask Agnus for a word
    logic ir;          // AUDxIR: raise the channel's interrupt
    logic dmasen;      // ask Agnus to reload the pointer
    logic lencntrld, lencount;
    logic percntrld, percount;
    logic pbufld;      // move AUDxDAT into the output buffer
    logic penhi;       // 1 = high byte on the output
    logic irq2_set, irq2_clr;

    wire perfin = (percnt == 16'd1) & cck;
    wire lenfin = (lencnt == 16'd1) & cck;

    // ---- counters -------------------------------------------------------
    always_ff @(posedge clk) begin
        if (rst)
            percnt <= 16'd0;
        else if (percntrld && cck)
            percnt <= audper;
        else if (percount && cck)
            percnt <= percnt - 16'd1;
    end

    always_ff @(posedge clk) begin
        if (rst)
            lencnt <= 16'd0;
        else if (lencntrld && cck)
            lencnt <= audlen;
        else if (lencount && cck)
            lencnt <= lencnt - 16'd1;
    end

    // ---- the output buffer and sample ------------------------------------
    always_ff @(posedge clk) begin
        if (rst)
            datbuf <= 16'd0;
        else if (pbufld && cck)
            datbuf <= auddat;
    end

    // High byte first. See the note at the top.
    assign sample = penhi ? datbuf[15:8] : datbuf[7:0];

    // ---- DMA request -----------------------------------------------------
    //
    // Held until Agnus takes it at the horizontal strobe, because a
    // request is serviced in a fixed DMA slot later in the scanline
    // rather than immediately.
    always_ff @(posedge clk) begin
        if (rst) begin
            dma_req     <= 1'b0;
            dma_special <= 1'b0;
        end else if (dr && cck) begin
            dma_req     <= 1'b1;
            dma_special <= dmasen | lenfin;
        end else if (strhor) begin
            dma_req     <= 1'b0;
            dma_special <= 1'b0;
        end
    end

    // ---- the deferred interrupt -------------------------------------------
    //
    // When the length counter runs out mid-word the interrupt is not
    // raised until the word currently playing has finished, so this
    // remembers it. Raising it early would have software swap the sample
    // pointer while the last word was still being played.
    logic irq2;

    always_ff @(posedge clk) begin
        if (rst)
            irq2 <= 1'b0;
        else if (cck) begin
            if (irq2_set)
                irq2 <= 1'b1;
            else if (irq2_clr)
                irq2 <= 1'b0;
        end
    end

    // On the colour clock that takes the transition and on no other. The
    // interrupt controller sets AUDxIP from this on every clock, and
    // AUDxIP feeds back into the state machine: idle raises ir from a
    // written AUDxDAT the moment it is written, so a level here set
    // AUDxIP before the colour clock came, and the !int_pending the
    // transition waits for was then false -- the interrupt raised, the
    // word dropped and the channel still idle, once per CPU write.
    assign int_req = ir & cck;

    // DMA off at the last colour clock while playing (DMAOFF_RESTART
    // only). One clock is enough: the restart is taken on the first
    // colour clock DMA is back.
    logic off_seen;
    wire  playing = (state == ST_PLAY_HI) || (state == ST_PLAY_LO);
    always_ff @(posedge clk) begin
        if (rst || !DMAOFF_RESTART)
            off_seen <= 1'b0;
        else if (cck)
            off_seen <= playing & ~dmaena;
    end
    wire restart = DMAOFF_RESTART && playing && off_seen && dmaena;

    always_ff @(posedge clk) begin
        if (rst)
            state <= ST_IDLE;
        else if (cck)
            state <= next;
    end

    // ---- transitions -------------------------------------------------------
    always_comb begin
        // Defaults: do nothing, stay put.
        next      = state;
        dr        = 1'b0;
        ir        = 1'b0;
        dmasen    = 1'b0;
        lencntrld = 1'b0;
        lencount  = 1'b0;
        percntrld = 1'b0;
        percount  = 1'b0;
        pbufld    = 1'b0;
        penhi     = 1'b0;
        irq2_set  = 1'b0;
        irq2_clr  = 1'b0;

        if (restart) begin
            // DMA went off and came back inside a sample period: start
            // again from AUDxLC, as if the channel had gone idle.
            next = ST_IDLE;
        end else
        unique case (state)

        ST_IDLE: begin
            percntrld = 1'b1;
            irq2_clr  = 1'b1;
            if (dmaena) begin
                // DMA playback starts: ask for the pointer-reload word.
                next      = ST_DMA1;
                dr        = 1'b1;
                dmasen    = 1'b1;
                lencntrld = 1'b1;
            end else if (datready && !int_pending) begin
                // CPU-driven playback: the word just written is played
                // once and the interrupt asks for the next one.
                next   = ST_PLAY_HI;
                ir     = 1'b1;
                pbufld = 1'b1;
            end
        end

        ST_DMA1: begin
            irq2_clr = 1'b1;
            if (!dmaena) begin
                next = ST_IDLE;
            end else if (datready) begin
                // The word has arrived and is DISCARDED -- no pbufld.
                // It was fetched only to make Agnus reload the pointer.
                next     = ST_DMA2;
                dr       = 1'b1;
                ir       = 1'b1;
                lencount = ~lenfin;
            end
        end

        ST_DMA2: begin
            irq2_clr = 1'b1;
            if (!dmaena) begin
                next = ST_IDLE;
            end else if (datready) begin
                next      = ST_PLAY_HI;
                dr        = 1'b1;
                lencount  = ~lenfin;
                pbufld    = 1'b1;
                percntrld = 1'b1;
            end
        end

        ST_PLAY_HI: begin
            penhi     = 1'b1;
            irq2_set  = lenfin   & dmaena & datready;
            lencount  = ~lenfin  & dmaena & datready;
            lencntrld = lenfin   & dmaena & datready;
            if (perfin) begin
                next      = ST_PLAY_LO;
                percntrld = 1'b1;
            end else begin
                percount  = 1'b1;
            end
        end

        ST_PLAY_LO: begin
            irq2_set  = lenfin   & dmaena & datready;
            lencount  = ~lenfin  & dmaena & datready;
            lencntrld = lenfin   & dmaena & datready;
            if (perfin && (dmaena || !int_pending)) begin
                // On to the next word.
                next      = ST_PLAY_HI;
                dr        = dmaena;
                ir        = (irq2 & dmaena) | ~dmaena;
                irq2_clr  = irq2;
                pbufld    = 1'b1;
                percntrld = 1'b1;
            end else if (perfin && !dmaena && int_pending) begin
                // CPU-driven playback and the CPU has not kept up.
                next = ST_IDLE;
            end else begin
                percount = 1'b1;
            end
        end

        endcase
    end

endmodule

`default_nettype wire
