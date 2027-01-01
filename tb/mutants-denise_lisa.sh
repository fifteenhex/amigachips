#!/usr/bin/env bash
# mutants-denise_lisa.sh - what AGA adds to Denise.
#
# The ones that matter are the compatibility rules. A core that wrote
# only the high nibble of each component on an OCS-style write passes
# every check that looks at the 12-bit output and makes every white
# slightly grey; a core that ignored BANK has the second bank's writes
# land on the first's and looks right until a program uses more than 32
# colours.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=denise_lisa
MUT_TB=tb/tb_denise_lisa.cpp
MUT_SRC="denise8362/denise_lisa.sv denise8362/denise8362.sv \
         denise8362/denise_bitplanes.sv denise8362/denise_sprites.sv \
         denise8362/denise_priority.sv denise8362/denise_collision.sv \
         denise8362/denise_colortable.sv denise8362/denise_mouse.sv"
MUT_INC="common denise8362"
trap mut_cleanup EXIT
mut_init

# ---- the part ------------------------------------------------------------

mutate "Lisa is built as an ECS part" denise8362/denise_lisa.sv '
s = s.replace("    denise8362 #(.ECS(1), .AGA(1)) u_denise (",
              "    denise8362 #(.ECS(1), .AGA(0)) u_denise (")
'

mutate "Lisa answers Super Denise\x27s identification" denise8362/denise8362.sv '
s = s.replace("        (AGA != 0 && addr == A_DENISEID[8:1]) ? 16\x27h00F8 :", "")
'

# ---- 24-bit colour -------------------------------------------------------

mutate "an OCS-style write sets only the high nibbles" denise8362/denise_colortable.sv '
s = s.replace("""    wire [23:0] wide = {din[11:8], din[11:8],
                        din[7:4],  din[7:4],
                        din[3:0],  din[3:0]};""",
"""    wire [23:0] wide = {din[11:8], 4\x27h0,
                        din[7:4],  4\x27h0,
                        din[3:0],  4\x27h0};""")
'

mutate "LOCT writes the high nibbles instead of the low" denise8362/denise_colortable.sv '
s = s.replace("""                ctable[wr_adr][19:16] <= din[11:8];
                ctable[wr_adr][11:8]  <= din[7:4];
                ctable[wr_adr][3:0]   <= din[3:0];""",
"""                ctable[wr_adr][23:20] <= din[11:8];
                ctable[wr_adr][15:12] <= din[7:4];
                ctable[wr_adr][7:4]   <= din[3:0];""")
'

mutate "LOCT is ignored, so every write is a full one" denise8362/denise_colortable.sv '
s = s.replace("            if ((AGA != 0) && loct) begin", "            if (1\x27b0) begin")
'

mutate "LOCT is the wrong bit of BPLCON3" denise8362/denise8362.sv '
s = s.replace("    wire       loct  = (AGA != 0) ? bplcon3[9]     : 1\x27b0;",
              "    wire       loct  = (AGA != 0) ? bplcon3[8]     : 1\x27b0;")
'

mutate "the 12-bit output takes the low nibbles" denise8362/denise_colortable.sv '
s = s.replace("    assign rgb   = {shown[23:20], shown[15:12], shown[7:4]};",
              "    assign rgb   = {shown[19:16], shown[11:8], shown[3:0]};")
'

mutate "the components are interleaved wrongly" denise8362/denise_colortable.sv '
s = s.replace("    assign rgb24 = shown;",
              "    assign rgb24 = {next[7:0], next[15:8], next[23:16]};")
'

# ---- the banks -----------------------------------------------------------

mutate "BANK is ignored" denise8362/denise_colortable.sv '
s = s.replace("    wire [AW-1:0] wr_adr = (AGA != 0) ? AW\x27({bank, regno}) : AW\x27(regno);",
              "    wire [AW-1:0] wr_adr = AW\x27(regno);")
'

mutate "BANK is the wrong field of BPLCON3" denise8362/denise8362.sv '
s = s.replace("    wire [2:0] bank  = (AGA != 0) ? bplcon3[15:13] : 3\x27d0;",
              "    wire [2:0] bank  = (AGA != 0) ? bplcon3[12:10] : 3\x27d0;")
