#!/usr/bin/env bash
# mutants-paula_precomp.sh - MFM write precompensation.
#
# Every mutation here moves a write pulse, and the testbench measures
# where in the cell each one lands against a NOMINAL it measured
# itself -- which is why a wrong direction, a wrong amount and a shift
# applied to the wrong pattern are all separately catchable.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=paula_precomp
MUT_TB=tb/tb_paula_precomp.cpp
MUT_SRC="paula8364/paula_precomp.sv"
MUT_INC="paula8364"
trap mut_cleanup EXIT
mut_init

mutate "early and late swap" paula8364/paula_precomp.sv '
s = s.replace("""    wire early = next_c & ~prev_c;
    wire late  = prev_c & ~next_c;""",
"""    wire early = prev_c & ~next_c;
    wire late  = next_c & ~prev_c;""")
'

mutate "early looks at the wrong neighbour" paula8364/paula_precomp.sv '
s = s.replace("    wire early = next_c & ~prev_c;", "    wire early = next_c;")
'

mutate "late looks at the wrong neighbour" paula8364/paula_precomp.sv '
s = s.replace("    wire late  = prev_c & ~next_c;", "    wire late  = prev_c;")
'

mutate "a transition with BOTH neighbours is shifted anyway" paula8364/paula_precomp.sv '
s = s.replace("""    wire [8:0] _unused_dummy = 9'"'"'d0;""", "")
s = s.replace("    wire early = next_c & ~prev_c;", "    wire early = next_c | prev_c;")
'

mutate "an isolated transition is shifted" paula8364/paula_precomp.sv '
s = s.replace("    wire late  = prev_c & ~next_c;", "    wire late  = ~next_c;")
'

mutate "no compensation is ever applied" paula8364/paula_precomp.sv '
s = s.replace("""    wire [7:0] target = early ? (8'"'"'(NOMINAL) - amount)
                      : late  ? (8'"'"'(NOMINAL) + amount)
                              :  8'"'"'(NOMINAL);""",
"""    wire [7:0] target = 8'"'"'(NOMINAL);""")
'

mutate "the amount table is shifted by one code" paula8364/paula_precomp.sv '
s = s.replace("""            2'"'"'b00:   amount = 8'"'"'d0;
            2'"'"'b01:   amount = 8'"'"'(SHIFT1);
            2'"'"'b10:   amount = 8'"'"'(SHIFT2);
            2'"'"'b11:   amount = 8'"'"'(SHIFT3);""",
"""            2'"'"'b00:   amount = 8'"'"'(SHIFT1);
            2'"'"'b01:   amount = 8'"'"'(SHIFT2);
            2'"'"'b10:   amount = 8'"'"'(SHIFT3);
            2'"'"'b11:   amount = 8'"'"'d0;""")
'

mutate "ADKCON 00 compensates as if it were 01" paula8364/paula_precomp.sv '
s = s.replace("            2'"'"'b00:   amount = 8'"'"'d0;", "            2'"'"'b00:   amount = 8'"'"'(SHIFT1);")
'

mutate "the two largest amounts swap" paula8364/paula_precomp.sv '
s = s.replace("""            2'"'"'b10:   amount = 8'"'"'(SHIFT2);
            2'"'"'b11:   amount = 8'"'"'(SHIFT3);""",
"""            2'"'"'b10:   amount = 8'"'"'(SHIFT3);
            2'"'"'b11:   amount = 8'"'"'(SHIFT2);""")
'

mutate "the write pin ignores the writing flag" paula8364/paula_precomp.sv '
s = s.replace("            wr_data <= writing & cur_c", "            wr_data <= cur_c")
'

mutate "a pulse is emitted for a cell with no transition" paula8364/paula_precomp.sv '
s = s.replace("            wr_data <= writing & cur_c", "            wr_data <= writing")
'

mutate "the pulse lasts the rest of the cell" paula8364/paula_precomp.sv '
s = s.replace("                     & (phase == target) & (target < 8'"'"'(CELL));",
              "                     & (phase >= target) & (target < 8'"'"'(CELL));")
'

mutate "the window does not slide: prev is always the current cell" paula8364/paula_precomp.sv '
s = s.replace("                prev_c    <= cur_c;", "                prev_c    <= next_c;")
'

mutate "the window slides the wrong way" paula8364/paula_precomp.sv '
s = s.replace("""                prev_c    <= cur_c;
                cur_c     <= next_c;
                next_c    <= bit_in;""",
"""                prev_c    <= bit_in;
                cur_c     <= next_c;
                next_c    <= cur_c;""")
'

mutate "the phase never resets at a cell boundary" paula8364/paula_precomp.sv '
s = s.replace("""                next_c    <= bit_in;
                phase     <= 8'"'"'d0;
            end else if (phase != 8'"'"'hFF) begin""",
"""                next_c    <= bit_in;
            end
            if (phase != 8'"'"'hFF) begin""")
'

mut_summary
