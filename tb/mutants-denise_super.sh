#!/usr/bin/env bash
# mutants-denise_super.sh - what ECS adds to Denise.
#
# The gating mutations are the ones that matter. Every BPLCON3 bit is
# gated by ECSENA, and a core that implements them unconditionally
# passes every check that sets the bit -- and then breaks OCS software
# on an ECS machine, which is the hardest kind of bug to attribute.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=denise_super
MUT_TB=tb/tb_denise_super.cpp
MUT_SRC="denise8362/denise_super.sv denise8362/denise8362.sv \
         denise8362/denise_bitplanes.sv denise8362/denise_sprites.sv \
         denise8362/denise_priority.sv denise8362/denise_collision.sv \
         denise8362/denise_colortable.sv denise8362/denise_mouse.sv"
MUT_INC="common denise8362"
trap mut_cleanup EXIT
mut_init

mutate "Super Denise is built as an OCS part" denise8362/denise_super.sv '
s = s.replace("    denise8362 #(.ECS(1)) u_denise (", "    denise8362 #(.ECS(0)) u_denise (")
'

# ---- the identification -------------------------------------------------

mutate "the identification answers the wrong value" denise8362/denise8362.sv '
s = s.replace("        (ECS != 0 && addr == A_DENISEID[8:1]) ? 16\x27hFFFC : 16\x27h0000;",
              "        (ECS != 0 && addr == A_DENISEID[8:1]) ? 16\x27h00F8 : 16\x27h0000;")
'

mutate "the identification answers at every address" denise8362/denise8362.sv '
s = s.replace("        (ECS != 0 && addr == A_DENISEID[8:1]) ? 16\x27hFFFC : 16\x27h0000;",
              "        (ECS != 0) ? 16\x27hFFFC : 16\x27h0000;")
'

mutate "the identification is gated by ECSENA" denise8362/denise8362.sv '
s = s.replace("        (ECS != 0 && addr == A_DENISEID[8:1]) ? 16\x27hFFFC : 16\x27h0000;",
              "        (ecsena && addr == A_DENISEID[8:1]) ? 16\x27hFFFC : 16\x27h0000;")
'

# ---- ECSENA and the border bits -----------------------------------------

mutate "the border bits need no ECSENA" denise8362/denise8362.sv '
s = s.replace("    wire ecsena   = bplcon0_out[0] & (ECS != 0);",
              "    wire ecsena   = (ECS != 0);")
'

mutate "ECSENA is the wrong bit of BPLCON0" denise8362/denise8362.sv '
s = s.replace("    wire ecsena   = bplcon0_out[0] & (ECS != 0);",
              "    wire ecsena   = bplcon0_out[1] & (ECS != 0);")
'

# Two edits, because the two declarations are no longer adjacent -- the
# genlock bits sit between them.
mutate "BRDRBLNK and BRDSPRT swap" denise8362/denise8362.sv '
s = s.replace("    wire brdrblnk = bplcon3[5] & ecsena;",
              "    wire brdrblnk = bplcon3[1] & ecsena;")
' denise8362/denise8362.sv '
s = s.replace("    wire brdsprt  = bplcon3[1] & ecsena;",
              "    wire brdsprt  = bplcon3[5] & ecsena;")
'

mutate "BPLCON3 is not writable" denise8362/denise8362.sv '
s = s.replace("        else if (we && addr == A_BPLCON3[8:1] && ECS != 0)",
              "        else if (1\x27b0)")
'

mutate "BPLCON3 answers the wrong address" denise8362/denise8362.sv '
s = s.replace("    localparam logic [8:0] A_BPLCON3  = 9\x27h106;",
              "    localparam logic [8:0] A_BPLCON3  = 9\x27h104;")
'

# ---- the border itself --------------------------------------------------

mutate "the border is blanked whether or not it is the border" denise8362/denise8362.sv '
s = s.replace("    assign blank = (brdrblnk & ~win_pix) | ext_blanked;",
              "    assign blank = brdrblnk | ext_blanked;")
'

mutate "the blank is inverted" denise8362/denise8362.sv '
s = s.replace("    assign blank = (brdrblnk & ~win_pix) | ext_blanked;",
              "    assign blank = (brdrblnk & win_pix) | ext_blanked;")
'

mutate "the playfield is visible in the border" denise8362/denise_priority.sv '
s = s.replace("    wire [PLANES-1:0] planes_b = pf_ena ? planes : {PLANES{1\x27b0}};",
              "    wire [PLANES-1:0] planes_b = planes;")
'

mutate "sprites are always visible in the border" denise8362/denise8362.sv '
s = s.replace("        .pf_ena(win_pix & bpl_on), .spr_ena((win_pix & bpl_on) | brdsprt),",
              "        .pf_ena(win_pix & bpl_on), .spr_ena(1\x27b1),")
'

mutate "BRDSPRT lets the playfield into the border too" denise8362/denise8362.sv '
s = s.replace("        .pf_ena(win_pix & bpl_on), .spr_ena((win_pix & bpl_on) | brdsprt),",
              "        .pf_ena((win_pix & bpl_on) | brdsprt), .spr_ena((win_pix & bpl_on) | brdsprt),")
'

