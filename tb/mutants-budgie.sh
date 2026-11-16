#!/usr/bin/env bash
# mutants-budgie.sh - the A1200's bus controller.
#
# The ones that matter are the /DBR mutations: holding every cycle off
# makes a machine with fast RAM no faster than one without, and holding
# none off puts the custom chips' addresses on a bus Alice is using.
# Neither stops the machine booting.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=budgie
MUT_TB=tb/tb_budgie.cpp
MUT_SRC="budgie/budgie.sv"
MUT_INC="budgie"
trap mut_cleanup EXIT
mut_init

# ---- /DBR ----------------------------------------------------------------

mutate "nothing waits for Alice" budgie/budgie.sv '
s = s.replace("    wire held = cycle & on_chip_bus & ~dbr_n;", "    wire held = 1\x27b0;")
'

mutate "everything waits for Alice, fast RAM included" budgie/budgie.sv '
s = s.replace("    wire held = cycle & on_chip_bus & ~dbr_n;",
              "    wire held = cycle & ~dbr_n;")
'

mutate "/DBR is read the wrong way round" budgie/budgie.sv '
s = s.replace("    wire held = cycle & on_chip_bus & ~dbr_n;",
              "    wire held = cycle & on_chip_bus & dbr_n;")
'

mutate "the CIAs are not on the chip bus" budgie/budgie.sv '
s = s.replace("    wire on_chip_bus = page_chip | page_rga | page_cia;",
              "    wire on_chip_bus = page_chip | page_rga;")
'

mutate "the custom chips are not on the chip bus" budgie/budgie.sv '
s = s.replace("    wire on_chip_bus = page_chip | page_rga | page_cia;",
              "    wire on_chip_bus = page_chip | page_cia;")
'

mutate "a held cycle is acknowledged anyway" budgie/budgie.sv '
s = s.replace("        if (!cycle || held)      dsack_n = SZ_NONE;",
              "        if (!cycle)              dsack_n = SZ_NONE;")
'

mutate "a held cycle still asserts its select" budgie/budgie.sv '
s = s.replace("    wire go = cycle & ~held;", "    wire go = cycle;")
'

mutate "nothing is told it is waiting" budgie/budgie.sv '
s = s.replace("    assign waiting = held;", "    assign waiting = 1\x27b0;")
'

# ---- the decode ----------------------------------------------------------

mutate "chip RAM is one page too big" budgie/budgie.sv '
s = s.replace("    wire page_chip   = in_24bit & (a23_16 <= 8\x27h1F);",
              "    wire page_chip   = in_24bit & (a23_16 <= 8\x27h20);")
'

mutate "PCMCIA memory space starts too low" budgie/budgie.sv '
s = s.replace("(a23_16 >= 8\x27h60) & (a23_16 <= 8\x27h9F)",
              "(a23_16 >= 8\x27h20) & (a23_16 <= 8\x27h9F)")
'

mutate "PCMCIA memory and I/O space overlap" budgie/budgie.sv '
s = s.replace("(a23_16 >= 8\x27h60) & (a23_16 <= 8\x27h9F)",
              "(a23_16 >= 8\x27h60) & (a23_16 <= 8\x27hA7)")
'

mutate "the clock port and Gayle swap" budgie/budgie.sv '
s = s.replace("""    wire page_clock  = in_24bit & (a23_16 == 8\x27hD8);
    wire page_gayle  = in_24bit & (a23_16 == 8\x27hDA);""",
"""    wire page_clock  = in_24bit & (a23_16 == 8\x27hDA);
    wire page_gayle  = in_24bit & (a23_16 == 8\x27hD8);""")
'

mutate "Gayle\x27s ID register answers across the whole page" budgie/budgie.sv '
s = s.replace("    wire page_gid    = in_24bit & (a23_16 == 8\x27hDE) & (a[15:12] == 4\x27h1);",
              "    wire page_gid    = in_24bit & (a23_16 == 8\x27hDE);")
'

