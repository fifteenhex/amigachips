// paula_dmal.sv - the five DMA requests multiplexed onto one pin.
//
// The Hardware Reference Manual's Appendix J gives Paula ONE DMA
// request pin -- 12, "DMA request line", an output -- and Paula has
// five things that ask for DMA: four audio channels and the disk. So
// they are multiplexed, and this is the multiplexer.
//
// HOW IT WORKS IS INFERRED, and the reasoning matters more than the
// result because the obvious alternative is wrong:
//
//   Agnus services a FIXED SLOT per channel -- audio channel 2 is
//   fetched in channel 2's slot and nowhere else -- and it samples ONE
//   wire. So Paula has to present THAT channel's request during THAT
//   channel's slot. An OR of the five would have Agnus fetch for
//   channel 0 when channel 3 was the one asking, and because the four
//   channels have different periods the symptom is not silence: it is
//   one channel playing another channel's samples at the wrong rate,
//   intermittently, depending on which periods happen to coincide.
//
// Which means Paula has to count the line, and it can: STRHOR marks
// the end of one and CCK is the colour clock. That is the only reason
// this chip needs a horizontal strobe at all beyond the pot counters --
// and it is why STRHOR also clears each audio channel's request, which
// is one request per channel per line, one slot per channel per line.
//
// THE SLOT POSITIONS ARE PARAMETERS AND MUST MATCH AGNUS'S. They are
// the chipset's numbers rather than either chip's, and Agnus's copy
// (rtl/agnus8367/agnus_dma.sv) explains why they cannot be nailed down
// from the manual: the positions are given only in Figure 6-9, which is
// an image, and published numbers disagree about where the horizontal
// counter starts.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module paula_dmal #(
    parameter int SLOT_DISK  = 9,    // 3 slots: 9, 11, 13
    parameter int SLOT_AUDIO = 15    // 4 slots: 15, 17, 19, 21
) (
    input  var logic       clk,
    input  var logic       rst,
    input  var logic       cck,         // colour clock enable
    input  var logic       strhor,      // the end of a scanline

    input  var logic [3:0] aud_req,     // the four audio channels
    input  var logic       dsk_req,     // and the disk

    output var logic       dmal,        // pin 12
    // Where on the line the counter thinks it is. Not a pin: it is
    // here so a testbench can say "slot 18" and mean it.
    output var logic [8:0] hcount
);

    // STRHOR marks the END of a line, so the counter reads 0 on the
    // colour clock after it -- colour clock 0 of the new line.
    always_ff @(posedge clk) begin
        if (rst)
            hcount <= 9'd0;
        else if (strhor)
            hcount <= 9'd0;
        else if (cck)
            hcount <= hcount + 9'd1;
    end

    // Every dedicated slot is on an ODD colour clock, as in Agnus -- the
    // parity of lores planes 1-4, which leaves the even ones for the
    // copper (agnus_dma.sv has the sources).
    wire fixed_par = hcount[0];

    wire [8:0] dsk_off = hcount - 9'(SLOT_DISK);
    wire [8:0] aud_off = hcount - 9'(SLOT_AUDIO);

    wire in_disk  = fixed_par & (dsk_off < 9'd6);    // three slots
    wire in_audio = fixed_par & (aud_off < 9'd8);    // four slots

    // Which audio channel owns this slot: the slots are in channel
    // order, two colour clocks apart.
    wire [1:0] aud_ch = aud_off[2:1];

    assign dmal = (in_disk  & dsk_req)
                | (in_audio & aud_req[aud_ch]);

endmodule

`default_nettype wire