'

mutate "the index only reaches the first 32 registers" denise8362/denise_colortable.sv '
s = s.replace("""                                 : (ehb ? AW\x27({3\x27b000, dix[4:0]})
                                        : AW\x27(dix)))""",
"""                                 : AW\x27({3\x27b000, dix[4:0]}))""")
'

mutate "a read ignores the bank" denise8362/denise_colortable.sv '
s = s.replace("    wire [23:0] rd_entry = ctable[wr_adr];",
              "    wire [23:0] rd_entry = ctable[AW\x27(regno)];")
'

mutate "the registers cannot be read back" denise8362/denise_colortable.sv '
s = s.replace("        if ((AGA != 0) && ~we && sel && rdram)", "        if (1\x27b0)")
'

# ---- eight bitplanes -----------------------------------------------------

mutate "Denise ignores the fourth BPU bit" denise8362/denise_bitplanes.sv '
s = s.replace("    assign bpu   = {(PLANES >= 8) ? bplcon0[4] : 1\x27b0, bplcon0[14:12]};",
              "    assign bpu   = {1\x27b0, bplcon0[14:12]};")
'

mutate "only six planes are shifted" denise8362/denise8362.sv '
s = s.replace("    localparam int PLANES = (AGA != 0) ? 8 : 6;",
              "    localparam int PLANES = 6;")
'

mutate "the two extra planes go to the wrong playfield" denise8362/denise_bitplanes.sv '
s = s.replace("""    assign pf1 = {(PLANES >= 8) ? pb[6] : 1\x27b0, pb[4], pb[2], pb[0]};
    assign pf2 = {(PLANES >= 8) ? pb[7] : 1\x27b0, pb[5], pb[3], pb[1]};""",
"""    assign pf1 = {(PLANES >= 8) ? pb[7] : 1\x27b0, pb[4], pb[2], pb[0]};
    assign pf2 = {(PLANES >= 8) ? pb[6] : 1\x27b0, pb[5], pb[3], pb[1]};""")
'

# ---- HAM8 ----------------------------------------------------------------

mutate "HAM8 is decoded as HAM6" denise8362/denise8362.sv '
s = s.replace("    wire ham8_mode    = eight_planes & homod;",
              "    wire ham8_mode    = 1\x27b0;")
'

mutate "HAM8\x27s code and value swap places" denise8362/denise_colortable.sv '
s = s.replace("            unique case (dix[1:0])", "            unique case (dix[7:6])")
'

mutate "HAM8 code 00 uses the whole index" denise8362/denise_colortable.sv '
s = s.replace("""                         ? (ham8 ? AW\x27({2\x27b00, dix[7:2]})
                                 : (ehb ? AW\x27({3\x27b000, dix[4:0]})
                                        : AW\x27(dix)))""",
"""                         ? (ehb ? AW\x27({3\x27b000, dix[4:0]})
                                : AW\x27(dix))""")
'

mutate "HAM8 replaces the wrong component" denise8362/denise_colortable.sv '
s = s.replace("                2\x27b01: next = {hold[23:8],  dix[7:2], hold[1:0]};   // blue",
              "                2\x27b01: next = {dix[7:2],  hold[17:0]};              // blue")
'

mutate "HAM8 holds nothing" denise8362/denise_colortable.sv '
s = s.replace("                2\x27b01: next = {hold[23:8],  dix[7:2], hold[1:0]};   // blue",
              "                2\x27b01: next = {16\x27h0000, dix[7:2], 2\x27b00};         // blue")
'

mutate "eight planes do not mean HAM" denise8362/denise8362.sv '
s = s.replace("    wire eight_planes = (bpu == 4\x27d8) & (AGA != 0);",
              "    wire eight_planes = 1\x27b0;")
'

# ---- BPLAM ---------------------------------------------------------------

mutate "BPLAM does nothing" denise8362/denise_priority.sv '
s = s.replace("    wire [7:0] pf_final = pf_index ^ ((PLANES >= 8) ? bplam : 8\x27h00);",
              "    wire [7:0] pf_final = pf_index;")
'

