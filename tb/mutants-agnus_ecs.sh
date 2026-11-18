#!/usr/bin/env bash
# mutants-agnus_ecs.sh - what ECS adds to Agnus.
#
# Only the ECS additions are mutated: the programmable beam, DIWHIGH,
# and the identification. Agnus, and the Fat Agnus additions under it,
# have their own suites.
#
# The ones that matter most are the "stored but ignored" mutations. A
# recreation that keeps BEAMCON0 and the eleven beam registers and goes
# on using 227x312 reads back perfectly and shows the wrong picture, so
# every check here COUNTS something rather than reading a register.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_ecs
MUT_TB=tb/tb_agnus_ecs.cpp
MUT_SRC="agnus8367/agnus_ecs.sv agnus8367/agnus_fat.sv \
         agnus8367/agnus8367.sv \
         agnus8367/agnus_beam.sv agnus8367/agnus_copper.sv \
         agnus8367/agnus_blitter.sv agnus8367/agnus_dma.sv \
         agnus8367/agnus_bpldma.sv agnus8367/agnus_ptrdma.sv"
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
mut_init

# ---- the part itself ----------------------------------------------------

mutate "the ECS part is built as an OCS one" agnus8367/agnus_ecs.sv '
s = s.replace("        .ECS(1),", "        .ECS(0),")
'

mutate "the ECS part reports an OCS identification" agnus8367/agnus_ecs.sv '
s = s.replace("    parameter logic [6:0] CHIP_ID = 7\x27h20",
              "    parameter logic [6:0] CHIP_ID = 7\x27h00")
'

mutate "the ECS part has only 512 KB of chip RAM" agnus8367/agnus_ecs.sv '
s = s.replace("    parameter int CHIP_RAM_512K = 2,",
              "    parameter int CHIP_RAM_512K = 1,")
'

# ---- the identification -------------------------------------------------

mutate "the identification is merged into the wrong bits" agnus8367/agnus_fat.sv '
s = s.replace("            dout = {agnus_dout[15], ident, agnus_dout[7:0]};",
              "            dout = {agnus_dout[15:9], ident, agnus_dout[1:0]};")
'

mutate "the NTSC bit of the identification is static" agnus8367/agnus_fat.sv '
s = s.replace("""    wire [6:0] ident = CHIP_ID
                     | ((ECS != 0 && !pal_mode) ? 7\x27b0010000 : 7\x27b0000000);""",
"""    wire [6:0] ident = CHIP_ID;""")
'

mutate "the NTSC bit of the identification is the wrong bit" agnus8367/agnus_fat.sv '
s = s.replace("? 7\x27b0010000 : 7\x27b0000000);", "? 7\x27b0001000 : 7\x27b0000000);")
'

mutate "the NTSC bit follows the pin, not BEAMCON0" agnus8367/agnus_fat.sv '
s = s.replace("(ECS != 0 && !pal_mode)", "(ECS != 0 && ntsc)")
'

# ---- the programmable beam ---------------------------------------------

mutate "BEAMCON0 and the beam registers are stored and ignored" agnus8367/agnus_beam.sv '
s = s.replace("    wire [8:0] h_len = varbeamen ? (htotal + 9\x27d1) : h_len_fixed;",
              "    wire [8:0] h_len = h_len_fixed;")
'

mutate "VTOTAL is stored and ignored" agnus8367/agnus_beam.sv '
s = s.replace("    wire [10:0] v_len = (varbeamen ? (vtotal + 11\x27d1)",
              "    wire [10:0] v_len = (1\x27b0 ? (vtotal + 11\x27d1)")
'

mutate "the programmable beam needs no VARBEAMEN" agnus8367/agnus_beam.sv '
s = s.replace("    wire varbeamen = beamcon0[7];    // use HTOTAL/VTOTAL -- the master",
              "    wire varbeamen = 1\x27b1;    // use HTOTAL/VTOTAL -- the master")
'

mutate "HTOTAL is the line LENGTH rather than the last count" agnus8367/agnus_beam.sv '
s = s.replace("varbeamen ? (htotal + 9\x27d1) : h_len_fixed;",
              "varbeamen ? htotal : h_len_fixed;")
'

mutate "VTOTAL is the frame LENGTH rather than the last line" agnus8367/agnus_beam.sv '
s = s.replace("(varbeamen ? (vtotal + 11\x27d1)", "(varbeamen ? (vtotal + 11\x27d0)")
'

