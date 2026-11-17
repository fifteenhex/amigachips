#!/usr/bin/env bash
# mutants-paula_dmal.sh - the five DMA requests on one pin.
#
# The one that matters is the OR: five requests on one wire with no slot
# alignment passes a test that only ever has one channel asking, and in
# a machine it serves one channel's request with another's slot. With
# four different audio periods that is one channel playing another's
# samples at the wrong rate, intermittently.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=paula_dmal
MUT_TB=tb/tb_paula_dmal.cpp
MUT_SRC="paula8364/paula_dmal.sv"
MUT_INC="common paula8364"
trap mut_cleanup EXIT
mut_init

mutate "the five requests are simply ORed together" paula8364/paula_dmal.sv '
s = s.replace("""    assign dmal = (in_disk  & dsk_req)
                | (in_audio & aud_req[aud_ch]);""",
"""    assign dmal = dsk_req | (aud_req != 4\x27b0000);""")
'

mutate "any audio request is served in any audio slot" paula8364/paula_dmal.sv '
s = s.replace("                | (in_audio & aud_req[aud_ch]);",
              "                | (in_audio & (aud_req != 4\x27b0000));")
'

mutate "the channel is taken from the wrong bits of the offset" paula8364/paula_dmal.sv '
s = s.replace("    wire [1:0] aud_ch = aud_off[2:1];", "    wire [1:0] aud_ch = aud_off[1:0];")
'

mutate "the channels are in the opposite order" paula8364/paula_dmal.sv '
s = s.replace("    wire [1:0] aud_ch = aud_off[2:1];", "    wire [1:0] aud_ch = ~aud_off[2:1];")
'

mutate "the slots are on odd colour clocks" paula8364/paula_dmal.sv '
s = s.replace("    wire even_slot = ~hcount[0];", "    wire even_slot = hcount[0];")
'

mutate "every colour clock is a slot" paula8364/paula_dmal.sv '
s = s.replace("    wire even_slot = ~hcount[0];", "    wire even_slot = 1\x27b1;")
'

mutate "the audio window is too wide" paula8364/paula_dmal.sv '
s = s.replace("    wire in_audio = even_slot & (aud_off < 9\x27d8);    // four slots",
              "    wire in_audio = even_slot & (aud_off < 9\x27d10);")
'

mutate "the disk gets four slots" paula8364/paula_dmal.sv '
s = s.replace("    wire in_disk  = even_slot & (dsk_off < 9\x27d6);    // three slots",
              "    wire in_disk  = even_slot & (dsk_off < 9\x27d8);")
'

mutate "the audio slots are where the disk's are" paula8364/paula_dmal.sv '
s = s.replace("    parameter int SLOT_AUDIO = 14    // 4 slots: 14, 16, 18, 20",
              "    parameter int SLOT_AUDIO = 8")
'

mutate "the line counter is not reset by STRHOR" paula8364/paula_dmal.sv '
s = s.replace("        else if (strhor)\n            hcount <= 9\x27d0;",
              "        else if (1\x27b0)\n            hcount <= 9\x27d0;")
'

mutate "the counter runs on every clock, not every colour clock" paula8364/paula_dmal.sv '
s = s.replace("        else if (cck)\n            hcount <= hcount + 9\x27d1;",
              "        else\n            hcount <= hcount + 9\x27d1;")
'

mutate "DMAL is latched rather than a level" paula8364/paula_dmal.sv '
s = s.replace("""    assign dmal = (in_disk  & dsk_req)
                | (in_audio & aud_req[aud_ch]);""",
"""    logic dmal_q;
    always_ff @(posedge clk)
        if (rst)          dmal_q <= 1\x27b0;
        else if (strhor)  dmal_q <= 1\x27b0;
        else if (cck)     dmal_q <= dmal_q | dsk_req | (aud_req != 4\x27b0000);
    assign dmal = dmal_q & (in_disk | in_audio);""")
'

mut_summary