mutate "BPLAM is added rather than XORed" denise8362/denise_priority.sv '
s = s.replace("    wire [7:0] pf_final = pf_index ^ ((PLANES >= 8) ? bplam : 8\x27h00);",
              "    wire [7:0] pf_final = pf_index + ((PLANES >= 8) ? bplam : 8\x27h00);")
'

mutate "BPLAM moves the sprites too" denise8362/denise_priority.sv '
s = s.replace("""        if (sprite_in_front)
            index = spr_index;
        else if (pf_on)
            index = pf_final;
        else if (any_sprite & spr_ena)
            index = spr_index;""",
"""        if (sprite_in_front)
            index = spr_index ^ ((PLANES >= 8) ? bplam : 8\x27h00);
        else if (pf_on)
            index = pf_final;
        else if (any_sprite & spr_ena)
            index = spr_index;""")
'

mutate "BPLAM is the wrong half of BPLCON4" denise8362/denise8362.sv '
s = s.replace("    wire [7:0] bplam = (AGA != 0) ? bplcon4[15:8]  : 8\x27h00;",
              "    wire [7:0] bplam = (AGA != 0) ? bplcon4[7:0]   : 8\x27h00;")
'

mutate "BPLCON4 is not writable" denise8362/denise8362.sv '
s = s.replace("        else if (we && addr == A_BPLCON4[8:1] && AGA != 0)", "        else if (1\x27b0)")
'

# ---- PF2OF ---------------------------------------------------------------

mutate "PF2OF is ignored, so playfield 2 is always at 8" denise8362/denise_priority.sv '
s = s.replace("            unique case (pf2of)", "            unique case (3\x27d3)")
'

mutate "PF2OF\x27s table is shifted by one" denise8362/denise_priority.sv '
s = s.replace("""                3\x27d0: pf2_base = 8\x27d0;
                3\x27d1: pf2_base = 8\x27d2;""",
"""                3\x27d0: pf2_base = 8\x27d2;
                3\x27d1: pf2_base = 8\x27d0;""")
'

mutate "PF2OF is the wrong field of BPLCON3" denise8362/denise8362.sv '
s = s.replace("    wire [2:0] pf2of = (AGA != 0) ? bplcon3[12:10] : 3\x27d0;",
              "    wire [2:0] pf2of = (AGA != 0) ? bplcon3[15:13] : 3\x27d0;")
'

# ---- the sprites' palette offsets ----------------------------------------

mutate "the sprite palette offsets are ignored" denise8362/denise8362.sv '
s = s.replace("""    wire [3:0] esprm = (AGA != 0) ? bplcon4[7:4] : 4\x27d1;
    wire [3:0] osprm = (AGA != 0) ? bplcon4[3:0] : 4\x27d1;""",
"""    wire [3:0] esprm = 4\x27d1;
    wire [3:0] osprm = 4\x27d1;""")
'

mutate "the even and odd offsets swap" denise8362/denise8362.sv '
s = s.replace("""    wire [3:0] esprm = (AGA != 0) ? bplcon4[7:4] : 4\x27d1;
    wire [3:0] osprm = (AGA != 0) ? bplcon4[3:0] : 4\x27d1;""",
"""    wire [3:0] esprm = (AGA != 0) ? bplcon4[3:0] : 4\x27d1;
    wire [3:0] osprm = (AGA != 0) ? bplcon4[7:4] : 4\x27d1;""")
'

mutate "every sprite takes OSPRM" denise8362/denise_priority.sv '
s = s.replace("""    wire [3:0] prm = (attach[front_pair] | ~pair_even[front_pair])
                   ? osprm : esprm;""",
"""    wire [3:0] prm = osprm;""")
'

mutate "the offset is the LOW nibble of the index" denise8362/denise_priority.sv '
s = s.replace("""    wire [7:0] spr_index = attach[front_pair]
                         ? {prm, spr_v}
                         : {prm, front_pair, spr_v[1:0]};""",
"""    wire [7:0] spr_index = attach[front_pair]
                         ? {spr_v, prm}
                         : {front_pair, spr_v[1:0], prm};""")
'

