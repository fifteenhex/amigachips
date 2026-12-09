#!/usr/bin/env bash
# mutants-paula-audio.sh - the audio channels' plausible bugs.
#
# Audio's problem is that almost everything wrong with it still makes a
# noise, so these are mostly the mistakes that sound nearly right:
# swapped byte order, a played pointer-reload word, a clamped volume
# that wraps instead, channels on the wrong side.
#
# See tb/mutate-lib.sh for why this exists at all.
#
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh

MUT_TOP=paula_audio
MUT_TB=tb/tb_paula_audio.cpp
MUT_SRC="paula8364/paula_audio.sv paula8364/paula_audio_channel.sv"
MUT_INC="common paula8364"

trap mut_cleanup EXIT
mut_init

mutate "low byte plays first" paula8364/paula_audio_channel.sv '
s = s.replace("assign sample = penhi ? datbuf[15:8] : datbuf[7:0];",
              "assign sample = penhi ? datbuf[7:0] : datbuf[15:8];")
'

mutate "the pointer-reload word is played" paula8364/paula_audio_channel.sv '
s = s.replace("""                next     = ST_DMA2;
                dr       = 1\x27b1;
                ir       = 1\x27b1;
                lencount = ~lenfin;""",
"""                next     = ST_DMA2;
                dr       = 1\x27b1;
                ir       = 1\x27b1;
                pbufld   = 1\x27b1;
                lencount = ~lenfin;""")
'

mutate "no pointer reload requested on DMA start" paula8364/paula_audio_channel.sv '
s = s.replace("                dmasen    = 1\x27b1;", "                dmasen    = 1\x27b0;")
'

mutate "period counter not reloaded between bytes" paula8364/paula_audio_channel.sv '
s = s.replace("""            if (perfin) begin
                next      = ST_PLAY_LO;
                percntrld = 1\x27b1;""",
"""            if (perfin) begin
                next      = ST_PLAY_LO;
                percntrld = 1\x27b0;""")
'

mutate "period expires at 0 instead of 1" paula8364/paula_audio_channel.sv '
s = s.replace("wire perfin = (percnt == 16\x27d1) & cck;",
              "wire perfin = (percnt == 16\x27d0) & cck;")
'

mutate "sample not sign extended" paula8364/paula_audio.sv '
s = s.replace("            ss = {{8{s[7]}}, s};", "            ss = {8\x27b0, s};")
'

mutate "volume masked to 6 bits, so 64 is silent" paula8364/paula_audio.sv '
s = s.replace("            vclamp = v[6] ? 7\x27d64 : {1\x27b0, v[5:0]};",
              "            vclamp = {1\x27b0, v[5:0]};")
'

mutate "volume wraps instead of clamping" paula8364/paula_audio.sv '
s = s.replace("            vclamp = v[6] ? 7\x27d64 : {1\x27b0, v[5:0]};",
              "            vclamp = v;")
'

mutate "channel 3 on the right instead of the left" paula8364/paula_audio.sv '
s = s.replace("""              + (is_mod[3] ? 16\x27sd0 : scale(samp[3], vol[3]));
        right = (is_mod[1] ? 16\x27sd0 : scale(samp[1], vol[1]))
              + (is_mod[2] ? 16\x27sd0 : scale(samp[2], vol[2]));""",
"""              + (is_mod[2] ? 16\x27sd0 : scale(samp[2], vol[2]));
        right = (is_mod[1] ? 16\x27sd0 : scale(samp[1], vol[1]))
              + (is_mod[3] ? 16\x27sd0 : scale(samp[3], vol[3]));""")
'

mutate "both sides carry every channel" paula8364/paula_audio.sv '
s = s.replace("""        right = (is_mod[1] ? 16\x27sd0 : scale(samp[1], vol[1]))
              + (is_mod[2] ? 16\x27sd0 : scale(samp[2], vol[2]));""",
"""        right = left;""")
'

mutate "all four channels share one register decode" paula8364/paula_audio.sv '
s = s.replace("        wire sel = we & (addr[8:4] == 5\x27(5\x27d10 + ch));",
              "        wire sel = we & (addr[8:6] == 3\x27b010);")
'

mutate "AUDxVOL and AUDxPER decoded to the same register" paula8364/paula_audio_channel.sv '
s = s.replace("wire wr_vol = we & (addr == A_VOL[3:1]);",
              "wire wr_vol = we & (addr == A_PER[3:1]);")
'

mutate "length counter never reloads, so the sample does not loop" paula8364/paula_audio_channel.sv '
s = s.replace("""            lencntrld = lenfin   & dmaena & datready;
            if (perfin && (dmaena || !int_pending)) begin""",
"""            lencntrld = 1\x27b0;
            if (perfin && (dmaena || !int_pending)) begin""")
'

mutate "DMA request never cleared by the horizontal strobe" paula8364/paula_audio_channel.sv '
s = s.replace("""        end else if (strhor) begin
            dma_req     <= 1\x27b0;""",
"""        end else if (strhor && 1\x27b0) begin
            dma_req     <= 1\x27b0;""")
'

mutate "DMA off does not return the channel to idle" paula8364/paula_audio_channel.sv '
s = s.replace("""        ST_DMA2: begin
            irq2_clr = 1\x27b1;
            if (!dmaena) begin
                next = ST_IDLE;
            end else if (datready) begin""",
"""        ST_DMA2: begin
            irq2_clr = 1\x27b1;
            if (1\x27b0) begin
                next = ST_IDLE;
            end else if (datready) begin""")
