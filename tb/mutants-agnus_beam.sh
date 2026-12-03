#!/usr/bin/env bash
# mutants-agnus_beam.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_beam
MUT_TB=tb/tb_agnus_beam.cpp
MUT_SRC="agnus8367/agnus_beam.sv"
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
mut_init

mutate "PAL line one colour clock too long" agnus8367/agnus_beam.sv '
s = s.replace("    parameter int H_LEN_PAL   = 227,", "    parameter int H_LEN_PAL   = 228,")
'

mutate "PAL frame one line too short" agnus8367/agnus_beam.sv '
s = s.replace("    parameter int V_LEN_PAL   = 312,", "    parameter int V_LEN_PAL   = 311,")
'

mutate "NTSC frame length used for PAL" agnus8367/agnus_beam.sv '
s = s.replace("""    wire [8:0] h_len_fixed = pal_mode
                           ? 9\x27(H_LEN_PAL)""",
"""    wire [8:0] h_len_fixed = pal_mode
                           ? 9\x27(H_LEN_NTSC + 1)""")
'

mutate "no NTSC half-line" agnus8367/agnus_beam.sv '
s = s.replace("    parameter bit NTSC_HALFLINE = 1\x27b1,", "    parameter bit NTSC_HALFLINE = 1\x27b0,")
'

mutate "NTSC line count used for PAL" agnus8367/agnus_beam.sv '
s = s.replace("""                                   : (pal_mode ? 11\x27(V_LEN_PAL)
                                               : 11\x27(V_LEN_NTSC)))""",
"""                                   : (pal_mode ? 11\x27(V_LEN_NTSC)
                                               : 11\x27(V_LEN_NTSC)))""")
'

mutate "the long frame applies when not interlaced" agnus8367/agnus_beam.sv '
s = s.replace("                      + 11\x27((lace && lof_q) ? 1 : 0);",
              "                      + 11\x27(lof_q ? 1 : 0);")
'

mutate "LOF toggles even when not interlaced" agnus8367/agnus_beam.sv '
s = s.replace("""                        if (lace)
                            lof_q <= ~lof_q;""", """                        lof_q <= ~lof_q;""")
'

mutate "VHPOSR reports the horizontal count halved" agnus8367/agnus_beam.sv '
s = s.replace("            dout = {v_rd[7:0], h_rd};", "            dout = {v_rd[7:0], 1\x27b0, h_rd[7:1]};")
'

mutate "VPOSR and VHPOSR swapped" agnus8367/agnus_beam.sv '
s = s.replace("        if (sel_vposr)", "        if (sel_vhposr)")
s = s.replace("        else if (sel_vhposr)", "        else if (sel_vposr)")
'

mutate "VPOSR invents a chip ID" agnus8367/agnus_beam.sv '
s = s.replace("                 : {lof_q, 7\x27b0000000, 7\x27b0000000, v_rd[8]};",
              "                 : {lof_q, 7\x27b0100000, 7\x27b0000000, v_rd[8]};")
'

mutate "the line strobe fires every colour clock" agnus8367/agnus_beam.sv '
s = s.replace("    assign line_start  = cck & h_last;", "    assign line_start  = cck;")
'

mutate "the frame strobe ignores the line" agnus8367/agnus_beam.sv '
s = s.replace("    assign frame_start = cck & h_last & v_last;",
              "    assign frame_start = cck & v_last;")
'

mutate "VHPOS cannot place the beam" agnus8367/agnus_beam.sv '
s = s.replace("""            if (wr_vhpos) begin
                v[7:0] <= din[15:8];""", """            if (1\x27b0) begin
                v[7:0] <= din[15:8];""")
'
# ---- ERSY, the external sync ------------------------------------------------
#
# From the A4000/A3000 Hardware Developer Notes chapter 15. Each of
# these is a genlocked Amiga that drifts against its source, or one that
# ignores the source entirely -- and the last one is an Amiga that
# stops dead with a genlock card fitted and the bit clear.