mutate "the custom chips are decoded one page low" budgie/budgie.sv '
s = s.replace("    wire page_rga    = in_24bit & (a23_16 == 8\x27hDF);",
              "    wire page_rga    = in_24bit & (a23_16 == 8\x27hDE);")
'

mutate "the ROM reaches down over the autoconfig space" budgie/budgie.sv '
s = s.replace("    wire page_rom    = in_24bit & (a23_16 >= 8\x27hF8);",
              "    wire page_rom    = in_24bit & (a23_16 >= 8\x27hE8);")
'

mutate "the trapdoor window has no upper bound" budgie/budgie.sv '
s = s.replace("    wire page_fast = (a31_24 >= FAST_RAM_BASE) & (a31_24 <= FAST_RAM_TOP);",
              "    wire page_fast = (a31_24 >= FAST_RAM_BASE);")
'

mutate "the 24-bit map repeats in every bank" budgie/budgie.sv '
s = s.replace("    wire in_24bit = (a31_24 == 8\x27h00);", "    wire in_24bit = 1\x27b1;")
'

mutate "the two CIAs are told apart by the wrong lines" budgie/budgie.sv '
s = s.replace("""    assign ciaa_n = ~(go & page_cia & ~a[12]);
    assign ciab_n = ~(go & page_cia & ~a[13]);""",
"""    assign ciaa_n = ~(go & page_cia & ~a[13]);
    assign ciab_n = ~(go & page_cia & ~a[12]);""")
'

# ---- the overlay and the port sizes --------------------------------------

mutate "the overlay does not take chip RAM away" budgie/budgie.sv '
s = s.replace("    assign chipram_n    = ~(go & page_chip & ~overlay);",
              "    assign chipram_n    = ~(go & page_chip);")
'

mutate "there is no overlay" budgie/budgie.sv '
s = s.replace("    wire overlay = ovl & in_24bit & (a23_16 <= 8\x27h07);",
              "    wire overlay = 1\x27b0;")
'

mutate "the ROM is built as a 16-bit one" budgie/budgie.sv '
s = s.replace("    parameter int ROM_32BIT = 1", "    parameter int ROM_32BIT = 0")
'

mutate "PCMCIA I/O space is answered as 16 bits" budgie/budgie.sv '
s = s.replace("    wire answers_8  = page_cia | page_clock | page_pcm_io | page_gid;",
              "    wire answers_8  = page_cia | page_clock | page_gid;")
'

mutate "Gayle\x27s IDE window is answered as 32 bits" budgie/budgie.sv '
s = s.replace("""    wire answers_16 = (page_chip & ~overlay) | page_rga | page_gayle
                    | page_pcm_m""",
"""    wire answers_16 = (page_chip & ~overlay) | page_rga
                    | page_pcm_m""")
'

mutate "the 8-bit and 16-bit encodings swap" budgie/budgie.sv '
s = s.replace("""    localparam logic [1:0] SZ_8    = 2\x27b10;   // {DSACK1, DSACK0}
    localparam logic [1:0] SZ_16   = 2\x27b01;""",
"""    localparam logic [1:0] SZ_8    = 2\x27b01;   // {DSACK1, DSACK0}
    localparam logic [1:0] SZ_16   = 2\x27b10;""")
'

mutate "Budgie answers for a trapdoor card" budgie/budgie.sv '
s = s.replace("    wire answers_32 = (ROM_32BIT != 0)\n                    & (page_rom | page_extrom | overlay);",
              "    wire answers_32 = ((ROM_32BIT != 0)\n                    & (page_rom | page_extrom | overlay)) | page_fast;")
'

mutate "the decode runs during DMA" budgie/budgie.sv '
s = s.replace("    wire cycle = ~as_n & bgack_n;", "    wire cycle = ~as_n;")
'

mutate "there is no address strobe test" budgie/budgie.sv '
s = s.replace("    wire cycle = ~as_n & bgack_n;", "    wire cycle = bgack_n;")
'

mut_summary
