#!/usr/bin/env bash
# mutants-akiko_decode.sh - the CD32's address decode.
#
# The boundary mutations are the point: each moves a select by one page,
# and only the 256-page sweep in the testbench can see them. The rest
# are the three things that are not address arithmetic -- the overlay,
# /DBR and /PUNT.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=akiko_decode
MUT_TB=tb/tb_akiko_decode.cpp
MUT_SRC="akiko/akiko_decode.sv"
MUT_INC="akiko"
trap mut_cleanup EXIT
mut_init

mutate "chip RAM is one page too big" akiko/akiko_decode.sv '
s = s.replace("wire page_chip = (a23_16 <= 8'"'"'h1F);", "wire page_chip = (a23_16 <= 8'"'"'h20);")
'

mutate "chip RAM is one page too small" akiko/akiko_decode.sv '
s = s.replace("wire page_chip = (a23_16 <= 8'"'"'h1F);", "wire page_chip = (a23_16 <= 8'"'"'h1E);")
'

mutate "chip RAM is 1 MB rather than 2" akiko/akiko_decode.sv '
s = s.replace("wire page_chip = (a23_16 <= 8'"'"'h1F);", "wire page_chip = (a23_16 <= 8'"'"'h0F);")
'

mutate "the registers are at the Gayle ID page" akiko/akiko_decode.sv '
s = s.replace("wire page_rga  = (a23_16 == 8'"'"'hDF);", "wire page_rga  = (a23_16 == 8'"'"'hDE);")
'

mutate "the registers are a whole bank" akiko/akiko_decode.sv '
s = s.replace("wire page_rga  = (a23_16 == 8'"'"'hDF);", "wire page_rga  = (a23_16 >= 8'"'"'hDE);")
'

mutate "the ROM is 1 MB rather than 512 KB" akiko/akiko_decode.sv '
s = s.replace("wire page_rom  = (a23_16 >= 8'"'"'hF8);", "wire page_rom  = (a23_16 >= 8'"'"'hF0);")
'

mutate "the ROM is one page short" akiko/akiko_decode.sv '
s = s.replace("wire page_rom  = (a23_16 >= 8'"'"'hF8);", "wire page_rom  = (a23_16 >= 8'"'"'hF9);")
'

mutate "the overlay is CLEARED by reset" akiko/akiko_decode.sv '
s = s.replace("        if (rst)                                      overlay_q <= 1'"'"'b1;",
              "        if (rst)                                      overlay_q <= 1'"'"'b0;")
'

mutate "the overlay window is the whole 1 MB" akiko/akiko_decode.sv '
s = s.replace("wire overlaid = overlay_q & (a23_16 <= 8'"'"'h07);",
              "wire overlaid = overlay_q & (a23_16 <= 8'"'"'h0F);")
'

mutate "the overlay does not displace chip RAM" akiko/akiko_decode.sv '
s = s.replace("    assign ramen_n = ~(go & page_chip & ~overlaid);",
              "    assign ramen_n = ~(go & page_chip);")
'

mutate "the overlay does not map the ROM low" akiko/akiko_decode.sv '
s = s.replace("    assign romen_n = ~(go & (page_rom | overlaid));",
              "    assign romen_n = ~(go & page_rom);")
'

mutate "the overlay is never cleared" akiko/akiko_decode.sv '
s = s.replace("        else if (sel && we && addr == OVL_OFFSET)     overlay_q <= din[OVL_BIT];", "")
'

mutate "/BLS is one bank out" akiko/akiko_decode.sv '
s = s.replace("    wire bank6 = (a[23:21] == 3'"'"'b110);", "    wire bank6 = (a[23:21] == 3'"'"'b101);")
'

mutate "/BLS is qualified by the cycle" akiko/akiko_decode.sv '
s = s.replace("    assign bls_n = ~bank6;", "    assign bls_n = ~(bank6 & go);")
'

mutate "/BLS is inverted" akiko/akiko_decode.sv '
s = s.replace("    assign bls_n = ~bank6;", "    assign bls_n = bank6;")
'

mutate "the ROM waits for Alice too" akiko/akiko_decode.sv '
s = s.replace("    wire on_chip_bus = page_chip | page_rga;",
              "    wire on_chip_bus = page_chip | page_rga | page_rom;")
'

mutate "chip RAM does not wait for Alice" akiko/akiko_decode.sv '
s = s.replace("    wire on_chip_bus = page_chip | page_rga;",
              "    wire on_chip_bus = page_rga;")
'

mutate "waiting withholds nothing" akiko/akiko_decode.sv '
s = s.replace("    wire go = cycle & ~held;", "    wire go = cycle;")
'

mutate "/DBR is read the wrong way round" akiko/akiko_decode.sv '
s = s.replace("    wire held        = cycle & on_chip_bus & ~dbr_n;",
              "    wire held        = cycle & on_chip_bus & dbr_n;")
'

mutate "/PUNT is ignored" akiko/akiko_decode.sv '
s = s.replace("    wire cycle = ~as_n & bg_n & punt_n;", "    wire cycle = ~as_n & bg_n;")
'

mutate "/PUNT only suppresses the memory selects" akiko/akiko_decode.sv '
s = s.replace("    wire cycle = ~as_n & bg_n & punt_n;", "    wire cycle = ~as_n & bg_n;")
s = s.replace("    assign ramen_n = ~(go & page_chip & ~overlaid);",
              "    assign ramen_n = ~(go & page_chip & ~overlaid & punt_n);")
s = s.replace("    assign romen_n = ~(go & (page_rom | overlaid));",
              "    assign romen_n = ~(go & (page_rom | overlaid) & punt_n);")
'

mutate "/PUNT is read the wrong way round" akiko/akiko_decode.sv '
s = s.replace("    wire cycle = ~as_n & bg_n & punt_n;", "    wire cycle = ~as_n & bg_n & ~punt_n;")
'

mutate "the bus grant is ignored" akiko/akiko_decode.sv '
s = s.replace("    wire cycle = ~as_n & bg_n & punt_n;", "    wire cycle = ~as_n & punt_n;")
'

mutate "/AS is ignored" akiko/akiko_decode.sv '
s = s.replace("    wire cycle = ~as_n & bg_n & punt_n;", "    wire cycle = bg_n & punt_n;")
'

mut_summary