mutate "an externally reset line starts at 00" agnus8367/agnus_beam.sv '
s = s.replace("""                    if (hsy_act) begin
                        h     <= 9\x27d1;""",
"""                    if (hsy_act) begin
                        h     <= 9\x27d0;""")
'

mutate "a reset at the end of a short line still gives a long one" agnus8367/agnus_beam.sv '
s = s.replace("""                    if (hsy_act) begin
                        h     <= 9\x27d1;
                        lol_q <= 1\x27b0;""",
"""                    if (hsy_act) begin
                        h     <= 9\x27d1;""")
'

mutate "the counter is not held when a pulse fails to arrive" agnus8367/agnus_beam.sv '
s = s.replace("                    end else if (ersy && (pal_mode || lol_q)) begin",
              "                    end else if (1\x27b0) begin")
'

mutate "a short line is held too, not just a long one" agnus8367/agnus_beam.sv '
s = s.replace("                    end else if (ersy && (pal_mode || lol_q)) begin",
              "                    end else if (ersy) begin")
'

mutate "the hold never ends" agnus8367/agnus_beam.sv '
s = s.replace("                    if (hsy_act || ~ersy) begin\n                        h      <= 9\x27d1;",
              "                    if (1\x27b0) begin\n                        h      <= 9\x27d1;")
'

mutate "the hold resumes from 00, losing the skip" agnus8367/agnus_beam.sv '
s = s.replace("                    if (hsy_act || ~ersy) begin\n                        h      <= 9\x27d1;",
              "                    if (hsy_act || ~ersy) begin\n                        h      <= 9\x27d0;")
'

mutate "the external pins work without ERSY" agnus8367/agnus_beam.sv '
s = s.replace("""    wire hsy_act = ersy & ~hsy_n;
    wire vsy_act = ersy & ~vsy_n;""",
"""    wire hsy_act = ~hsy_n;
    wire vsy_act = ~vsy_n;""")
'

mutate "the vertical reset does nothing" agnus8367/agnus_beam.sv '
s = s.replace("""                    if (vsy_act) begin
                        v <= 11\x27d0;""",
"""                    if (1\x27b0) begin
                        v <= 11\x27d0;""")
'

mutate "the vertical reset is applied where the pulse arrives" agnus8367/agnus_beam.sv '
s = s.replace("""                    if (vsy_act) begin
                        v <= 11\x27d0;""",
"""                    if (1\x27b0) begin
                        v <= 11\x27d0;""")
s = s.replace("""                end else begin
                    h <= h + 9\x27d1;
                end""",
"""                end else begin
                    h <= h + 9\x27d1;
                    if (vsy_act) v <= 11\x27d0;
                end""")
'

mutate "the vertical reset does not set the long field" agnus8367/agnus_beam.sv '
s = s.replace("""                    if (vsy_act) begin
                        v <= 11\x27d0;
                        if (lace)
                            lof_q <= 1\x27b1;""",
"""                    if (vsy_act) begin
                        v <= 11\x27d0;""")
'

mutate "the long field is forced even when not interlaced" agnus8367/agnus_beam.sv '
s = s.replace("""                    if (vsy_act) begin
                        v <= 11\x27d0;
                        if (lace)
                            lof_q <= 1\x27b1;""",
"""                    if (vsy_act) begin
                        v <= 11\x27d0;
                        lof_q <= 1\x27b1;""")
'

# The other way round from the obvious: the pins are LEVELS, sampled at
# a line boundary, and an edge-triggered version misses a pulse of the
# documented width because the edge is four colour clocks earlier.
mutate "the sync pins are edges, not levels" agnus8367/agnus_beam.sv '
s = s.replace("""    wire hsy_act = ersy & ~hsy_n;
    wire vsy_act = ersy & ~vsy_n;""",
"""    logic hsy_q, vsy_q;
    always_ff @(posedge clk) begin
        hsy_q <= hsy_n;
        vsy_q <= vsy_n;
    end
    wire hsy_act = ersy & hsy_q & ~hsy_n;
    wire vsy_act = ersy & vsy_q & ~vsy_n;""")
