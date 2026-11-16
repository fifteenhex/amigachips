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
s = s.replace("""        left  = scale(samp[0], vol[0]) + scale(samp[3], vol[3]);
        right = scale(samp[1], vol[1]) + scale(samp[2], vol[2]);""",
"""        left  = scale(samp[0], vol[0]) + scale(samp[2], vol[2]);
        right = scale(samp[1], vol[1]) + scale(samp[3], vol[3]);""")
'

mutate "both sides carry every channel" paula8364/paula_audio.sv '
s = s.replace("        right = scale(samp[1], vol[1]) + scale(samp[2], vol[2]);",
              "        right = left;")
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

mut_summary
