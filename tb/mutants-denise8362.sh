#!/usr/bin/env bash
# mutants-denise8362.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=denise8362
MUT_TB=tb/tb_denise8362.cpp
MUT_INC="common denise8362"
trap mut_cleanup EXIT
MUT_SRC="denise8362/denise8362.sv denise8362/denise_bitplanes.sv \
         denise8362/denise_sprites.sv denise8362/denise_priority.sv \
         denise8362/denise_collision.sv denise8362/denise_colortable.sv \
         denise8362/denise_mouse.sv"
mut_init

# NOT MUTATED ANY MORE: "EHB does not require six planes". It became
# equivalent when denise_bitplanes started gating off the planes BPLCON0
# does not enable -- with fewer than six planes, plane 6 always reads 0,
# so the half-brite bit is never set and EHB has nothing to act on. The
# term stays in the RTL as the statement of the rule.

# NOT MUTATED. Removing the ~dblpf term from ehb_mode changes nothing
# observable: EHB only acts when the colour index has bit 5 set, and a
# dual-playfield index is 1..7 or 9..15 while a sprite index is 16..31 --
# neither ever reaches bit 5. So in dual playfield mode EHB cannot
# trigger whether it is enabled or not. The term is kept because "six
# planes, not HAM, not dual playfield" is how the mode is specified, and
# because it protects the next person who widens the index.

mutate "HAM does not require six planes" denise8362/denise8362.sv '
s = s.replace("    wire ham_mode     = (six_planes | eight_planes) & homod;",
              "    wire ham_mode     = homod;")
'

mutate "five planes counts as six" denise8362/denise8362.sv '
s = s.replace("    wire six_planes   = (bpu == 4\x27d6);",
              "    wire six_planes   = (bpu >= 4\x27d5);")
'

mutate "sprites never reach the collision detector" denise8362/denise8362.sv '
s = s.replace("        .spr_active(spr_active & {8{(win_pix & bpl_on) | brdsprt}}),",
              "        .spr_active(8\x27b0),")
'

mutate "the colour table gets the raw planes, not the priority index" denise8362/denise8362.sv '
s = s.replace("        .pix_en(pix_en), .index(index),",
              "        .pix_en(pix_en), .index({2\x27b00, planes}),")
'

mutate "the mouse is left out of the read bus" denise8362/denise8362.sv '
s = s.replace("    assign dout = dout_collision | dout_mouse | dout_id | dout_colour;",
              "    assign dout = dout_collision | dout_id | dout_colour;")
'

# The ECS additions must not be there on an OCS part. Each of these is
# a chip that answers to something the 8362 ignores.
mutate "an OCS Denise answers the ECS identification" denise8362/denise8362.sv '
s = s.replace("        (ECS != 0 && addr == A_DENISEID[8:1]) ? 16\x27hFFFC : 16\x27h0000;",
              "        (addr == A_DENISEID[8:1]) ? 16\x27hFFFC : 16\x27h0000;")
'

mutate "KILLEHB works on an OCS part" denise8362/denise8362.sv '
s = s.replace("                    & ~(killehb & (ECS != 0));", "                    & ~killehb;")
'

mutate "the playfield is visible in the border" denise8362/denise8362.sv '
s = s.replace("        .pf_ena(win_pix & bpl_on), .spr_ena((win_pix & bpl_on) | brdsprt),",
              "        .pf_ena(1\x27b1), .spr_ena((win_pix & bpl_on) | brdsprt),")
'

mutate "line_start never reaches the colour table" denise8362/denise8362.sv '
s = s.replace("        .ehb(ehb_mode), .line_start(line_start),",
              "        .ehb(ehb_mode), .line_start(1\x27b0),")
'
# A part without BPLCON4 has no palette offsets to read, and the value
# it behaves as is ONE -- sprites in colours 16..31. Driving zero there
# would put every sprite in the bitplane colours.
mutate "an OCS part puts its sprites at colour 0" denise8362/denise8362.sv '
s = s.replace("    wire [3:0] esprm = (AGA != 0) ? bplcon4[7:4] : 4\x27d1;",
              "    wire [3:0] esprm = (AGA != 0) ? bplcon4[7:4] : 4\x27d0;")
s = s.replace("    wire [3:0] osprm = (AGA != 0) ? bplcon4[3:0] : 4\x27d1;",
              "    wire [3:0] osprm = (AGA != 0) ? bplcon4[3:0] : 4\x27d0;")
'

# ---- which addresses the chip answers ----------------------------------------
#
# Each of these is a chip that fights Agnus or Paula for the data bus,
# or one that leaves a register of its own floating. Neither is visible
# in `dout`, which is why the core has a separate enable.

mutate "the chip answers every address" denise8362/denise8362.sv '
s = s.replace("    assign dout_oe = oe_collision | oe_mouse | oe_id | oe_colour;",
              "    assign dout_oe = 1\x27b1;")
'

mutate "the chip never answers at all" denise8362/denise8362.sv '
s = s.replace("    assign dout_oe = oe_collision | oe_mouse | oe_id | oe_colour;",
              "    assign dout_oe = 1\x27b0;")
'

