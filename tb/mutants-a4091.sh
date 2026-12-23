#!/usr/bin/env bash
# mutants-a4091.sh - see tb/mutate-lib.sh for why this exists.
#
# The A4091: its configuration space read out of the ROM, the ROM's
# stride and lane, the decode of the chip, the switches and the quick
# interrupt byte, the chip's lanes and byte order, its interrupt, its
# clocks, and its master cycles (lanes, data, bus errors, MSELF). The
# 53C710 and the SCSI target are retrochips' and have their own suites;
# their sources are reached through a link to the submodule in the work
# directory, since mutate-lib copies rtl/ alone.
# SPDX-License-Identifier: GPL-2.0-or-later
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=a4091_cable
MUT_TB=tb/tb_a4091.cpp
MUT_SRC="zorro/zorro_autoconfig.sv ../retrochips/rtl/common/rc_sync.sv ../retrochips/rtl/ncr53c710/ncr53c710.sv ../retrochips/rtl/scsi/scsi_target.sv a4091/a4091.sv a4091/a4091_cable.sv"
MUT_INC="zorro a4091 ../retrochips/rtl/ncr53c710 ../retrochips/rtl/common ../retrochips/rtl/scsi"
MUT_GFLAGS="-GSTO_TICKS=4000"
trap mut_cleanup EXIT
mut_init
ln -s "$PWD/retrochips" "$MUT_WORK/retrochips"
C=a4091/a4091.sv

mutate "the configuration space not the ROM's low nybbles (A8 ignored)" $C '
s = s.replace("rom_addr <= {9\x27d0, z_addr[8:2]};", "rom_addr <= {10\x27d0, z_addr[7:2]};")
'
mutate "the configuration space read at the stride of two" $C '
s = s.replace("rom_addr <= {9\x27d0, z_addr[8:2]};", "rom_addr <= {9\x27d0, z_addr[7:1]};")
'
mutate "the ROM window at the stride of two" $C '
s = s.replace("rom_addr <= off[17:2];", "rom_addr <= {off[16:2], 1\x27b0};")
'
mutate "the ROM a byte on D31-D24, not nybbles" $C '
s = s.replace("rd <= {rom_rdata[7:4], 12\x27hFFF, rom_rdata[3:0], 12\x27hFFF};", "rd <= {rom_rdata, 24\x27hFF_FFFF};")
'
mutate "the low nybble on D11-D8" $C '
s = s.replace("rd <= {rom_rdata[7:4], 12\x27hFFF, rom_rdata[3:0], 12\x27hFFF};", "rd <= {rom_rdata[7:4], 16\x27hFFFF, rom_rdata[3:0], 8\x27hFF};")
'
mutate "the ROM byte a clock early (no wait)" $C '
s = s.replace("if (rom_wait != 2\x27d0) rom_wait <= rom_wait - 2\x27d1;\n                else begin", "begin")
'
mutate "the board decoded on A31-A25 only" $C '
s = s.replace("wire        hit_body = z_req && configured && !shutup && z_addr[31:24] == base;", "wire        hit_body = z_req && configured && !shutup && z_addr[31:25] == base[7:1];")
'
mutate "the chip at +840000h" $C '
s = s.replace("wire        w_ncr    = off[23] && off[22:18] == 5\x27b00000;", "wire        w_ncr    = off[23] && off[22:18] == 5\x27b00001;")
'
mutate "the switches and the quick interrupt byte swapped" $C '
s = s.replace("wire        w_qint   = off[23] && off[22:18] == 5\x27b00010;", "wire        w_qint   = off[23] && off[22:18] == 5\x27b00011;")
s = s.replace("wire        w_sw     = off[23] && off[22:18] == 5\x27b00011;", "wire        w_sw     = off[23] && off[22:18] == 5\x27b00010;")
'
mutate "the switches on D31-D24" $C '
s = s.replace("rd <= {24\x27hFF_FFFF, switches};", "rd <= {switches, 24\x27hFF_FFFF};")
'
mutate "the quick interrupt byte not stored" $C '
s = s.replace("if (z_we && z_be[0]) qint <= z_wdata[7:0];", "")
'
mutate "+900000h decoded" $C '
s = s.replace("z_slave <= w_rom || w_ncr || w_qint || w_sw;", "z_slave <= 1\x27b1;")
'
mutate "the chip little-endian" $C '
s = s.replace(".big_lit(1\x27b1),", ".big_lit(1\x27b0),")
'
mutate "the chip on the wrong longword (A2 ignored)" $C '
s = s.replace(".a(z_addr[5:2]),", ".a({z_addr[5:3], 1\x27b0}),")
'
mutate "no SCLK" $C '
s = s.replace(".sclk_en(sclk_en),", ".sclk_en(1\x27b0),")
'
mutate "IRQ/ not on /INT2" $C '
s = s.replace("assign int2_pull = irq;", "assign int2_pull = 1\x27b0;")
'
mutate "master lanes reversed" $C '
s = s.replace("if (k >= 32\x27(ad) && k < 32\x27(ad) + 32\x27(n)) m[3 - k] = 1\x27b1;", "if (k >= 32\x27(ad) && k < 32\x27(ad) + 32\x27(n)) m[k] = 1\x27b1;")
'
mutate "master writes carry no data" $C '
s = s.replace("m_wdata <= mwdata;", "m_wdata <= 32\x27h0;")
'
mutate "master bus errors ignored" $C '
s = s.replace("q_err <= m_err;", "q_err <= 1\x27b0;")
'
mutate "no MSELF: the chip own window goes out on the bus" $C '
s = s.replace("wire self_hit = configured && maddr[31:24] == base && maddr[23:18] == 6\x27b100000;", "wire self_hit = 1\x27b0;")
'
mutate "MSELF for the whole board" $C '
s = s.replace("wire self_hit = configured && maddr[31:24] == base && maddr[23:18] == 6\x27b100000;", "wire self_hit = configured && maddr[31:24] == base;")
'
mutate "a misaligned longword in one bus cycle" $C '
s = s.replace("wire         split = nbytes(msiz) == 3\x27d4 && maddr[1:0] != 2\x27d0;", "wire         split = 1\x27b0;")
s = s.replace("ms    <= (m_err || q_ad == 2\x27d0 || nbytes(msiz) != 3\x27d4) ? M_DONE : M_BUS2;", "ms    <= M_DONE;")
s = s.replace("if (!m_err && q_ad != 2\x27d0 && nbytes(msiz) == 3\x27d4) begin", "if (1\x27b0) begin")
'
mutate "the second half of a misaligned longword from the same longword" $C '
s = s.replace("m_addr  <= m_addr + 32\x27d4;", "m_addr  <= m_addr;")
'
mutate "a master read data not passed back" $C '
s = s.replace("q_rd  <= m_rdata;", "q_rd  <= 32\x27h0;")
'

mut_summary
