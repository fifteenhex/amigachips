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
s = s.replace("    assign display_window = v_in & ddf_in\n",
              "    assign display_window = v_in & h_in\n")
'


mutate "fetching happens with no bitplanes enabled" agnus8367/agnus_bpldma.sv '
s = s.replace("""                          & (hard_stop_in | hard_stop_open)
                          & (bpu != 4\x27d0);""",
"""                          & (hard_stop_in | hard_stop_open);""")
'

mutate "diw_active ignores the horizontal window" agnus8367/agnus_bpldma.sv '
s = s.replace("    assign diw_active = v_in & h_in;", "    assign diw_active = v_in;")
'

mutate "every fetch is plane 1, whatever the slot" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [2:0] cur_plane = dma_grant ? slot_plane : held_plane;",
              "    wire [2:0] cur_plane = 3\x27d0;")
'

mutate "the plane is not held from the grant to the data" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [2:0] cur_plane = dma_grant ? slot_plane : held_plane;",
              "    wire [2:0] cur_plane = slot_plane;")
'

mutate "the modulo is added in bytes, not words" agnus8367/agnus_bpldma.sv '
s = s.replace("        mod_words = {{5{m[15]}}, m[15:1]};", "        mod_words = {{4{m[15]}}, m[15:1], 1\x27b0};")
'

mutate "odd and even planes take the same modulo" agnus8367/agnus_bpldma.sv '
s = s.replace("            mod_for = (i % 2 == 0) ? mod1 : mod2;",
              "            mod_for = mod1;")
'

# "The modulo is applied on every line" is covered by the newer
# "paid at line end whatever happened" at the end of this file.

mutate "the fetch address lags the plane number" agnus8367/agnus_bpldma.sv '
s = s.replace("    assign dma_addr = ptr[cur_plane];", "    assign dma_addr = ptr[held_plane];")
'

mutate "a pointer does not advance per fetch" agnus8367/agnus_bpldma.sv '
s = s.replace("                            + ((dma_ack && 3\x27(i) == fetch_plane) ? 20\x27d1 : 20\x27d0)",
              "                            + 20\x27d0")
'
# ---- THE UNITS OF THE TWO WINDOWS ----------------------------------------
#
# DIWSTRT/DIWSTOP are in LORES PIXELS, DDFSTRT/DDFSTOP in COLOUR CLOCKS,
# and this counter counts colour clocks -- so one window is scaled to it
# and the other is not. Both of these mutations are the bug this core
# actually had: they put a standard display two-thirds off the right-hand
# end of the line, and no test that compared addresses rather than
# positions could tell.

mutate "the display window is compared in colour clocks" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [9:0] hpos_lores = {hpos, 1\x27b0};",
              "    wire [9:0] hpos_lores = {1\x27b0, hpos};")
'

mutate "the fetch window is doubled, as it was" agnus8367/agnus_bpldma.sv '
s = s.replace("""    wire [8:0] ddf_start = {1\x27b0, ddfstrt};
    wire [8:0] ddf_stop  = {1\x27b0, ddfstop};""",
"""    wire [8:0] ddf_start = {ddfstrt, 1\x27b0};
    wire [8:0] ddf_stop  = {ddfstop, 1\x27b0};""")
'

mutate "the fetch window opens where the display window does" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [8:0] ddf_start = {1\x27b0, ddfstrt};",
              "    wire [8:0] ddf_start = diw_hstart;")
'

# ---- the hardware limits of the fetch window -----------------------------
#
# $18..$D8 in colour clocks, whatever the registers say, and HARDDIS
# removes them. The slots to the left of $18 belong to refresh, the
# disk, the audio and the sprites, so a core without the limits lets a
# program steal them by writing a DDFSTRT the hardware would have
# ignored.

mutate "the hardware limits are never applied" agnus8367/agnus_bpldma.sv '
s = s.replace("""                          & (hard_start_in | hard_disable)
                          & (hard_stop_in | hard_stop_open)
""", "")
'