mutate "BRDSPRT lets sprites collide in the border" denise8362/denise8362.sv '
s = s.replace("        .spr_active(spr_active & {8{win_pix & bpl_on}}),",
              "        .spr_active(spr_active & {8{(win_pix & bpl_on) | brdsprt}}),")
'

mutate "BRDSPRT does nothing" denise8362/denise8362.sv '
s = s.replace("        .pf_ena(win_pix & bpl_on), .spr_ena((win_pix & bpl_on) | brdsprt),",
              "        .pf_ena(win_pix & bpl_on), .spr_ena(win_pix & bpl_on),")
'

# ---- KILLEHB and SHRES --------------------------------------------------

mutate "KILLEHB does nothing" denise8362/denise8362.sv '
s = s.replace("                    & ~(killehb & (ECS != 0));", "                    ;")
'

mutate "KILLEHB is the wrong bit of BPLCON2" denise8362/denise_priority.sv '
s = s.replace("    assign killehb = bplcon2[9];", "    assign killehb = bplcon2[8];")
'

mutate "KILLEHB kills HAM as well" denise8362/denise8362.sv '
s = s.replace("    wire ham_mode     = (six_planes | eight_planes) & homod;",
              "    wire ham_mode     = (six_planes | eight_planes) & homod & ~killehb;")
'

mutate "SHRES is not reported" denise8362/denise8362.sv '
s = s.replace("    assign shres = bplcon0_out[6] & (ECS != 0);",
              "    assign shres = 1\x27b0;")
'

mutate "SHRES is the wrong bit of BPLCON0" denise8362/denise8362.sv '
s = s.replace("    assign shres = bplcon0_out[6] & (ECS != 0);",
              "    assign shres = bplcon0_out[15] & (ECS != 0);")
'

mutate "SHRES is gated by ECSENA" denise8362/denise8362.sv '
s = s.replace("    assign shres = bplcon0_out[6] & (ECS != 0);",
              "    assign shres = bplcon0_out[6] & ecsena;")
'

# ---- /ZD and the genlock bits --------------------------------------------

mutate "/ZD is inverted" denise8362/denise8362.sv '
s = s.replace("    wire zd_zero = win_pix ? background : ~brdntran;",
              "    wire zd_zero = win_pix ? ~background : ~brdntran;")
'

mutate "the border is never background" denise8362/denise8362.sv '
s = s.replace("    wire zd_zero = win_pix ? background : ~brdntran;",
              "    wire zd_zero = win_pix ? background : 1\x27b0;")
'

mutate "BRDNTRAN does nothing" denise8362/denise8362.sv '
s = s.replace("    wire zd_zero = win_pix ? background : ~brdntran;",
              "    wire zd_zero = win_pix ? background : 1\x27b1;")
'

mutate "ZDCLKEN and EXTBLKEN swap" denise8362/denise8362.sv '
s = s.replace("""              : zdclken    ? pix_en        // a clock for the genlock
              : extblken   ? blank         // the blanking, programmable""",
"""              : zdclken    ? blank
              : extblken   ? pix_en""")
'

mutate "/ZD carries nothing but zero detect" denise8362/denise8362.sv '
s = s.replace("""              : zdclken    ? pix_en        // a clock for the genlock
              : extblken   ? blank         // the blanking, programmable""",
"""              : 1\x27b0        ? pix_en
              : 1\x27b0        ? blank""")
'

mutate "an external source can blank without EXTBLKEN" denise8362/denise8362.sv '
s = s.replace("    wire ext_blanked = extblken & ext_blank;",
              "    wire ext_blanked = ext_blank;")
'

mutate "an external source cannot blank at all" denise8362/denise8362.sv '
s = s.replace("    wire ext_blanked = extblken & ext_blank;",
              "    wire ext_blanked = 1\x27b0;")
'

mutate "the genlock bits need no ECSENA" denise8362/denise8362.sv '
s = s.replace("    wire zdclken  = bplcon3[2] & ecsena;   // /ZD carries a clock",
              "    wire zdclken  = bplcon3[2];            // /ZD carries a clock")
'

mutate "BRDNTRAN is the wrong bit" denise8362/denise8362.sv '
s = s.replace("    wire brdntran = bplcon3[4] & ecsena;   // the border is NOT background",
              "    wire brdntran = bplcon3[3] & ecsena;   // the border is NOT background")
'

# ---- the identification drives the bus ---------------------------------------

mutate "the identification answers without driving the bus" denise8362/denise8362.sv '
s = s.replace("    wire oe_id = (ECS != 0 || AGA != 0) && (addr == A_DENISEID[8:1]);",
              "    wire oe_id = 1\x27b0;")
'

mutate "the identification drives the bus at every address" denise8362/denise8362.sv '
s = s.replace("    wire oe_id = (ECS != 0 || AGA != 0) && (addr == A_DENISEID[8:1]);",
              "    wire oe_id = (ECS != 0 || AGA != 0);")
'

mutate "Denise ignores DIWHIGH" denise8362/denise8362.sv '
s = s.replace("            if (ECS != 0 && addr == A_DIWHIGH[8:1]) begin", "            if (1\x27b0) begin")
'

mutate "DIWHIGH start and stop bits swapped" denise8362/denise8362.sv '
s = s.replace("""                dw_start[8] <= din[5];
                dw_stop[8]  <= din[13];""", """                dw_start[8] <= din[13];
                dw_stop[8]  <= din[5];""")
'

mut_summary