mutate "SPRES is not reported" denise8362/denise8362.sv '
s = s.replace("    assign spres = (AGA != 0) ? bplcon3[7:6] : 2\x27d0;",
              "    assign spres = 2\x27d0;")
'

mutate "SPRES is the wrong field of BPLCON3" denise8362/denise8362.sv '
s = s.replace("    assign spres = (AGA != 0) ? bplcon3[7:6] : 2\x27d0;",
              "    assign spres = (AGA != 0) ? bplcon3[5:4] : 2\x27d0;")
'

# ---- CLXCON2 -------------------------------------------------------------

mutate "CLXCON2 does nothing" denise8362/denise_collision.sv '
s = s.replace("        end else if (we && addr == A_CLXCON2[8:1] && PLANES >= 8) begin",
              "        end else if (1\x27b0) begin")
'

mutate "CLXCON2\x27s enable and match fields swap" denise8362/denise_collision.sv '
s = s.replace("""            enbp2 <= din[7:6];
            mvbp2 <= din[1:0];""",
"""            enbp2 <= din[1:0];
            mvbp2 <= din[7:6];""")
'

mutate "writing CLXCON leaves CLXCON2 alone" denise8362/denise_collision.sv '
s = s.replace("""        end else if (we && addr == A_CLXCON[8:1]) begin
            enbp2 <= 2\x27b00;
            mvbp2 <= 2\x27b00;""",
"""        end else if (1\x27b0) begin
            enbp2 <= 2\x27b00;
            mvbp2 <= 2\x27b00;""")
'

mutate "the extra planes are left out of the match" denise8362/denise_collision.sv '
s = s.replace("    wire [7:0] bm8 = (PLANES >= 8) ? 8\x27(bm) : {2\x27b11, 6\x27(bm)};",
              "    wire [7:0] bm8 = {2\x27b11, 6\x27(bm)};")
'

mutate "the two extra planes join the wrong playfields" denise8362/denise_collision.sv '
s = s.replace("""    wire evenmatch    = bm8[1] & bm8[3] & bm8[5] & bm8[7];
    wire oddmatch_raw = bm8[0] & bm8[2] & bm8[4] & bm8[6];""",
"""    wire evenmatch    = bm8[1] & bm8[3] & bm8[5] & bm8[6];
    wire oddmatch_raw = bm8[0] & bm8[2] & bm8[4] & bm8[7];""")
'

# ---- the colour read-back is AGA's alone -------------------------------------

mutate "Lisa does not drive the bus for a colour read" denise8362/denise_colortable.sv '
s = s.replace("    assign dout_oe = (AGA != 0) & ~we & sel & rdram;",
              "    assign dout_oe = 1\x27b0;")
'

mutate "a colour write drives the bus too" denise8362/denise_colortable.sv '
s = s.replace("    assign dout_oe = (AGA != 0) & ~we & sel & rdram;",
              "    assign dout_oe = (AGA != 0) & sel & rdram;")
'

# ---- the 32-bit data bus -----------------------------------------------------
#
# Lisa has D0-D31 where Denise has sixteen, so a 64-bit fetch is two
# writes. The equivalence check in the testbench -- the same 64 pixels
# both ways -- is what these mutate against.

mutate "a slower sprite also steps on the clock hpos changes" denise8362/denise8362.sv '
s = s.replace("                  : pix_en & ((pf_idx & ((4\x27d1 << sh) - 4\x27d1)) == 4\x27d0);",
              "                  : spr_new | (pix_en & ((pf_idx & ((4\x27d1 << sh) - 4\x27d1)) == 4\x27d0));")
'

mutate "the wide bus is ignored" denise8362/denise_bitplanes.sv '
s = s.replace("    wire [2:0] step = wide ? 3\x27d2 : 3\x27d1;",
              "    wire [2:0] step = 3\x27d1;")
s = s.replace("""                latch[p]  <= wide ? SW\x27({latch[p], din_hi, din})
                                  : SW\x27({latch[p], din});""",
"""                latch[p]  <= SW\x27({latch[p], din});""")
'