mutate "the beam registers are shifted, as in minimig" agnus8367/agnus_beam.sv '
s = s.replace("            A_HTOTAL[8:1]   : htotal   <= {1\x27b0, din[7:0]};",
              "            A_HTOTAL[8:1]   : htotal   <= {din[7:0], 1\x27b0};")
'

mutate "HSSTRT and HSSTOP swap" agnus8367/agnus_beam.sv '
s = s.replace("""            A_HSSTRT[8:1]   : hsstrt   <= {1\x27b0, din[7:0]};
            A_HSSTOP[8:1]   : hsstop   <= {1\x27b0, din[7:0]};""",
"""            A_HSSTRT[8:1]   : hsstop   <= {1\x27b0, din[7:0]};
            A_HSSTOP[8:1]   : hsstrt   <= {1\x27b0, din[7:0]};""")
'

mutate "the programmable sync needs no VARHSYEN" agnus8367/agnus_beam.sv '
s = s.replace("""    wire [8:0]  hs_start = (varbeamen && varhsyen) ? hsstrt : 9\x27(HSYNC_START);
    wire [8:0]  hs_stop  = (varbeamen && varhsyen) ? hsstop : 9\x27(HSYNC_END);""",
"""    wire [8:0]  hs_start = varbeamen ? hsstrt : 9\x27(HSYNC_START);
    wire [8:0]  hs_stop  = varbeamen ? hsstop : 9\x27(HSYNC_END);""")
'

mutate "the programmable vertical sync needs no VARVSYEN" agnus8367/agnus_beam.sv '
s = s.replace("""    wire [10:0] vs_start = (varbeamen && varvsyen) ? vsstrt : 11\x27(VSYNC_START);
    wire [10:0] vs_stop  = (varbeamen && varvsyen) ? vsstop : 11\x27(VSYNC_END);""",
"""    wire [10:0] vs_start = varbeamen ? vsstrt : 11\x27(VSYNC_START);
    wire [10:0] vs_stop  = varbeamen ? vsstop : 11\x27(VSYNC_END);""")
'

mutate "the programmable horizontal blank cannot wrap a line" agnus8367/agnus_beam.sv '
s = s.replace("""            if (h == hbstop)      hblank_prog <= 1\x27b0;
            else if (h == hbstrt) hblank_prog <= 1\x27b1;""",
"""            hblank_prog <= (h >= hbstrt) & (h < hbstop);""")
'

mutate "the vertical blank is a comparison, so VBSTRT 0 blanks the frame" agnus8367/agnus_beam.sv '
s = s.replace("""            if (line_start) begin
                if (v == vbstop)      vblank_prog <= 1\x27b0;
                else if (v == vbstrt) vblank_prog <= 1\x27b1;
            end""",
"""            if (line_start)
                vblank_prog <= (v >= vbstrt);""")
'

mutate "the vertical blank ignores VARVBEN" agnus8367/agnus_beam.sv '
s = s.replace("    assign vblank = (varbeamen && varvben) ? vblank_prog",
              "    assign vblank = (varbeamen            ) ? vblank_prog")
'

# ---- long lines --------------------------------------------------------

mutate "LOLDIS does nothing" agnus8367/agnus_beam.sv '
s = s.replace("                    if (pal_mode || (loldis && varbeamen))",
              "                    if (pal_mode)")
'

mutate "long lines happen in PAL too" agnus8367/agnus_beam.sv '
s = s.replace("                    if (pal_mode || (loldis && varbeamen))",
              "                    if (loldis && varbeamen)")
'

mutate "LOL is not reported in VPOSR" agnus8367/agnus_beam.sv '
s = s.replace("                 ? {lof_q, 7\x27b0000000, lol_q, 4\x27b0000, v_rd[10:8]}",
              "                 ? {lof_q, 7\x27b0000000, 1\x27b0, 4\x27b0000, v_rd[10:8]}")
'

mutate "VPOSR reports one bit of vertical position, as on OCS" agnus8367/agnus_beam.sv '
s = s.replace("                 ? {lof_q, 7\x27b0000000, lol_q, 4\x27b0000, v_rd[10:8]}",
              "                 ? {lof_q, 7\x27b0000000, lol_q, 6\x27b000000, v_rd[8]}")
'

mutate "VPOS writes one bit of vertical position, as on OCS" agnus8367/agnus_beam.sv '
s = s.replace("                v[10:8] <= (ECS != 0) ? din[2:0] : {2\x27b00, din[0]};",
              "                v[10:8] <= {2\x27b00, din[0]};")
'

# ---- DIWHIGH -----------------------------------------------------------