'

# ---- the light pen ------------------------------------------------------
#
# The pen pulses /LP and Agnus latches where the beam was, reported
# through VPOSR and VHPOSR. Every mutation here is a machine whose pen
# reports a position the beam has already left -- which is the only
# thing a pen is for.

mutate "the light pen latches nothing" agnus8367/agnus_beam.sv '
s = s.replace("            if (lp_q && !lp_n && !lpendis && !lp_valid) begin",
              "            if (1\x27b0) begin")
'

mutate "the registers never report the latch" agnus8367/agnus_beam.sv '
s = s.replace("    wire        lp_show = lpen & lp_valid;",
              "    wire        lp_show = 1\x27b0;")
'

mutate "the registers report the latch whether software asked or not" agnus8367/agnus_beam.sv '
s = s.replace("    wire        lp_show = lpen & lp_valid;",
              "    wire        lp_show = lp_valid;")
'

mutate "the latch is reported before the pen has fired" agnus8367/agnus_beam.sv '
s = s.replace("    wire        lp_show = lpen & lp_valid;",
              "    wire        lp_show = lpen;")
'

mutate "the pen latches on the pin RISING, not falling" agnus8367/agnus_beam.sv '
s = s.replace("            if (lp_q && !lp_n && !lpendis && !lp_valid) begin",
              "            if (!lp_q && lp_n && !lpendis && !lp_valid) begin")
'

mutate "the pen latches on the level, so the last clock of the pulse wins" agnus8367/agnus_beam.sv '
s = s.replace("            if (lp_q && !lp_n && !lpendis && !lp_valid) begin",
              "            if (!lp_n && !lpendis) begin")
'

mutate "a later pulse in the same frame moves the latch" agnus8367/agnus_beam.sv '
s = s.replace("            if (lp_q && !lp_n && !lpendis && !lp_valid) begin",
              "            if (lp_q && !lp_n && !lpendis) begin")
'

mutate "the latch is never re-armed, so it is a one-shot" agnus8367/agnus_beam.sv '
s = s.replace("""            end else if (frame_start) begin
                lp_valid <= 1\x27b0;
            end""",
"""            end else if (1\x27b0) begin
                lp_valid <= 1\x27b0;
            end""")
'

mutate "the latch is re-armed every line, not every frame" agnus8367/agnus_beam.sv '
s = s.replace("""            end else if (frame_start) begin
                lp_valid <= 1\x27b0;
            end""",
"""            end else if (line_start) begin
                lp_valid <= 1\x27b0;
            end""")
'

mutate "the latch keeps the vertical position only" agnus8367/agnus_beam.sv '
s = s.replace("                lp_h     <= h[7:0];", "                lp_h     <= 8\x27d0;")
'

mutate "the latch keeps the horizontal position only" agnus8367/agnus_beam.sv '
s = s.replace("                lp_v     <= v;", "                lp_v     <= 11\x27d0;")
'

mutate "LOF is latched too, so it reports a stale field" agnus8367/agnus_beam.sv '
s = s.replace("""                 ? {lof_q, 7\x27b0000000, lol_q, 4\x27b0000, v_rd[10:8]}
                 : {lof_q, 7\x27b0000000, 7\x27b0000000, v_rd[8]};""",
"""                 ? {lp_show, 7\x27b0000000, lol_q, 4\x27b0000, v_rd[10:8]}
                 : {lp_show, 7\x27b0000000, 7\x27b0000000, v_rd[8]};""")
'


mutate "the hold is never reported" agnus8367/agnus_beam.sv '
s = s.replace("    assign held = h_held;", "    assign held = 1\x27b0;")
'

mutate "NTSC vertical blank is as long as PAL's" agnus8367/agnus_beam.sv '
s = s.replace("    wire [10:0] vbl_end_fixed = pal_mode ? 11\x27(VBLANK_END) : 11\x27(VBLANK_END_NTSC);",
              "    wire [10:0] vbl_end_fixed = 11\x27(VBLANK_END);")
'

mut_summary
