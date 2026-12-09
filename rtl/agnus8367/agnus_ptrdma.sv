// agnus_ptrdma.sv - the sprite, audio and disk DMA pointers.
//
// Every DMA pointer in the machine lives in Agnus, which is why Paula
// and Denise have none: they ask for a word and Agnus decides where it
// comes from. This block holds the three families that are not
// bitplanes.
//
//   DSKPTH/L            $020/$022            the disk pointer
//   AUD0LCH/L..AUD3LCH/L $0A0/$0A2 ... $0D0/$0D2
//   SPR0PTH/L..SPR7PTH/L $120/$122 ... $13C/$13E
//
// SPRITE AND DISK POINTERS are plain counters: software sets them and
// each DMA grant advances one word.
//
// AUDIO IS DIFFERENT, and it is the reason this block is not just an
// array of counters. AUDxLC is a LOCATION register, not a pointer:
// Agnus keeps a separate working pointer per channel, and copies AUDxLC
// into it when the channel asks. That is what Paula's `dma_special`
// means -- it is the audio channel saying "this word is the one I
// fetched only to make you reload the pointer".
//
// This is why a sample loops seamlessly without the CPU touching
// anything: the channel runs its length counter out, asks for a reload,
// and Agnus puts the start address back. And it is why writing AUDxLC
// mid-sample does not jump immediately -- it takes effect at the next
// loop.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_ptrdma #(
    // A FAST CPU'S LOOP POINTER. Replays written for a 7 MHz 68000 switch
    // a channel's DMA on and then write AUDxLC with the sample's loop
    // start; on a 68000 that write lands after the channel's first DMA
    // slot, where Agnus copies AUDxLC into its pointer, so the note
    // starts at its beginning. A 68040 gets there first and the note
    // starts at its loop. With this set, the first reload after DMA comes
    // on takes AUDxLC as it was when DMACON turned the channel on, which
    // is what the replay meant (WinUAE's AUDxLC "HACK" for too fast a CPU
    // and some tracker players). Off is the chip.
    parameter bit AUD_LC_AT_ON = 1'b0
) (
    input  var logic         clk,
    input  var logic         rst,

    input  var logic         we,
    input  var logic [8:1]   addr,
    input  var logic [15:0]  din,

    // Grants from the slot allocator, one per client.
    input  var logic         dsk_ack,
    input  var logic [3:0]   aud_ack,
    input  var logic [3:0]   aud_reload,   // Paula's dma_special
    input  var logic [3:0]   aud_on,       // DMAEN & AUDxEN
    input  var logic [7:0]   spr_ack,

    // The address for whichever client is being granted this cycle.
    // PACKED, not unpacked arrays. yosys cannot parse an unpacked array
    // PORT at all -- it is a syntax error -- so a module with one is
    // not synthesisable by the open toolchain, which rather defeats the
    // object. Channel n's pointer is aud_addr[20*n +: 20] and sprite
    // n's is spr_addr[20*n +: 20]. Internal unpacked arrays are fine;
    // it is only ports.
    output var logic [20:1]      dsk_addr,
    output var logic [4*20-1:0]  aud_addr,
    output var logic [8*20-1:0]  spr_addr
);

    localparam logic [8:0] A_DSKPT  = 9'h020;
    localparam logic [8:0] A_AUD0LC = 9'h0A0;
    localparam logic [8:0] A_SPR0PT = 9'h120;

    // ---- the disk pointer ---------------------------------------------------
    logic [20:1] dskpt;

    always_ff @(posedge clk) begin
        if (rst)
            dskpt <= '0;
        else if (we && addr == A_DSKPT[8:1])
            dskpt[20:16] <= din[4:0];
        else if (we && addr == A_DSKPT[8:1] + 8'd1)
            dskpt[15:1] <= din[15:1];
        else if (dsk_ack)
            dskpt <= dskpt + 20'd1;
    end

    assign dsk_addr = dskpt;

    // ---- the audio pointers --------------------------------------------------
    //
    // Channel n's location register is at $0A0 + 16n, so the channel is
    // byte-address bits 7..4 minus $A, and bit 1 picks the high or low
    // word -- the same decode as Paula's audio registers.
    for (genvar n = 0; n < 4; n++) begin : g_aud
        logic [20:1] lc, ptr;

        // AUDxLC is at $0A0 + 16n, so the high word is 8n words past
        // AUD0LCH and the low word one beyond that.
        wire wr_hi = we & (addr == A_AUD0LC[8:1] + 8'(8 * n));
        wire wr_lo = we & (addr == A_AUD0LC[8:1] + 8'(8 * n + 1));

        always_ff @(posedge clk) begin
            if (rst)
                lc <= '0;
            else begin
                if (wr_hi) lc[20:16] <= din[4:0];
                if (wr_lo) lc[15:1]  <= din[15:1];
            end
        end

        // THE RELOAD HAPPENS AT THE FETCH, AFTER IT. aud_reload is the
        // special bit of Paula's request (DMASEN, or the length running
        // out); the slot fetches from the pointer as it stands and THEN
        // the pointer becomes AUDxLC instead of advancing -- minimig's
        // agnus_audiodma does the same, audpt <= dmas ? audlc : audpt+1.
        // Applied as soon as the bit was seen, the slot fetched AUDxLC's
        // word in place of the sample's last one: a click on every loop.
        // The first word after DMA comes on is thrown away by Paula
        // either way, which is what made the early reload look harmless.
        // AUD_LC_AT_ON: AUDxLC as it was when the channel came on, used by
        // the first reload after that and by no other.
        logic [20:1] lc_on;
        logic        on_q, armed;
        always_ff @(posedge clk) begin
            if (rst || !AUD_LC_AT_ON) begin
                on_q  <= 1'b0;
                armed <= 1'b0;
                lc_on <= '0;
            end else begin
                on_q <= aud_on[n];
                if (aud_on[n] && !on_q) begin
                    lc_on <= lc;
                    armed <= 1'b1;
                end else if (aud_ack[n] && aud_reload[n])
                    armed <= 1'b0;
            end
        end

        always_ff @(posedge clk) begin
            if (rst)
                ptr <= '0;
            else if (aud_ack[n])
                ptr <= aud_reload[n] ? (armed ? lc_on : lc) : ptr + 20'd1;
        end

        assign aud_addr[20*n +: 20] = ptr;
    end

    // ---- the sprite pointers --------------------------------------------------
    //
    // Sprite n's pointer is at $120 + 4n: two words each, so the sprite
    // number is byte-address bits 4..2 and bit 1 picks the half.
    for (genvar n = 0; n < 8; n++) begin : g_spr
        logic [20:1] ptr;

        // SPRxPT is at $120 + 4n: two words each, so the high word is
        // 2n words past SPR0PTH.
        wire wr_hi = we & (addr == A_SPR0PT[8:1] + 8'(2 * n));
        wire wr_lo = we & (addr == A_SPR0PT[8:1] + 8'(2 * n + 1));

        always_ff @(posedge clk) begin
            if (rst)
                ptr <= '0;
            else if (wr_hi)
                ptr[20:16] <= din[4:0];
            else if (wr_lo)
                ptr[15:1] <= din[15:1];
            else if (spr_ack[n])
                ptr <= ptr + 20'd1;
        end

        assign spr_addr[20*n +: 20] = ptr;
    end

endmodule

`default_nettype wire
