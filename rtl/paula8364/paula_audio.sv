// paula_audio.sv - Paula's four audio channels, volume and the mixer.
//
// Channels 0 and 3 are the LEFT output and channels 1 and 2 are the
// RIGHT one. That is not a convention anyone chose for sound reasons --
// it is how the pins came out -- and it is why Amiga music modules are
// written with the voices in that order.
//
// VOLUME is 0..64, not 0..63: AUDxVOL is 7 bits and the value 64
// (bit 6 set) means full scale, the same as 63 would scale to if the
// multiplier ran to 64. So bit 6 saturates the 6-bit field. A core that
// masked AUDxVOL to 6 bits would make every channel set to maximum
// volume -- which is most of them -- play silently.
//
// The product is a signed 8-bit sample times an unsigned 7-bit volume,
// giving a signed 15-bit result per channel; two channels sum into a
// 16-bit output per side.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module paula_audio #(
    parameter bit DMAOFF_RESTART = 1'b0    // see paula_audio_channel.sv
) (
    input  var logic        clk,
    input  var logic        rst,
    input  var logic        cck,

    // ---- register writes: channel from addr[7:4], register from addr[3:1]
    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,

    // ADKCON's low byte: the audio modulation bits. Bits 7..4 are
    // USE3PN, USE2P3, USE1P2, USE0P1 and bits 3..0 are USE3VN, USE2V3,
    // USE1V2, USE0V1 -- see below.
    input  var logic [7:0]  adkcon_mod,

    input  var logic [3:0]  dmaena,      // one bit per channel, from DMACON
    input  var logic [3:0]  int_pending, // AUD0..3 IP from the interrupt controller
    input  var logic        strhor,

    output var logic [3:0]  int_req,
    output var logic [3:0]  dma_req,
    output var logic [3:0]  dma_special,
    output var logic signed [15:0] left,
    output var logic signed [15:0] right
);

    // The four channels are at $0A0, $0B0, $0C0 and $0D0 -- 16 bytes
    // apart, so the channel is picked by byte-address bits 7..4, which
    // run 0xA, 0xB, 0xC, 0xD. In terms of `addr` (which carries byte
    // bits 8..1) that is addr[8:4] == 10 + channel. The register within
    // the channel is addr[3:1].
    logic [6:0] vol  [4];
    logic [7:0] samp [4];

    // ---- audio modulation ---------------------------------------------------
    //
    // A channel can be used to drive the PERIOD or the VOLUME of the
    // next channel up instead of making a sound of its own. That is
    // what ADKCON's low byte is for, and it is how an Amiga does
    // vibrato, tremolo and sweeps without the CPU touching a register:
    // channel n's sample data is written into channel n+1's AUDxPER or
    // AUDxVOL as it arrives.
    //
    //   bit 7  USE3PN     channel 3 modulating "channel 4", so nothing
    //   bit 6  USE2P3     channel 2 drives channel 3's period
    //   bit 5  USE1P2
    //   bit 4  USE0P1
    //   bit 3  USE3VN     likewise, and likewise nothing
    //   bit 2  USE2V3     channel 2 drives channel 3's volume
    //   bit 1  USE1V2
    //   bit 0  USE0V1
    //
    // THE MODULATING CHANNEL MAKES NO SOUND. Its DMA and its interrupt
    // carry on exactly as before -- it has to keep fetching, and its
    // own period decides how fast the modulation is applied -- but it
    // is taken out of the mixer. A core that left it in would add a
    // horrible buzz to anything using modulation, which is the sound of
    // raw period values being played as a waveform.
    //
    // With BOTH bits set for a pair the words ALTERNATE: period, then
    // volume, then period again. UNVERIFIED: that the period comes
    // first. The Hardware Reference Manual says the two are used
    // alternately and this is the order it implies; the phase resets
    // when the channel restarts, which is the only sync point there is.
    wire [3:0] mod_per = {1'b0, adkcon_mod[6:4]};   // channel n -> n+1
    wire [3:0] mod_vol = {1'b0, adkcon_mod[2:0]};
    wire [3:0] is_mod  = mod_per | mod_vol;

    // Which channel's AUDxDAT write is happening: Agnus writes the
    // fetched word there, and that write is what carries the data to
    // wherever it is going.
    logic [3:0] dat_wr;
    for (genvar ch = 0; ch < 4; ch++) begin : g_datwr
        assign dat_wr[ch] = we & (addr[8:4] == 5'(5'd10 + ch))
                               & (addr[3:1] == 3'd5);
    end

    // The alternation phase, one per channel: 0 means the next word is
    // a period and 1 means it is a volume.
    logic [3:0] mod_phase;

    for (genvar ch = 0; ch < 4; ch++) begin : g_phase
        always_ff @(posedge clk) begin
            if (rst)
                mod_phase[ch] <= 1'b0;
            else if (!is_mod[ch] || dma_special[ch])
                // Not modulating, or the channel has just restarted:
                // the next word is a period.
                mod_phase[ch] <= 1'b0;
            else if (dat_wr[ch] && mod_per[ch] && mod_vol[ch])
                mod_phase[ch] <= ~mod_phase[ch];
        end
    end

    for (genvar ch = 0; ch < 4; ch++) begin : g_ch
        wire sel = we & (addr[8:4] == 5'(5'd10 + ch));

        // A word arriving for the channel BELOW this one, when that
        // channel is modulating this one.
        wire from_below = (ch > 0) && is_mod[(ch > 0) ? ch - 1 : 0]
                                  && dat_wr[(ch > 0) ? ch - 1 : 0];

        // Which of this channel's registers it lands in. With both
        // bits set the phase decides; with one, that one.
        wire below_per = (ch > 0) && mod_per[(ch > 0) ? ch - 1 : 0];
        wire below_vol = (ch > 0) && mod_vol[(ch > 0) ? ch - 1 : 0];
        wire below_ph  = (ch > 0) && mod_phase[(ch > 0) ? ch - 1 : 0];

        wire want_per = (below_per && below_vol) ? ~below_ph : below_per;

        // AUDxPER is at offset $6 and AUDxVOL at $8, so addr[3:1] is 3
        // and 4. A normal CPU write wins over a modulation write in the
        // same cycle: software asking for something explicitly is more
        // likely to be what was meant than a sample word landing at the
        // same instant, and the real chip cannot be asked.
        wire       ch_we   = sel | from_below;
        wire [2:0] ch_addr = sel ? addr[3:1]
                                 : (want_per ? 3'd3 : 3'd4);

        paula_audio_channel #(.DMAOFF_RESTART(DMAOFF_RESTART)) u_ch (
            .clk         (clk),
            .rst         (rst),
            .cck         (cck),
            .we          (ch_we),
            .addr        (ch_addr),
            .din         (din),
            .dmaena      (dmaena[ch]),
            .int_pending (int_pending[ch]),
            .strhor      (strhor),
            .volume      (vol[ch]),
            .sample      (samp[ch]),
            .int_req     (int_req[ch]),
            .dma_req     (dma_req[ch]),
            .dma_special (dma_special[ch])
        );
    end

    // ---- volume ---------------------------------------------------------
    //
    // Signed sample times unsigned volume, with bit 6 of AUDxVOL
    // saturating the scale at 64.
    function automatic logic signed [15:0] scale(logic [7:0] s, logic [6:0] v);
        logic [6:0] vclamp;
        logic signed [15:0] ss;
        begin
            vclamp = v[6] ? 7'd64 : {1'b0, v[5:0]};
            ss = {{8{s[7]}}, s};
            scale = ss * $signed({2'b00, vclamp});
        end
    endfunction

    // Channels 0 and 3 left, 1 and 2 right -- see the note above.
    always_comb begin
        // A modulating channel is out of the mixer: it is driving
        // another channel's period or volume, not making a sound.
        left  = (is_mod[0] ? 16'sd0 : scale(samp[0], vol[0]))
              + (is_mod[3] ? 16'sd0 : scale(samp[3], vol[3]));
        right = (is_mod[1] ? 16'sd0 : scale(samp[1], vol[1]))
              + (is_mod[2] ? 16'sd0 : scale(samp[2], vol[2]));
    end

endmodule

`default_nettype wire
