#!/usr/bin/env bash
# mutants-agnus_dma.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_dma
MUT_TB=tb/tb_agnus_dma.cpp
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
MUT_SRC="agnus8367/agnus_dma.sv"
mut_init

mutate "sprites outrank the bitplanes" agnus8367/agnus_dma.sv '
s = s.replace("""        end else if (is_bpl && bplen && bpl_req) begin""",
"""        end else if (is_sprite && spren && spr_req[spr_n]) begin
            spr_ack[spr_n] = 1\x27b1;
        end else if (is_bpl && bplen && bpl_req) begin""")
'

mutate "the blitter outranks the copper" agnus8367/agnus_dma.sv '
s = s.replace("""        end else if (copen && cop_req && !fixed_par) begin
            cop_ack = 1\x27b1;
        end else if (blten && blt_req && !blitter_yields) begin
            blt_ack = 1\x27b1;""",
"""        end else if (blten && blt_req && !blitter_yields) begin
            blt_ack = 1\x27b1;
        end else if (copen && cop_req && !fixed_par) begin
            cop_ack = 1\x27b1;""")
'

mutate "the CPU outranks the blitter" agnus8367/agnus_dma.sv '
s = s.replace("""        end else if (blten && blt_req && !blitter_yields) begin
            blt_ack = 1\x27b1;
        end else if (blten && blt_want && !blitter_yields) begin""",
"""        end else if (cpu_req) begin
            cpu_ack = 1\x27b1;
        end else if (blten && blt_req && !blitter_yields) begin
            blt_ack = 1\x27b1;
        end else if (blten && blt_want && !blitter_yields) begin""")
'

mutate "the copper outranks disk DMA" agnus8367/agnus_dma.sv '
s = s.replace("""        end else if (is_disk && dsken && dsk_req) begin""",
"""        end else if (copen && cop_req) begin
            cop_ack = 1\x27b1;
        end else if (is_disk && dsken && dsk_req) begin""")
'

mutate "refresh gets three slots, not four" agnus8367/agnus_dma.sv '
s = s.replace("    wire is_refresh = fixed & fixed_par & (ref_off < 9\x27d8);",
              "    wire is_refresh = fixed & fixed_par & (ref_off < 9\x27d6);")
'

mutate "disk gets four slots, not three" agnus8367/agnus_dma.sv '
s = s.replace("    wire is_disk    = fixed & fixed_par & (dsk_off < 9\x27d6);",
              "    wire is_disk    = fixed & fixed_par & (dsk_off < 9\x27d8);")
'

mutate "audio gets eight slots, not four" agnus8367/agnus_dma.sv '
s = s.replace("    wire is_audio   = fixed & fixed_par & (aud_off < 9\x27d8);",
              "    wire is_audio   = fixed & fixed_par & (aud_off < 9\x27d16);")
'

mutate "sprites get eight slots, not sixteen" agnus8367/agnus_dma.sv '
s = s.replace("    wire is_sprite  = fixed & fixed_par & (spr_off < 9\x27d32);",
              "    wire is_sprite  = fixed & fixed_par & (spr_off < 9\x27d16);")
'

mutate "every colour clock is a dedicated slot" agnus8367/agnus_dma.sv '
s = s.replace("    wire fixed_par = hpos[0];", "    wire fixed_par = 1\x27b1;")
'

mutate "refresh stops when DMA is disabled" agnus8367/agnus_dma.sv '
s = s.replace("""        end else if (is_refresh) begin""",
"""        end else if (is_refresh && dmaen) begin""")
'

mutate "the master DMA enable is ignored" agnus8367/agnus_dma.sv '
s = s.replace("        end else if (!dmaen) begin", "        end else if (1\x27b0) begin")
'

mutate "DSKEN ignored" agnus8367/agnus_dma.sv '
s = s.replace("        end else if (is_disk && dsken && dsk_req) begin",
              "        end else if (is_disk && dsk_req) begin")
'

mutate "all audio channels share one enable" agnus8367/agnus_dma.sv '
s = s.replace("        end else if (is_audio && auden[aud_n] && aud_req[aud_n]) begin",
              "        end else if (is_audio && (|auden) && aud_req[aud_n]) begin")
'

mutate "BLITHOG inverted" agnus8367/agnus_dma.sv '
s = s.replace("    wire blitter_yields = ~bltpri & (cpu_denied == 2\x27d3) & cpu_req;",
              "    wire blitter_yields =  bltpri & (cpu_denied == 2\x27d3) & cpu_req;")
'

mutate "the blitter never yields to a starved CPU" agnus8367/agnus_dma.sv '
s = s.replace("    wire blitter_yields = ~bltpri & (cpu_denied == 2\x27d3) & cpu_req;",
              "    wire blitter_yields = 1\x27b0;")
'

mutate "DMACONR does not report the blitter status" agnus8367/agnus_dma.sv '
s = s.replace("            dout = {1\x27b0, blt_busy, blt_zero, 2\x27b00, dmacon};",
              "            dout = {1\x27b0, 1\x27b0, 1\x27b0, 2\x27b00, dmacon};")
'

mutate "DMACON write replaces instead of set/clear" agnus8367/agnus_dma.sv '
s = s.replace("""            if (din[15])
                dmacon <= dmacon |  din[10:0];
            else
                dmacon <= dmacon & ~din[10:0];""",
"""            dmacon <= din[10:0];""")
'
# ---- the fetch width, which stretches the group ---------------------------

