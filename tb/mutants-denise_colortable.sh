#!/usr/bin/env bash
# mutants-denise_colortable.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=denise_colortable
MUT_TB=tb/tb_denise_colortable.cpp
MUT_INC="common denise8362"
trap mut_cleanup EXIT
MUT_SRC="denise8362/denise_colortable.sv"
mut_init

mutate "HAM modify codes for red and blue swapped" denise8362/denise_colortable.sv '
s = s.replace("""                2\x27b01: next = {hold[23:8], dix[3:0], dix[3:0]};
                2\x27b10: next = {dix[3:0], dix[3:0], hold[15:0]};""",
"""                2\x27b01: next = {dix[3:0], dix[3:0], hold[15:0]};
                2\x27b10: next = {hold[23:8], dix[3:0], dix[3:0]};""")
'

mutate "HAM green modify writes the wrong nibble" denise8362/denise_colortable.sv '
s = s.replace("""                2\x27b11: next = {hold[23:16], dix[3:0], dix[3:0],
                               hold[7:0]};""",
"""                2\x27b11: next = {hold[23:16], hold[15:8],
                               dix[3:0], dix[3:0]};""")
'

mutate "the HAM hold resets per frame, not per line" denise8362/denise_colortable.sv '
s = s.replace("""        else if (line_start)""", """        else if (1\x27b0)""")
'

# NOT MUTATED, and not a gap. A HAM "set" pixel is code 00, so
# dix[5:4] == 00 and dix[4] == 0 -- which makes the 5-bit colour
# index and the 4-bit HAM palette index the same number. There is
# nothing to tell apart, and the module now does one lookup for both
# rather than carrying an unreachable second one.

mutate "EHB halves the wrong way" denise8362/denise_colortable.sv '
s = s.replace("            next = {1\x27b0, base[23:17], 1\x27b0, base[15:9], 1\x27b0, base[7:1]};",
              "            next = {base[22:16], 1\x27b0, base[14:8], 1\x27b0, base[6:0], 1\x27b0};")
'

mutate "EHB applies whether or not bit 5 is set" denise8362/denise_colortable.sv '
s = s.replace("        end else if (ehb && dix[5]) begin", "        end else if (ehb) begin")
'

mutate "EHB takes precedence over HAM" denise8362/denise_colortable.sv '
s = s.replace("""        if (ham && ham8 && (AGA != 0)) begin""",
"""        if (ehb && dix[5]) begin
            next = {1\x27b0, base[23:17], 1\x27b0, base[15:9], 1\x27b0, base[7:1]};
        end else if (ham && ham8 && (AGA != 0)) begin""")
'

mutate "the top nibble of a write is stored" denise8362/denise_colortable.sv '
s = s.replace("""    wire [23:0] wide = {din[11:8], din[11:8],
                        din[7:4],  din[7:4],
                        din[3:0],  din[3:0]};""",
"""    wire [23:0] wide = {din[14:12], din[14:12], 2\x27b00,
                        din[7:4],  din[7:4],
                        din[3:0],  din[3:0]};""")
'

mutate "colour registers alias each other" denise8362/denise_colortable.sv '
s = s.replace("    wire [4:0]  regno = addr[5:1];", "    wire [4:0]  regno = {1\x27b0, addr[4:1]};")
'

mutate "a sprite pixel is HAM-decoded like the playfield" denise8362/denise_colortable.sv '
s = s.replace("    wire [23:0] shown = spr_sel ? ctable[sp_adr] : next;", "    wire [23:0] shown = next;")
'

mutate "the HAM hold does not follow the playfield under a sprite" denise8362/denise_colortable.sv '
s = s.replace("    wire [7:0] dix = spr_sel ? pf_idx : index;", "    wire [7:0] dix = index;")
'

mut_summary