mutate "the halves of a long word are swapped" denise8362/denise_bitplanes.sv '
s = s.replace("latch[p]  <= wide ? SW\x27({latch[p], din_hi, din})",
              "latch[p]  <= wide ? SW\x27({latch[p], din, din_hi})")
s = s.replace("        wire [SW-1:0] fresh = wide ? SW\x27({latch[p], din_hi, din})",
              "        wire [SW-1:0] fresh = wide ? SW\x27({latch[p], din, din_hi})")
'

# A load between two strobes: the pixel before stays up until it comes,
# and only until the next strobe.

mutate "the empty shifter is shown until a late load" denise8362/denise_bitplanes.sv '
s = s.replace("spent ? scroller[p][0] : shifter[p][SW-1]", "shifter[p][SW-1]")
'

mutate "the held pixel outlives its strobe" denise8362/denise_bitplanes.sv '
s = s.replace("wire spent = !pix_en && shifted", "wire spent = shifted")
'

mutate "a wide write counts as one word" denise8362/denise_bitplanes.sv '
s = s.replace("                wcount[p] <= (wcount[p] == words - step) ? 3\x27d0\n                                                         : wcount[p] + step;",
              "                wcount[p] <= (wcount[p] == words - step) ? 3\x27d0\n                                                         : wcount[p] + 3\x27d1;")
'

# (A mutation that removed the AGA gate on `wide` would do nothing
# here, where AGA is 1. It lives in mutants-denise8362.sh, against an
# OCS part that must ignore the pin.)

# A stray plane-1 write slips the count; the line and FMODE frame it.
mutate "the word count is not framed by the line" denise8362/denise_bitplanes.sv '
s = s.replace("            end else if (line_start || wr_fmode) begin", "            end else if (wr_fmode) begin")
'

mutate "the word count survives an FMODE write" denise8362/denise_bitplanes.sv '
s = s.replace("            end else if (line_start || wr_fmode) begin", "            end else if (line_start) begin")
'

mutate "the shifters never see the line start" denise8362/denise8362.sv '
s = s.replace(".hpos(hpos), .line_start(line_start),\n        .planes(planes),", ".hpos(hpos), .line_start(1\x27b0),\n        .planes(planes),")
'

mutate "the load still waits for four narrow words" denise8362/denise_bitplanes.sv '
s = s.replace("              & (wcount[0] == words - step);",
              "              & (wcount[0] == words - 3\x27d1);")
'

mutate "only the fresh word knows the bus is wide" denise8362/denise_bitplanes.sv '
s = s.replace("""                latch[p]  <= wide ? SW\x27({latch[p], din_hi, din})
                                  : SW\x27({latch[p], din});""",
"""                latch[p]  <= SW\x27({latch[p], din});""")
'

# ---- the WIDE SPRITE FETCH (FMODE 3..2) ----------------------------------
#
# Lisa assembles a wide sprite\x27s words the way it assembles a wide
# bitplane\x27s, and this is the build where the shifters are 64 bits and
# the width is visible at all. The one that matters most is the TAP: a
# fetch is assembled newest-at-the-bottom, so a narrow fetch on a wide
# build sits in the LOW sixteen bits -- and a core that always read the
# top of the register would show every ECS-style sprite as 48 blank
# pixels followed by its data.

mutate "the tap is the top of the register, not of the fetch" denise8362/denise_sprites.sv '
s = s.replace("    wire [TW-1:0] tap = TW\x27(7\x27(wide) * 7\x27d16 - 7\x27d1);",
              "    wire [TW-1:0] tap = TW\x27(WIDTH - 1);")
'

mutate "a wide sprite shows sixteen pixels" denise8362/denise_sprites.sv '
s = s.replace("count   <= 7\x27(wide) * 7\x27d16;", "count   <= 7\x27d16;")
'

# "A wide sprite shows the whole register however little was fetched"
# (count = WIDTH) became an equivalent mutant with the holding registers:
# the shifter is loaded whole from them and zeros follow the fetched
# words, so the extra count shows nothing, and a new match no longer
# waits for the count to run out.

mutate "the sprite width is read from the bitplane field of FMODE" denise8362/denise_sprites.sv '
s = s.replace("            unique case (fmode_s[3:2])", "            unique case (fmode_s[1:0])")
'