mutate "HARDDIS is ignored, so a programmable mode cannot widen" agnus8367/agnus_bpldma.sv '
s = s.replace("                          & (hard_start_in | hard_disable)\n",
              "                          & hard_start_in\n")
s = s.replace("    wire hard_stop_open = hard_disable | ",
              "    wire hard_stop_open = 1\x27b0 | ")
'

mutate "the hard window starts at the beginning of the line" agnus8367/agnus_bpldma.sv '
s = s.replace("    localparam logic [8:0] HARD_DDF_START = 9\x27h18;",
              "    localparam logic [8:0] HARD_DDF_START = 9\x27h01;")
'

mutate "the hard window runs to the end of the line" agnus8367/agnus_bpldma.sv '
s = s.replace("    localparam logic [8:0] HARD_DDF_STOP  = 9\x27hD8;",
              "    localparam logic [8:0] HARD_DDF_STOP  = 9\x27hFF;")
'

mutate "the hard stop cuts its group short" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire hard_stop_in  = (block_base <= HARD_DDF_STOP + fetch_unit - 9\x27d1);",
              "    wire hard_stop_in  = (hpos < HARD_DDF_STOP);")
'

mutate "the hard start is exclusive, one clock too late" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire hard_start_in = (hpos >= HARD_DDF_START);",
              "    wire hard_start_in = (hpos > HARD_DDF_START);")
'

# THE THREE THINGS THE FETCH WINDOW'S END DOES, each of which costs a
# word a line and a picture that slides sideways down the screen.
mutate "the fetch window shuts on DDFSTOP" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire ddf_in = (hpos >= ddf_open) & (block_base <= ddf_lim);",
              "    wire ddf_in = (hpos >= ddf_open) & (hpos <= ddf_stop);")
'

mutate "a 16-bit fetch counts DDFSTOP in word periods, not blocks" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [3:0] fu_sh      = (unit_sh > 4\x27d3) ? unit_sh : 4\x27d3;", "    wire [3:0] fu_sh      = unit_sh;")
'

mutate "the request is a clock behind its window" agnus8367/agnus_bpldma.sv '
s = s.replace("    assign dma_req = display_window & ~line_end;",
              "    assign dma_req = 1\x27b0;")
'

mutate "the window opens on the clock after the odd start" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire h_in = ({hpos, 1\x27b1} >= {1\x27b0, diw_hstart})",
              "    wire h_in = (hpos_lores >= {1\x27b0, diw_hstart})")
'

mutate "the modulo is paid at line end whatever happened" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire  mod_due   = ~paid & (mod_pend | (fetched & ((win_q & ~display_window) | line_end)));",
              "    wire  mod_due   = line_end;")
s = s.replace("    wire  mod_apply = mod_due & ((wcnt == 3\x27d0) | line_end);", "    wire  mod_apply = mod_due;")
'

mutate "the modulo waits for the line end, not the end of the fetch" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire  mod_due   = ~paid & (mod_pend | (fetched & ((win_q & ~display_window) | line_end)));",
              "    wire  mod_due   = ~paid & (mod_pend | (fetched & line_end));")
'

mutate "the modulo is paid again for words arriving after it" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire  mod_due   = ~paid & (mod_pend", "    wire  mod_due   = (mod_pend")
'

# WHAT AGA CHANGED STAYS AGA'S: the SHRES opening of the hard stop and the
# carried DDF flop were measured on Alice only (tb_agnus_bpldma_aga).
mutate "SHRES opens the hard stop on a six-plane part too" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire hard_stop_open = hard_disable | ((PLANES >= 8) & shres);",
              "    wire hard_stop_open = hard_disable | shres;")
'

mutate "the DDF flop carries on a six-plane part too" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire carry_in = (PLANES >= 8) & ddf_carry & (ddf_stop > ddf_start);",
              "    wire carry_in = ddf_carry & (ddf_stop > ddf_start);")
'

mut_summary
