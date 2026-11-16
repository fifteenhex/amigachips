#!/usr/bin/env bash
# mutants-agnus_bpldma.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_bpldma
MUT_TB=tb/tb_agnus_bpldma.cpp
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
MUT_SRC="agnus8367/agnus_bpldma.sv"
mut_init

mutate "DIWSTOP vertical has no +256 rule" agnus8367/agnus_bpldma.sv '
s = s.replace("                    vstop_hi <= {2\x27b00, ~din[15]};",
              "                    vstop_hi <= 3\x27b000;")
'

mutate "DIWSTOP horizontal has no +256 rule" agnus8367/agnus_bpldma.sv '
s = s.replace("""                    diwstop  <= din;
                    vstop_hi <= {2\x27b00, ~din[15]};
                    hstop_hi <= 1\x27b1;""",
"""                    diwstop  <= din;
                    vstop_hi <= {2\x27b00, ~din[15]};
                    hstop_hi <= 1\x27b0;""")
'

mutate "the display window is used as the fetch window" agnus8367/agnus_bpldma.sv '
s = s.replace("    assign display_window = v_in & ddf_in & (bpu != 4\x27d0);",
              "    assign display_window = v_in & h_in & (bpu != 4\x27d0);")
'

mutate "DDFSTRT and DDFSTOP are not scaled by two" agnus8367/agnus_bpldma.sv '
s = s.replace("""    wire [8:0] ddf_start = {ddfstrt, 1\x27b0};
    wire [8:0] ddf_stop  = {ddfstop, 1\x27b0};""",
"""    wire [8:0] ddf_start = {1\x27b0, ddfstrt};
    wire [8:0] ddf_stop  = {1\x27b0, ddfstop};""")
'

mutate "fetching happens with no bitplanes enabled" agnus8367/agnus_bpldma.sv '
s = s.replace("    assign display_window = v_in & ddf_in & (bpu != 4\x27d0);",
              "    assign display_window = v_in & ddf_in;")
'

mutate "diw_active ignores the horizontal window" agnus8367/agnus_bpldma.sv '
s = s.replace("    assign diw_active = v_in & h_in;", "    assign diw_active = v_in;")
'

mutate "the planes are fetched with plane 1 FIRST" agnus8367/agnus_bpldma.sv '
s = s.replace("""            next_plane <= (bpu == 4\x27d0) ? 3\x27d0 : 3\x27(bpu - 4\x27d1);""",
"""            next_plane <= 3\x27d0;""")
s = s.replace("""                next_plane <= (next_plane == 3\x27d0) ? 3\x27(bpu - 4\x27d1)
                                                   : next_plane - 3\x27d1;""",
"""                next_plane <= (next_plane >= 3\x27(bpu - 4\x27d1)) ? 3\x27d0
                                                            : next_plane + 3\x27d1;""")
'

mutate "the modulo is added in bytes, not words" agnus8367/agnus_bpldma.sv '
s = s.replace("        mod_words = {{5{m[15]}}, m[15:1]};", "        mod_words = {{4{m[15]}}, m[15:1], 1\x27b0};")
'

mutate "odd and even planes take the same modulo" agnus8367/agnus_bpldma.sv '
s = s.replace("                        ptr[i] <= ptr[i] + ((i % 2 == 0) ? mod_words(mod1)\n                                                         : mod_words(mod2));",
              "                        ptr[i] <= ptr[i] + mod_words(mod1);")
'

mutate "the modulo is applied on every line" agnus8367/agnus_bpldma.sv '
s = s.replace("            if (line_end && v_in) begin", "            if (line_end) begin")
'

mutate "the fetch address lags the plane number" agnus8367/agnus_bpldma.sv '
s = s.replace("    assign dma_addr = ptr[next_plane];", "    assign dma_addr = ptr[0];")
'

mutate "a pointer does not advance per fetch" agnus8367/agnus_bpldma.sv '
s = s.replace("                ptr[fetch_plane] <= ptr[fetch_plane] + 20\x27d1;",
              "                ptr[fetch_plane] <= ptr[fetch_plane];")
'
mut_summary
