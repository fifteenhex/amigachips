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
s = s.replace("            dout = {v[7:0], h[7:0]};", "            dout = {v[7:0], 1\x27b0, h[7:1]};")
'

mutate "VPOSR and VHPOSR swapped" agnus8367/agnus_beam.sv '
s = s.replace("""        if (sel_vposr)
            dout = (ECS != 0)""",
"""        if (sel_vhposr)
            dout = (ECS != 0)""").replace("        else if (sel_vhposr)", "        else if (sel_vposr)")
'

mutate "VPOSR invents a chip ID" agnus8367/agnus_beam.sv '
s = s.replace("                 : {lof_q, 7\x27b0000000, 7\x27b0000000, v[8]};",
              "                 : {lof_q, 7\x27b0100000, 7\x27b0000000, v[8]};")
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
mut_summary
