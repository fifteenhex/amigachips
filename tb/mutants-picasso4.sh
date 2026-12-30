#!/usr/bin/env bash
# mutants-picasso4.sh - see tb/mutate-lib.sh for why this exists.
#
# The defects a Zorro III card model grows: the autoconfig nybbles
# uninverted or er_Type inverted, the low nybble at the wrong offset, a
# board that answers before its turn or after it is shut up, the base
# taken from the wrong bits, the wrong lane rule in a window (the chip's
# byte lanes reversed, the configuration dword not reversed), a window
# at the wrong offset, the register bank selected by the wrong bank bit,
# the MMIO window without its bank bit, the flash byte address not
# halved, /INT2 not wired.
#
# The chip inside is retrochips' and has its own suite; the chip's
# sources are reached through a link to the submodule in the work
# directory, since mutate-lib copies rtl/ alone.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=picasso4
MUT_TB=tb/tb_picasso4.cpp
MUT_SRC="../retrochips/rtl/gd5446/gd5446_blt.sv ../retrochips/rtl/gd5446/gd5446_scan.sv ../retrochips/rtl/gd5446/gd5446.sv picasso4/picasso4.sv"
MUT_INC="picasso4 ../retrochips/rtl/gd5446"
MUT_GFLAGS="-GHAS_FLASH=1"
trap mut_cleanup EXIT
mut_init
ln -s "$PWD/retrochips" "$MUT_WORK/retrochips"
P=picasso4/picasso4.sv

mutate "autoconfig bytes not inverted" $P '
s = s.replace("cfg_read_byte = (reg_i == 6\x27h00) ? r : ~r;", "cfg_read_byte = r;")
'
mutate "er_Type inverted like the rest" $P '
s = s.replace("cfg_read_byte = (reg_i == 6\x27h00) ? r : ~r;", "cfg_read_byte = ~r;")
'
mutate "the low nybble at the high nybble offset" $P '
s = s.replace("r = a82[6] ? {b[3:0], 4\x27h0} : {b[7:4], 4\x27h0};", "r = {b[7:4], 4\x27h0};")
'
mutate "product ID 17h (the Zorro II register board)" $P '
s = s.replace("localparam logic [7:0]  ER_PRODUCT = 8\x27h18;", "localparam logic [7:0]  ER_PRODUCT = 8\x27h17;")
'
mutate "manufacturer 0878h" $P '
s = s.replace("localparam logic [15:0] ER_MANUF   = 16\x27h0877;", "localparam logic [15:0] ER_MANUF   = 16\x27h0878;")
'
mutate "the board answers the configuration space without /CFGIN" $P '
s = s.replace("assign hit_cfgspace = z_cfg && cfgin && !configured && !shutup;", "assign hit_cfgspace = z_cfg && !configured && !shutup;")
'
mutate "a shut-up board keeps answering the configuration space" $P '
s = s.replace("assign hit_cfgspace = z_cfg && cfgin && !configured && !shutup;", "assign hit_cfgspace = z_cfg && cfgin && !configured;")
'
mutate "4Ch does not shut the board up" $P '
s = s.replace("8\x27h4C: shutup <= 1\x27b1;", "8\x27h4C: ;")
'
mutate "the base taken from bits 30:24" $P '
s = s.replace("if (z_be[3] && z_be[2]) base_hi <= z_wdata[31:25];", "if (z_be[3] && z_be[2]) base_hi <= z_wdata[30:24];")
'
mutate "/CFGOUT only when configured" $P '
s = s.replace("assign cfgout = configured | shutup;", "assign cfgout = configured;")
'
mutate "the board answers below its base" $P '
s = s.replace("assign hit_body     = configured && !shutup && (z_addr[31:25] == base_hi);", "assign hit_body     = configured && !shutup && (z_addr[31:26] == base_hi[6:1]);")
'
mutate "the chip windows byte-reversed (lanes not preserved)" $P '
s = s.replace("h_be    <= k_swap ? brev(z_be) : z_be;", "h_be    <= z_be;")
s = s.replace("h_wdata <= k_swap ? bswap(z_wdata) : z_wdata;", "h_wdata <= z_wdata;")
s = s.replace("rd    <= k_swap ? bswap(h_rdata) : h_rdata;", "rd    <= h_rdata;")
'
mutate "the PCI configuration window byte-preserving like the rest" $P '
s = s.replace("kind = K_CHIP; k_space = 3\x27d3; k_addr = {19\x27d0, off[5:0]}; k_swap = 1\x27b0;", "kind = K_CHIP; k_space = 3\x27d3; k_addr = {19\x27d0, off[5:0]};")
'
mutate "the I/O window at 400000h" $P '
s = s.replace("if (off[21]) begin\n                        if (off[20:10] == 11\x27d0) begin", "if (!off[21]) begin\n                        if (off[20:10] == 11\x27d0) begin")
'
mutate "the frame buffer at 1000000h is aperture 1" $P '
s = s.replace("kind = K_CHIP; k_space = 3\x27d1; k_addr = {1\x27b0, off[23:0]};", "kind = K_CHIP; k_space = 3\x27d1; k_addr = {1\x27b0, off[23:0] ^ 24\x27h400000};")
'
mutate "the second frame buffer alias missing" $P '
s = s.replace("kind = K_CHIP; k_space = 3\x27d1; k_addr = {2\x27d0, off[22:0]};", "kind = K_NONE;")
'
mutate "registers selected by bank bit 0" $P '
s = s.replace("end else if (!bank[1]) begin\n                    kind = (off == 25\x27d0 && z_we) ? K_BANK : K_FLASH;", "end else if (!bank[0]) begin\n                    kind = (off == 25\x27d0 && z_we) ? K_BANK : K_FLASH;")
'
mutate "the MMIO window regardless of bank bit 2" $P '
s = s.replace("end else if (bank[2] && off[21:15] == 7\x27b1000000) begin", "end else if (off[21:15] == 7\x27b1000000) begin")
'
mutate "the MMIO window maps A8000h instead of B8000h" $P '
s = s.replace("kind = K_CHIP; k_space = 3\x27d4; k_addr = {8\x27d0, 2\x27b11, off[14:0]};", "kind = K_CHIP; k_space = 3\x27d4; k_addr = {8\x27d0, 2\x27b01, off[14:0]};")
'
mutate "flash byte address not halved" $P '
s = s.replace("fl_addr  <= {bank[7], 16\x27((off[16:0] + 17\x27(3 - lane)) >> 1)};", "fl_addr  <= {bank[7], 16\x27(off[16:0] + 17\x27(3 - lane))};")
'
mutate "flash bank bit ignored" $P '
s = s.replace("fl_addr  <= {bank[7], 16\x27((off[16:0] + 17\x27(3 - lane)) >> 1)};", "fl_addr  <= {1\x27b0, 16\x27((off[16:0] + 17\x27(3 - lane)) >> 1)};")
'
mutate "+408h does not show the interrupt" $P '
s = s.replace("20\x27h102: rd <= {intr_pull, 7\x27d0, 24\x27h0};", "20\x27h102: rd <= 32\x27h0;")
'
mutate "/INT2 not wired to the chip" $P '
s = s.replace("assign int2_pull = intr_pull;", "assign int2_pull = 1\x27b0;")
'
mutate "the I2C readback does not loop back" $P '
s = s.replace("i2c_rd = {i2c[1], 4\x27d0, i2c[0], i2c[1:0]};", "i2c_rd = {1\x27b1, 4\x27d0, 1\x27b1, i2c[1:0]};")
'