mutate "a 64-bit sprite fetch is read as 32-bit" denise8362/denise_sprites.sv '
s = s.replace("                2\x27b11: wide = 3\x27d4;", "                2\x27b11: wide = 3\x27d2;")
'

mutate "each word of a fetch overwrites the last" denise8362/denise_sprites.sv '
s = s.replace("                    hold_a  <= WIDTH\x27({hold_a, din});",
              "                    hold_a  <= WIDTH\x27(din);")
'

mutate "the sprites do not see FMODE at all" denise8362/denise_sprites.sv '
s = s.replace("        else if (we && addr == A_FMODE_S[8:1] && WIDTH > 16)",
              "        else if (1\x27b0)")
'

# EXTRA HALF-BRITE IS A SIX-PLANE MODE WITH A FIVE-BIT PALETTE, and on
# AGA -- where the index reaches all 256 registers -- bit 5 has to be
# masked out of the lookup. This mutation is caught by tb_denise_lisa,
# which is the only build with 256 registers in it; on this one the
# table is 32 entries and the mask happens by itself, which is exactly
# why the fault lived here undisturbed.
mutate "EHB looks the index up unmasked" denise8362/denise_colortable.sv '
s = s.replace("""                         ? (ham8 ? AW\x27({2\x27b00, dix[7:2]})
                                 : (ehb ? AW\x27({3\x27b000, dix[4:0]})
                                        : AW\x27(dix)))""",
"""                         ? (ham8 ? AW\x27({2\x27b00, dix[7:2]})
                                 : AW\x27(dix))""")
'

mutate "a wide load is shown at once, off the grid" denise8362/denise_bitplanes.sv '
s = s.replace("        wire [9:0]  sh_sum = 10\x27(dly) + {2\x27b00, wext, 2\x27b00};", "        wire [9:0]  sh_sum = 10\x27(dly);")
'

mutate "the grid is the lores one in hires too" denise8362/denise_bitplanes.sv '
s = s.replace("                        : hires      ? 9\x27(8 * 32\x27(words))", "                        : hires      ? 9\x27(16 * 32\x27(words))")
'

mutate "FMODE 0 is put on a grid as well" denise8362/denise_bitplanes.sv '
s = s.replace("    wire  [8:0] unit_lo = (words == 3\x27d1) ? 9\x27d0", "    wire  [8:0] unit_lo = (words == 3\x27d1) ? 9\x27d16")
'

mutate "the beam is taken in lores pixels, not colour clocks" denise8362/denise_bitplanes.sv '
s = s.replace("6\x27((9\x27(W_PHASE) - 9\x27({hpos, 1\x27b0})) & (unit_lo - 9\x27d1));", "6\x27((9\x27(W_PHASE) - hpos) & (unit_lo - 9\x27d1));")
'

mutate "the delay runs the wrong way round the unit" denise8362/denise_bitplanes.sv '
s = s.replace("6\x27((9\x27(W_PHASE) - 9\x27({hpos, 1\x27b0})) & (unit_lo - 9\x27d1));", "6\x27((9\x27({hpos, 1\x27b0}) - 9\x27(W_PHASE)) & (unit_lo - 9\x27d1));")
'

mutate "the delay follows the beam instead of the load" denise8362/denise_bitplanes.sv '
s = s.replace("        else if (load) begin\n            wext", "        else begin\n            wext")
'

mutate "AGA scroll: the two upper bits are ignored" denise8362/denise_bitplanes.sv '
s = s.replace("    wire [7:0] pf1_h = {bplcon1[11:10], bplcon1[3:0], bplcon1[9:8]};", "    wire [7:0] pf1_h = {2\x27b00, bplcon1[3:0], bplcon1[9:8]};")
'

mutate "AGA scroll: the fine and coarse pairs swapped" denise8362/denise_bitplanes.sv '
s = s.replace("    wire [7:0] pf1_h = {bplcon1[11:10], bplcon1[3:0], bplcon1[9:8]};", "    wire [7:0] pf1_h = {bplcon1[9:8], bplcon1[3:0], bplcon1[11:10]};")
'