mutate "the group ignores the fetch width" agnus8367/agnus_dma.sv '
s = s.replace("    wire [5:0] grp_span = {2\x27b00, bpl_words, 1\x27b0} << (shres ? 0 : hires ? 1 : 2);",
              "    wire [5:0] grp_span = 6\x27d2 << (shres ? 0 : hires ? 1 : 2);")
'

mutate "super-hires uses the hires unit" agnus8367/agnus_dma.sv '
s = s.replace("<< (shres ? 0 : hires ? 1 : 2);", "<< (hires ? 1 : 2);")
'

mutate "a 16-bit super-hires unit takes planes 1 then 2" agnus8367/agnus_dma.sv '
s = s.replace("            slot_n = grp_pos[0] ? 4\x27d1 : 4\x27d2;", "            slot_n = grp_pos[0] ? 4\x27d2 : 4\x27d1;")
'

mutate "three super-hires planes fetch anyway" agnus8367/agnus_dma.sv '
s = s.replace("    wire fits   = seq2 ? (bpu <= 4\x27d2) : seq4 ? (bpu <= 4\x27d4) : 1\x27b1;",
              "    wire fits   = seq4 ? (bpu <= 4\x27d4) : 1\x27b1;")
'

mutate "a 32-bit super-hires unit takes the eight-plane order" agnus8367/agnus_dma.sv '
s = s.replace(" || (shres && bpl_words == 3\x27d2);", ";")
'

mutate "a wide fetch is spread like a narrow one" agnus8367/agnus_dma.sv '
s = s.replace("        end else if (grp_pos < 6\x27d8) begin", "        end else begin")
'

mutate "a 16-bit hires fetch takes the eight-plane order" agnus8367/agnus_dma.sv '
s = s.replace("    wire       seq4     = (hires && !shres && bpl_words == 3\x27d1) || (shres && bpl_words == 3\x27d2);",
              "    wire       seq4     = (shres && bpl_words == 3\x27d2);")
'

mutate "the planes close up: the slots count the planes down" agnus8367/agnus_dma.sv '
s = s.replace("""                3\x27d0: slot_n = 4\x27d8;
                3\x27d1: slot_n = 4\x27d4;
                3\x27d2: slot_n = 4\x27d6;
                3\x27d3: slot_n = 4\x27d2;
                3\x27d4: slot_n = 4\x27d7;
                3\x27d5: slot_n = 4\x27d3;
                3\x27d6: slot_n = 4\x27d5;
                3\x27d7: slot_n = 4\x27d1;""",
"""                3\x27d0: slot_n = 4\x27d8;
                3\x27d1: slot_n = 4\x27d7;
                3\x27d2: slot_n = 4\x27d6;
                3\x27d3: slot_n = 4\x27d5;
                3\x27d4: slot_n = 4\x27d4;
                3\x27d5: slot_n = 4\x27d3;
                3\x27d6: slot_n = 4\x27d2;
                3\x27d7: slot_n = 4\x27d1;""")
'

mutate "a plane past its mode\x27s slots is fetched anyway" agnus8367/agnus_dma.sv '
s = s.replace("    wire fits   = seq2 ? (bpu <= 4\x27d2) : seq4 ? (bpu <= 4\x27d4) : 1\x27b1;", "    wire fits   = seq2 ? (bpu <= 4\x27d2) : 1\x27b1;")
'

mutate "the units are counted from the line and not the window" agnus8367/agnus_dma.sv '
s = s.replace("""    wire [5:0] grp_pos  = ({1\x27b0, hpos[4:0]} - {1\x27b0, bpl_start})
                        & (grp_span - 6\x27d1);""",
"""    wire [5:0] grp_pos  = {1\x27b0, hpos[4:0]} & (grp_span - 6\x27d1);""")
'


mutate "a held beam keeps decoding its stuck slot" agnus8367/agnus_dma.sv '
s = s.replace("    wire fixed = ~beam_held;",
              "    wire fixed = 1\x27b1;")
'

mutate "a held beam still decodes refresh" agnus8367/agnus_dma.sv '
s = s.replace("    wire is_refresh = fixed & fixed_par & (ref_off < 9\x27d8);",
              "    wire is_refresh = fixed_par & (ref_off < 9\x27d8);")
'

mutate "the copper takes either parity" agnus8367/agnus_dma.sv '
s = s.replace("        end else if (copen && cop_req && !fixed_par) begin",
              "        end else if (copen && cop_req) begin")
'

mutate "the copper takes the parity of lores planes 1-4" agnus8367/agnus_dma.sv '
s = s.replace("        end else if (copen && cop_req && !fixed_par) begin",
              "        end else if (copen && cop_req && fixed_par) begin")
'

mutate "the dedicated slots are on the even colour clocks" agnus8367/agnus_dma.sv '
s = s.replace("    wire fixed_par = hpos[0];", "    wire fixed_par = ~hpos[0];")
'

mutate "a slot the blitter wants but has not asked for is the CPU's" agnus8367/agnus_dma.sv '
old = "        end else if (blten && blt_want && !blitter_yields) begin"
assert old in s
s = s.replace(old, "        end else if (1\x27b0) begin")
'

mutate "the held slot ignores BLTPRI clear: the CPU never gets in" agnus8367/agnus_dma.sv '
old = "        end else if (blten && blt_want && !blitter_yields) begin"
assert old in s
s = s.replace(old, "        end else if (blten && blt_want) begin")
'

mutate "a switched-off blitter still holds its slots" agnus8367/agnus_dma.sv '
old = "        end else if (blten && blt_want && !blitter_yields) begin"
assert old in s
s = s.replace(old, "        end else if (blt_want && !blitter_yields) begin")
'

mut_summary