'

mutate "DMA off does not leave the first wait state" paula8364/paula_audio_channel.sv '
s = s.replace("""        ST_DMA1: begin
            irq2_clr = 1\x27b1;
            if (!dmaena) begin""",
"""        ST_DMA1: begin
            irq2_clr = 1\x27b1;
            if (1\x27b0) begin""")
'

mutate "CPU-driven playback raises no interrupt" paula8364/paula_audio_channel.sv '
s = s.replace("""                next   = ST_PLAY_HI;
                ir     = 1\x27b1;
                pbufld = 1\x27b1;""",
"""                next   = ST_PLAY_HI;
                ir     = 1\x27b0;
                pbufld = 1\x27b1;""")
'

mutate "CPU-driven playback asks Agnus for data anyway" paula8364/paula_audio_channel.sv '
s = s.replace("""                next   = ST_PLAY_HI;
                ir     = 1\x27b1;
                pbufld = 1\x27b1;""",
"""                next   = ST_PLAY_HI;
                ir     = 1\x27b1;
                dr     = 1\x27b1;
                pbufld = 1\x27b1;""")
'

mutate "reset leaves the output buffer alone" paula8364/paula_audio_channel.sv '
s = s.replace("""        if (rst)
            datbuf <= 16\x27d0;
        else if (pbufld && cck)""",
"""        if (1\x27b0)
            datbuf <= 16\x27d0;
        else if (pbufld && cck)""")
'

# ---- audio modulation ----------------------------------------------------

mutate "modulation does nothing" paula8364/paula_audio.sv '
s = s.replace("    wire [3:0] is_mod  = mod_per | mod_vol;",
              "    wire [3:0] is_mod  = 4\x27b0000;")
'

mutate "a modulating channel is still heard" paula8364/paula_audio.sv '
s = s.replace("""        left  = (is_mod[0] ? 16\x27sd0 : scale(samp[0], vol[0]))
              + (is_mod[3] ? 16\x27sd0 : scale(samp[3], vol[3]));
        right = (is_mod[1] ? 16\x27sd0 : scale(samp[1], vol[1]))
              + (is_mod[2] ? 16\x27sd0 : scale(samp[2], vol[2]));""",
"""        left  = scale(samp[0], vol[0]) + scale(samp[3], vol[3]);
        right = scale(samp[1], vol[1]) + scale(samp[2], vol[2]);""")
'

mutate "the period and volume bits swap" paula8364/paula_audio.sv '
s = s.replace("""    wire [3:0] mod_per = {1\x27b0, adkcon_mod[6:4]};   // channel n -> n+1
    wire [3:0] mod_vol = {1\x27b0, adkcon_mod[2:0]};""",
"""    wire [3:0] mod_per = {1\x27b0, adkcon_mod[2:0]};   // channel n -> n+1
    wire [3:0] mod_vol = {1\x27b0, adkcon_mod[6:4]};""")
'

mutate "a modulating word lands in the wrong register" paula8364/paula_audio.sv '
s = s.replace("                                 : (want_per ? 3\x27d3 : 3\x27d4);",
              "                                 : (want_per ? 3\x27d4 : 3\x27d3);")
'

mutate "the modulation goes to the wrong channel" paula8364/paula_audio.sv '
s = s.replace("""        wire from_below = (ch > 0) && is_mod[(ch > 0) ? ch - 1 : 0]
                                  && dat_wr[(ch > 0) ? ch - 1 : 0];""",
"""        wire from_below = is_mod[ch] && dat_wr[ch];""")
'

mutate "with both bits set only the volume is used" paula8364/paula_audio.sv '
s = s.replace("        wire want_per = (below_per && below_vol) ? ~below_ph : below_per;",
              "        wire want_per = (below_per && below_vol) ? 1\x27b0 : below_per;")
'

mutate "with both bits set only the period is used" paula8364/paula_audio.sv '
s = s.replace("        wire want_per = (below_per && below_vol) ? ~below_ph : below_per;",
              "        wire want_per = (below_per && below_vol) ? 1\x27b1 : below_per;")
'

mutate "the alternation does not alternate" paula8364/paula_audio.sv '
s = s.replace("                mod_phase[ch] <= ~mod_phase[ch];",
              "                mod_phase[ch] <= mod_phase[ch];")
'

mutate "the alternation starts with the volume" paula8364/paula_audio.sv '
s = s.replace("        wire want_per = (below_per && below_vol) ? ~below_ph : below_per;",
              "        wire want_per = (below_per && below_vol) ? below_ph : below_per;")
'

# NOT MUTATED. Ungating the register address for a modulating channel
# only differs for a channel that is BOTH a modulator and modulated --
# channel 1 with USE0V1 and USE1V2 set -- and what it changes there is
# which of two registers gets a word that is overwritten either way.
# The mutation below says the load-bearing half of it instead: a
# modulating channel must still SEE its own data word, because that is
# what keeps its DMA running and its own period is the modulation rate.
mutate "a modulating channel no longer sees its own data word" paula8364/paula_audio.sv '
s = s.replace("        wire       ch_we   = sel | from_below;",
              "        wire       ch_we   = (is_mod[ch] ? 1\x27b0 : sel) | from_below;")
'

mutate "the interrupt is a level between colour clocks" paula8364/paula_audio_channel.sv '
s = s.replace("    assign int_req = ir & cck;", "    assign int_req = ir;")
'

mut_summary