mutate "scan_hold not passed to the chip" $P '
s = s.replace(".scan_hold(scan_hold),", ".scan_hold(1\x27b0),")
'
mutate "pclk_stall not passed to the chip" $P '
s = s.replace(".pclk_en(!pclk_stall)", ".pclk_en(1\x27b1)")
'
mutate "the register mirror not wired (CR)" $P '
s = s.replace(".mir_cr(mir_cr),", ".mir_cr(),")
'

mutate "diag ROM claimed whatever diag_valid says" $P '
s = s.replace("assign diag = HAS_FLASH && diag_valid;", "assign diag = HAS_FLASH;")
'
mutate "er_Type diag bit not cleared with diag_valid" $P '
s = s.replace("6\x27h00: er_byte = ER_TYPE | (dv ? 8\x27h10 : 8\x27h00);", "6\x27h00: er_byte = ER_TYPE | 8\x27h10;")
'
mutate "the diag vector given while diag_valid is clear" $P '
s = s.replace("6\x27h0A: er_byte = dv ? ER_DIAG[15:8] : 8\x27h00;", "6\x27h0A: er_byte = ER_DIAG[15:8];")
'

mutate "the monitor switch ignores +404h" $P '
s = s.replace("assign mon_rtg   = !flifi[0] || !mir_crv[8*1 + 3];", "assign mon_rtg   = !mir_crv[8*1 + 3];")
'
mutate "the monitor switch ignores CR51[3]" $P '
s = s.replace("assign mon_rtg   = !flifi[0] || !mir_crv[8*1 + 3];", "assign mon_rtg   = !flifi[0];")
'
mutate "the monitor switch has the wrong polarity on +404h" $P '
s = s.replace("assign mon_rtg   = !flifi[0] || !mir_crv[8*1 + 3];", "assign mon_rtg   = flifi[0] || !mir_crv[8*1 + 3];")
'
mutate "the monitor switch reads CR50 for CR51" $P '
s = s.replace("assign mon_rtg   = !flifi[0] || !mir_crv[8*1 + 3];", "assign mon_rtg   = !flifi[0] || !mir_crv[3];")
'
mutate "the monitor switch ties mon_flifi to zero" $P '
s = s.replace("assign mon_flifi = flifi;", "assign mon_flifi = 8\x27h0;")
'
mutate "the monitor switch resets to 00h" $P '
s = s.replace("flifi <= 8\x27h01;", "flifi <= 8\x27h00;")
'
mutate "a write to +405h lands in the monitor switch" $P '
s = s.replace("if (off[21:2] == 20\x27h101 && z_be[3]) flifi <= z_wdata[31:24];", "if (off[21:2] == 20\x27h101 && (z_be[3] || z_be[2])) flifi <= z_be[3] ? z_wdata[31:24] : z_wdata[23:16];")
'
mutate "the CR5x mirror not wired" $P '
s = s.replace(".mir_crv(mir_crv),", ".mir_crv(),")
'

mut_summary