mutate "DIWHIGH does nothing" agnus8367/agnus_bpldma.sv '
s = s.replace("                if (ECS != 0 && addr == A_DIWHIGH[8:1]) begin",
              "                if (1\x27b0 && addr == A_DIWHIGH[8:1]) begin")
'

mutate "DIWHIGH start and stop fields swap" agnus8367/agnus_bpldma.sv '
s = s.replace("""                    vstrt_hi <= din[2:0];
                    hstrt_hi <= din[5];
                    vstop_hi <= din[10:8];""",
"""                    vstrt_hi <= din[10:8];
                    hstrt_hi <= din[5];
                    vstop_hi <= din[2:0];""")
'

mutate "writing DIWSTRT leaves DIWHIGH's high bits in place" agnus8367/agnus_bpldma.sv '
s = s.replace("""                if (addr == A_DIWSTRT[8:1]) begin
                    diwstrt  <= din;
                    vstrt_hi <= 3\x27d0;""",
"""                if (addr == A_DIWSTRT[8:1]) begin
                    diwstrt  <= din;""")
'

mutate "writing DIWSTOP leaves DIWHIGH's high bits in place" agnus8367/agnus_bpldma.sv '
s = s.replace("""                    diwstop  <= din;
                    vstop_hi <= {2\x27b00, ~din[15]};""",
"""                    diwstop  <= din;""")
'

mutate "the display window ignores its high bits" agnus8367/agnus_bpldma.sv '
s = s.replace("    wire [10:0] diw_vstart = {vstrt_hi, diwstrt[15:8]};",
              "    wire [10:0] diw_vstart = {3\x27b000, diwstrt[15:8]};")
'

# ---- the answer reaches the pins ---------------------------------------------

mutate "the read enable is not connected through" agnus8367/agnus_ecs.sv '
s = s.replace("        .dout_oe(dout_oe),", "        .dout_oe(),")
s = s.replace("    output var logic         dout_oe,    // this chip is answering",
              "    output var logic         dout_oe = 1\x27b0,  // this chip is answering")
'

# ---- HCENTER, and vertical sync as a POSITION -----------------------------
#
# An interlaced display\x27s two fields are half a line apart and the half
# line is in the vertical sync pulse: one field\x27s starts where
# horizontal sync does, the other\x27s at HCENTER. Every mutation here is
# a machine whose two fields land on top of each other -- an interlaced
# picture that flickers and shows half the lines it should.

mutate "vertical sync is a line comparison, not a position" agnus8367/agnus_beam.sv '
s = s.replace("    assign vsync = vsync_q;",
              "    assign vsync = (v >= vs_start) & (v < vs_stop);")
'

mutate "the long field sync starts where the short field\x27s does" agnus8367/agnus_beam.sv '
s = s.replace("""    wire vs_set   = lof_q ? ((v == vs_start) & (h == hcenter_eff))
                          : ((v == vs_start) & (h == hs_start));""",
"""    wire vs_set   = (v == vs_start) & (h == hs_start);""")
'

mutate "the short field sync starts at HCENTER too" agnus8367/agnus_beam.sv '
s = s.replace("""    wire vs_set   = lof_q ? ((v == vs_start) & (h == hcenter_eff))
                          : ((v == vs_start) & (h == hs_start));""",
"""    wire vs_set   = (v == vs_start) & (h == hcenter_eff);""")
'

mutate "the long field pulse ends on the VSSTOP line, not the next" agnus8367/agnus_beam.sv '
s = s.replace("    wire vs_clear = lof_q ? ((v == vs_stop + 11\x27d1) & (h == hs_start))",
              "    wire vs_clear = lof_q ? ((v == vs_stop) & (h == hs_start))")
'

mutate "HCENTER is ignored and the half line is half the line" agnus8367/agnus_beam.sv '
s = s.replace("""    wire [8:0] hcenter_eff = (varbeamen && varhsyen) ? hcenter
                                                     : 9\x27(HSYNC_START);""",
"""    wire [8:0] hcenter_eff = 9\x27(H_LEN_PAL / 2);""")
'

mutate "the set wins over the clear, so a pulse never ends" agnus8367/agnus_beam.sv '
s = s.replace("""            if (vs_clear)    vsync_q <= 1\x27b0;
            else if (vs_set) vsync_q <= 1\x27b1;""",
"""            if (vs_set)        vsync_q <= 1\x27b1;
            else if (vs_clear) vsync_q <= 1\x27b0;""")
'

# ---- composite sync ------------------------------------------------------
#
# The two syncs on one wire, serrated before each horizontal sync so a
# receiver keeps line lock through a vertical pulse.

