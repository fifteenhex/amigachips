#!/usr/bin/env bash
# mutants-agnus_blitter.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_blitter
MUT_TB=tb/tb_agnus_blitter.cpp
MUT_SRC="agnus8367/agnus_blitter.sv"
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
mut_init

mutate "minterm table indexed with the bits reversed" agnus8367/agnus_blitter.sv '
s = s.replace("                r[i] = f[{a[i], b[i], c[i]}];", "                r[i] = f[{c[i], b[i], a[i]}];")
'

mutate "minterm uses A and B only" agnus8367/agnus_blitter.sv '
s = s.replace("                r[i] = f[{a[i], b[i], c[i]}];", "                r[i] = f[{a[i], b[i], 1\x27b0}];")
'

mutate "BLTSIZE does not start the blit" agnus8367/agnus_blitter.sv '
s = s.replace("                    start  <= 1\x27b1;", "                    start  <= 1\x27b0;")
'

mutate "the modulo is added in bytes, not words" agnus8367/agnus_blitter.sv '
s = s.replace("        mod_words = {{5{m[15]}}, m[15:1]};", "        mod_words = {{4{m[15]}}, m[15:1], 1\x27b0};")
'

mutate "the destination pointer skips its last-word step" agnus8367/agnus_blitter.sv '
s = s.replace("""                            if (word_left <= 6\x27d1)
                                ptr[3] <= desc
                                        ? ptr[3] - 20\x27d1 - mod_words(modl[3])
                                        : ptr[3] + 20\x27d1 + mod_words(modl[3]);""",
"""                            if (word_left <= 6\x27d1)
                                ptr[3] <= desc
                                        ? ptr[3] - mod_words(modl[3])
                                        : ptr[3] + mod_words(modl[3]);""")
'

mutate "the first-word mask applies to every word" agnus8367/agnus_blitter.sv '
s = s.replace("                         & (first_word ? afwm : 16\x27hFFFF)",
              "                         & afwm")
'

mutate "the last-word mask applies to every word" agnus8367/agnus_blitter.sv '
s = s.replace("                         & (last_word  ? alwm : 16\x27hFFFF);",
              "                         & alwm;")
'

mutate "first and last word masks swapped" agnus8367/agnus_blitter.sv '
s = s.replace("""                         & (first_word ? afwm : 16\x27hFFFF)
                         & (last_word  ? alwm : 16\x27hFFFF);""",
"""                         & (first_word ? alwm : 16\x27hFFFF)
                         & (last_word  ? afwm : 16\x27hFFFF);""")
'

mutate "the A shift goes the wrong way" agnus8367/agnus_blitter.sv '
s = s.replace("                          : 16\x27( {prev, cur} >> sh);",
              "                          : 16\x27( {cur, prev} >> sh);")
'

mutate "no shift carry between words" agnus8367/agnus_blitter.sv '
s = s.replace("                        a_prev <= a_masked;", "                        a_prev <= 16\x27d0;")
'

mutate "the shift carry is not cleared between lines" agnus8367/agnus_blitter.sv '
s = s.replace("""                            a_prev <= 16\x27d0;
                            b_prev <= 16\x27d0;""", "")
'

mutate "BZERO is inverted" agnus8367/agnus_blitter.sv '
s = s.replace("    assign zero = ~any_nonzero;", "    assign zero = any_nonzero;")
'

mutate "no blit interrupt" agnus8367/agnus_blitter.sv '
s = s.replace("                                irq   <= 1\x27b1;", "                                irq   <= 1\x27b0;")
'

mutate "a LINE blit is run as a block blit" agnus8367/agnus_blitter.sv '
s = s.replace("            if (start && !line) begin", "            if (start) begin")
'

mutate "USEA ignored: channel A always read from memory" agnus8367/agnus_blitter.sv '
s = s.replace("                ST_RD_A: begin\n                    if (usea) begin",
              "                ST_RD_A: begin\n                    if (1\x27b1) begin")
'

mutate "USED ignored: nothing is ever written" agnus8367/agnus_blitter.sv '
s = s.replace("                ST_WR_D: begin\n                    if (used) begin",
              "                ST_WR_D: begin\n                    if (1\x27b0) begin")
'
mut_summary