mutate "AGA scroll: PF1 takes the PF2 high bits" denise8362/denise_bitplanes.sv '
s = s.replace("    wire [7:0] pf1_h = {bplcon1[11:10], bplcon1[3:0], bplcon1[9:8]};", "    wire [7:0] pf1_h = {bplcon1[15:14], bplcon1[3:0], bplcon1[13:12]};")
'

mutate "AGA scroll: BPLCON1 high byte not stored" denise8362/denise_bitplanes.sv '
s = s.replace("            if (wr_bplcon1) bplcon1 <= (PLANES >= 8) ? din : {8\x27d0, din[7:0]};", "            if (wr_bplcon1) bplcon1 <= {8\x27d0, din[7:0]};")
'

mutate "sprites shift at the playfield rate" denise8362/denise8362.sv '
s = s.replace("                  : (sh == 2\x27d0) ? pix_en", "                  : 1\x27b1 ? pix_en")
'

mutate "SPRES is ignored" denise8362/denise8362.sv '
s = s.replace("    wire [1:0] spr_res = (spres != 2\x27d0) ? spres : (shres ? 2\x27d2 : 2\x27d1);",
              "    wire [1:0] spr_res = (shres ? 2\x27d2 : 2\x27d1);")
'

mutate "the second sprite pixel of a clock comes a playfield pulse early" denise8362/denise8362.sv '
s = s.replace("                  : pix_en & ((pf_idx & ((4\x27d1 << sh) - 4\x27d1)) == 4\x27d0);",
              "                  : pix_en & (pf_idx[0] == 1\x27b1);")
'

mutate "the window\x27s lores pixel is counted a pulse late" denise8362/denise8362.sv '
s = s.replace("                     : pix_en & ((pf_idx & ((4\x27d1 << lo_sh) - 4\x27d1)) == 4\x27d0);",
              "                     : pix_en & (((pf_idx - 4\x27d1) & ((4\x27d1 << lo_sh) - 4\x27d1)) == 4\x27d0);")
'

mutate "a wide load adds the scroll after the grid, not modulo the unit" denise8362/denise_bitplanes.sv '
s = s.replace("        wire [9:0]  sh  = (unit_lo == 9\x27d0) ? sh_sum", "        wire [9:0]  sh  = 1\x27b1 ? sh_sum")
'

mutate "a sprite faster than the playfield is clamped to the playfield" denise8362/denise8362.sv '
s = s.replace("    assign spr_en = (spr_res > pf_res) ? fast_spr_en", "    assign spr_en = 1\x27b0 ? fast_spr_en")
'

mutate "a fast sprite shifts on every super-hires pulse whatever SPRES says" denise8362/denise8362.sv '
s = s.replace("    wire [1:0] fsh = 2\x27(2\x27d3 - spr_res);", "    wire [1:0] fsh = 2\x27d0;")
'

mutate "an odd HSTART starts on the next sprite pixel, not lores pixel" denise8362/denise_sprites.sv '
s = s.replace("                end else if (pend && lo_en) begin", "                end else if (pend && pix_en) begin")
'

mutate "an even HSTART starts when hpos arrives, not at the boundary" denise8362/denise8362.sv '
s = s.replace("    assign spr_lo_end = lo_en & h2 & ~spr_new & ~(spr_res > pf_res);", "    assign spr_lo_end = 1\x27b0;")
'

mutate "the boundary start does not stop the match after it" denise8362/denise_sprites.sv '
s = s.replace("end else if (armed && !pend && !early_q && (hpos != hq || !armed_q)",
              "end else if (armed && !pend && (hpos != hq || !armed_q)")
'

mutate "the boundary start is taken at the clock middle too" denise8362/denise8362.sv '
s = s.replace("    assign spr_lo_end = lo_en & h2 & ~spr_new & ~(spr_res > pf_res);", "    assign spr_lo_end = lo_en & ~spr_new & ~(spr_res > pf_res);")
'

mutate "a fast sprite starts at the boundary too" denise8362/denise8362.sv '
s = s.replace("    assign spr_lo_end = lo_en & h2 & ~spr_new & ~(spr_res > pf_res);", "    assign spr_lo_end = lo_en & h2 & ~spr_new;")
'

