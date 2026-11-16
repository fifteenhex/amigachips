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

module paula_audio (
    input  var logic        clk,
    input  var logic        rst,
    input  var logic        cck,

    // ---- register writes: channel from addr[7:4], register from addr[3:1]
    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,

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

    for (genvar ch = 0; ch < 4; ch++) begin : g_ch
        wire sel = we & (addr[8:4] == 5'(5'd10 + ch));

        paula_audio_channel u_ch (
            .clk         (clk),
            .rst         (rst),
            .cck         (cck),
            .we          (sel),
            .addr        (addr[3:1]),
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
        left  = scale(samp[0], vol[0]) + scale(samp[3], vol[3]);
        right = scale(samp[1], vol[1]) + scale(samp[2], vol[2]);
    end

endmodule

`default_nettype wire