mutate "composite sync carries only the horizontal pulse" agnus8367/agnus_beam.sv '
s = s.replace("    assign csync = (hsync | vsync) & ~vser;",
              "    assign csync = hsync & ~vser;")
'

mutate "composite sync carries only the vertical pulse" agnus8367/agnus_beam.sv '
s = s.replace("    assign csync = (hsync | vsync) & ~vser;",
              "    assign csync = vsync & ~vser;")
'

mutate "composite sync is not serrated" agnus8367/agnus_beam.sv '
s = s.replace("    assign csync = (hsync | vsync) & ~vser;",
              "    assign csync = (hsync | vsync);")
'

mutate "the serration is the sync pulse itself" agnus8367/agnus_beam.sv '
s = s.replace("    wire       vser     = (h >= (hs_start - hs_width)) & (h < hs_start);",
              "    wire       vser     = (h >= hs_start) & (h < hs_stop);")
'

mutate "composite sync is asserted all the time" agnus8367/agnus_beam.sv '
s = s.replace("    assign csync = (hsync | vsync) & ~vser;",
              "    assign csync = 1\x27b1;")
'

# ---- the sync polarities, 2..0 -------------------------------------------

mutate "the sync polarities are not reported to the pads" agnus8367/agnus_beam.sv '
s = s.replace("    assign sync_true = (ECS != 0) ? beamcon0[2:0] : 3\x27b000;",
              "    assign sync_true = 3\x27b000;")
'

mutate "the sync polarities are read from the wrong bits" agnus8367/agnus_beam.sv '
s = s.replace("    assign sync_true = (ECS != 0) ? beamcon0[2:0] : 3\x27b000;",
              "    assign sync_true = (ECS != 0) ? beamcon0[5:3] : 3\x27b000;")
'

mutate "the polarity bits are reported in the wrong order" agnus8367/agnus_beam.sv '
s = s.replace("    assign sync_true = (ECS != 0) ? beamcon0[2:0] : 3\x27b000;",
              "    assign sync_true = (ECS != 0) ? {beamcon0[0], beamcon0[1], beamcon0[2]} : 3\x27b000;")
'

# ---- HARDDIS -------------------------------------------------------------
#
# The hardware limits of the fetch window, and what removes them. The
# resolution is minimig\x27s: the bit, OR either programmable enable.

mutate "HARDDIS does nothing" agnus8367/agnus_beam.sv '
s = s.replace("    assign harddis = (ECS != 0) & (harddis_b | varbeamen | varvben);",
              "    assign harddis = 1\x27b0;")
'

mutate "a programmable beam keeps the hardware limits" agnus8367/agnus_beam.sv '
s = s.replace("    assign harddis = (ECS != 0) & (harddis_b | varbeamen | varvben);",
              "    assign harddis = (ECS != 0) & harddis_b;")
'

mutate "a programmable vertical blank keeps them" agnus8367/agnus_beam.sv '
s = s.replace("    assign harddis = (ECS != 0) & (harddis_b | varbeamen | varvben);",
              "    assign harddis = (ECS != 0) & (harddis_b | varbeamen);")
'

mutate "HARDDIS is the wrong bit of BEAMCON0" agnus8367/agnus_beam.sv '
s = s.replace("    wire harddis_b = beamcon0[14];   // ignore the hard fetch limits",
              "    wire harddis_b = beamcon0[13];   // ignore the hard fetch limits")
'

mutate "the hardware limits are never applied" agnus8367/agnus_bpldma.sv '
s = s.replace("""    assign display_window = v_in & ddf_in & (hard_in | hard_disable)
                          & (bpu != 4\x27d0);""",
"""    assign display_window = v_in & ddf_in & (bpu != 4\x27d0);""")
'

# ---- LPENDIS ------------------------------------------------------------

mutate "LPENDIS does nothing" agnus8367/agnus_beam.sv '
s = s.replace("    wire lpendis = (ECS != 0) & beamcon0[13];",
              "    wire lpendis = 1\x27b0;")
'

mutate "LPENDIS is the wrong bit of BEAMCON0" agnus8367/agnus_beam.sv '
s = s.replace("    wire lpendis = (ECS != 0) & beamcon0[13];",
              "    wire lpendis = (ECS != 0) & beamcon0[12];")
'

mutate "LPENDIS is inverted, so the pen only works when disabled" agnus8367/agnus_beam.sv '
s = s.replace("    wire lpendis = (ECS != 0) & beamcon0[13];",
              "    wire lpendis = (ECS != 0) & ~beamcon0[13];")
'

mut_summary