mutate "RDRAM does not stop a colour write" denise8362/denise_colortable.sv '
s = s.replace("end else if (we && sel && !((AGA != 0) && rdram)) begin", "end else if (we && sel) begin")
'

mutate "the colour registers answer without RDRAM" denise8362/denise_colortable.sv '
s = s.replace("assign dout_oe = (AGA != 0) & ~we & sel & rdram;", "assign dout_oe = (AGA != 0) & ~we & sel;")
'

mutate "RDRAM is read from the wrong BPLCON2 bit" denise8362/denise_priority.sv '
s = s.replace("assign rdram = bplcon2[8];", "assign rdram = bplcon2[7];")
'

mutate "BPLAM leaves the playfield index 0 alone" denise8362/denise_priority.sv '
s = s.replace("""        else if (pf_ena)
            index = pf_final;      // the playfield\x27s index 0, BPLAM and all
""", "")
'

mutate "a wide load on a strobe waits for the next strobe" denise8362/denise_bitplanes.sv '
s = s.replace("""    wire load_strobe = load & pix_en & (PLANES >= 8)
                     & ((words != 3\x27d1) | bplcon0[6]);""",
              "    wire load_strobe = 1\x27b0;")
'

mutate "a wide load on a strobe does not show its first pixel there" denise8362/denise_bitplanes.sv '
s = s.replace("""                            load_strobe ? load_top[p]
                          : spent ? scroller[p][0] : shifter[p][SW-1]};""",
              """                            spent ? scroller[p][0] : shifter[p][SW-1]};""")
'

mutate "a super-hires one-word load waits for the next strobe" denise8362/denise_bitplanes.sv '
s = s.replace("                     & ((words != 3\x27d1) | bplcon0[6]);",
              "                     & (words != 3\x27d1);")
'

mutate "a super-hires wide unit is loaded on its last word" denise8362/denise_bitplanes.sv '
s = s.replace("    wire stream = (PLANES >= 8) & bplcon0[6] & (words > step);",
              "    wire stream = 1\x27b0;")
'

mutate "a super-hires wide unit streams in lores and hires too" denise8362/denise_bitplanes.sv '
s = s.replace("    wire stream = (PLANES >= 8) & bplcon0[6] & (words > step);",
              "    wire stream = (PLANES >= 8) & (words > step);")
'

mutate "a streamed unit later words are dropped" denise8362/denise_bitplanes.sv '
s = s.replace("""            else if (fill && wr_this)""", """            else if (1\x27b0)""")
'

mutate "a streamed word is placed without this clock shift" denise8362/denise_bitplanes.sv '
s = s.replace("(at_unit << (shifted + 7\x27(pix_en)))", "(at_unit << shifted)")
'

mutate "a streamed word ignores where it is in the unit" denise8362/denise_bitplanes.sv '
s = s.replace(">> (7\x27d16 * 7\x27(wcount[p]));", ">> 7\x27d16;")
'

mutate "a streamed 32-bit write loses its high half" denise8362/denise_bitplanes.sv '
s = s.replace("(wide ? {din_hi, din, 32\x27h0} : {din, 48\x27h0})", "({din, 48\x27h0})")
'

mutate "a streamed load puts the whole stale latch up" denise8362/denise_bitplanes.sv '
s = s.replace("        wire [SW-1:0] lv = (stream && wr_this)", "        wire [SW-1:0] lv = 1\x27b0")
'

mutate "a hires wide unit is loaded on its last word, not its first" denise8362/denise_bitplanes.sv '
old = "wire stream = (PLANES >= 8) & (bplcon0[6] | bplcon0[15]) & (words > step);"
assert old in s
s = s.replace(old, "wire stream = (PLANES >= 8) & bplcon0[6] & (words > step);")
'

mutate "a lores wide unit is streamed too" denise8362/denise_bitplanes.sv '
old = "wire stream = (PLANES >= 8) & (bplcon0[6] | bplcon0[15]) & (words > step);"
assert old in s
s = s.replace(old, "wire stream = (PLANES >= 8) & (words > step);")
'

mut_summary