mutate "collision is left out of the answer" denise8362/denise8362.sv '
s = s.replace("    assign dout_oe = oe_collision | oe_mouse | oe_id | oe_colour;",
              "    assign dout_oe = oe_mouse | oe_id | oe_colour;")
'

mutate "the mouse counters are left out of the answer" denise8362/denise8362.sv '
s = s.replace("    assign dout_oe = oe_collision | oe_mouse | oe_id | oe_colour;",
              "    assign dout_oe = oe_collision | oe_id | oe_colour;")
'

mutate "the answer is derived from the value, not the decode" denise8362/denise8362.sv '
s = s.replace("    assign dout_oe = oe_collision | oe_mouse | oe_id | oe_colour;",
              "    assign dout_oe = (dout != 16\x27h0000);")
'

mutate "the mouse answers JOYTEST, which is write-only" denise8362/denise_mouse.sv '
s = s.replace("    assign dout_oe = sel_joy0 | sel_joy1;",
              "    assign dout_oe = sel_joy0 | sel_joy1 | (addr == A_JOYTEST[8:1]);")
'

mutate "an OCS part reads its colour registers back" denise8362/denise_colortable.sv '
s = s.replace("    assign dout_oe = (AGA != 0) & ~we & sel & rdram;",
              "    assign dout_oe = ~we & sel & rdram;")
s = s.replace("        if ((AGA != 0) && ~we && sel && rdram)", "        if (~we && sel && rdram)")
'

# ---- the wide bus is AGA's alone ---------------------------------------------

mutate "an OCS part takes the wide path too" denise8362/denise8362.sv '
s = s.replace("        .wide(wide & (AGA != 0)), .din_hi(din_hi),",
              "        .wide(wide), .din_hi(din_hi),")
'

# ---- the colour burst, as the chip wires it -----------------------------
#
# The window itself is mutants-denise_burst.sh\x27s; what these two are
# about is the WIRING, which is this chip\x27s. A gate given a tied-off
# vsync puts a burst in the middle of the broad pulses, where a
# receiver phase-locks to something that is not a back porch.

mutate "the burst gate is given no vertical sync" denise8362/denise8362.sv '
s = s.replace("        .vsync      (vsync),\n        .burst      (burst)",
              "        .vsync      (1\x27b0),\n        .burst      (burst)")
'

mutate "the burst gate is given no line start" denise8362/denise8362.sv '
s = s.replace("        .line_start (line_start),\n        .vsync      (vsync),",
              "        .line_start (1\x27b0),\n        .vsync      (vsync),")
'

mutate "an odd window start is rounded to the clock" denise8362/denise8362.sv '
s = s.replace("    wire h_kill = (dw_start[0] && spr_hq == {1\x27b0, dw_start[8:1]} && !h2)\n",
              "    wire h_kill = 1\x27b0\n")
'

mutate "the opening clock shows the pixel before the window" denise8362/denise8362.sv '
s = s.replace("                | (spr_new     && hpos   == {1\x27b0, dw_start[8:1]})\n", "")
'

mutate "an odd window stop is rounded to the clock" denise8362/denise8362.sv '
s = s.replace("                | (dw_stop[0]  && spr_hq == {1\x27b0, dw_stop[8:1]}  &&  h2);",
              "                ;")
'

mutate "the window is whole colour clocks again" denise8362/denise8362.sv '
s = s.replace("    wire win_pix = window & ~h_kill;", "    wire win_pix = window;")
'

mutate "the second lores pixel of a clock is never known" denise8362/denise8362.sv '
s = s.replace("        else if (lo_en)   h2 <= 1\x27b1;", "        else if (lo_en)   h2 <= 1\x27b0;")
'

mutate "DIWSTOP leaves the ninth bit clear" denise8362/denise8362.sv '
s = s.replace("            if (addr == A_DIWSTOP[8:1]) dw_stop  <= {1\x27b1, din[7:0]};",
              "            if (addr == A_DIWSTOP[8:1]) dw_stop  <= {1\x27b0, din[7:0]};")
'

mutate "sprites are shown before the line's first BPL1DAT" denise8362/denise8362.sv '
s = s.replace("        .pf_ena(win_pix & bpl_on), .spr_ena((win_pix & bpl_on) | brdsprt),",
              "        .pf_ena(win_pix & bpl_on), .spr_ena(win_pix | brdsprt),")
'

mutate "a line start does not take the BPL1DAT permission away" denise8362/denise8362.sv '
s = s.replace("        if (rst || line_start)               bpl_on <= 1\x27b0;",
              "        if (rst)                             bpl_on <= 1\x27b0;")
'

mutate "hidden sprites still collide" denise8362/denise8362.sv '
s = s.replace("        .spr_active(spr_active & {8{(win_pix & bpl_on) | brdsprt}}),",
              "        .spr_active(spr_active),")
'

mutate "the sprite is shown at its HSTART, as the HRM has it" denise8362/denise8362.sv '
s = s.replace(".HDELAY(1)) u_spr (", ".HDELAY(0)) u_spr (")
'

mutate "the sprite is shown two pixels right" denise8362/denise8362.sv '
s = s.replace(".HDELAY(1)) u_spr (", ".HDELAY(2)) u_spr (")
'

mut_summary
