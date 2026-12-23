#!/usr/bin/env bash
# mutants-zvirtio.sh - see tb/mutate-lib.sh for why this exists.
#
# The virtio Zorro III card and the AutoConfig block it shares with the
# other cards: the nybbles uninverted or er_Type inverted, the low nybble
# at the Zorro II offset, a board that answers out of its turn or after
# shut up, the base from the wrong write or the wrong bits, /CFGOUT only
# on one of its two causes, the body decoded too wide, the transports'
# lanes reversed, an unfitted transport passed through, the ID registers
# wrong, the interrupt on the wrong line or live before configuration.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=zvirtio
MUT_TB=tb/tb_zvirtio.cpp
MUT_SRC="zorro/zorro_autoconfig.sv zvirtio/zvirtio.sv"
MUT_INC="zorro zvirtio"
trap mut_cleanup EXIT
mut_init
A=zorro/zorro_autoconfig.sv
V=zvirtio/zvirtio.sv

mutate "autoconfig bytes not complemented" $A '
s = s.replace("cfg_byte = (r == 6\x27h00 && !(!ZORRO3 && a[8])) ? v : ~v;", "cfg_byte = v;")
'
mutate "er_Type complemented like the rest" $A '
s = s.replace("cfg_byte = (r == 6\x27h00 && !(!ZORRO3 && a[8])) ? v : ~v;", "cfg_byte = ~v;")
'
mutate "the low nybble at R + 2 (Zorro II) on a Zorro III board" $A '
s = s.replace("lo = ZORRO3 ? a[8] : a[1];", "lo = a[1];")
'
mutate "the nybble in bits 3:0" $A '
s = s.replace("v  = lo ? {b[3:0], 4\x27h0} : {b[7:4], 4\x27h0};", "v  = lo ? {4\x27h0, b[3:0]} : {4\x27h0, b[7:4]};")
'
mutate "manufacturer and product swapped in the table" $A '
s = s.replace("6\x27h01: er_byte = ER_PRODUCT;", "6\x27h01: er_byte = ER_MANUF[7:0];")
'
mutate "answers without /CFGIN" $A '
s = s.replace("assign cfg_hit = z_req && in_space && cfgin && !configured && !shutup;", "assign cfg_hit = z_req && in_space && !configured && !shutup;")
'
mutate "answers the configuration space when configured" $A '
s = s.replace("assign cfg_hit = z_req && in_space && cfgin && !configured && !shutup;", "assign cfg_hit = z_req && in_space && cfgin && !shutup;")
'
mutate "answers the configuration space after shut up" $A '
s = s.replace("assign cfg_hit = z_req && in_space && cfgin && !configured && !shutup;", "assign cfg_hit = z_req && in_space && cfgin && !configured;")
'
mutate "the configuration space decoded at 00E8xxxx on a Zorro III board" $A '
s = s.replace("wire in_space = ZORRO3 ? (z_addr[31:16] == 16\x27hFF00)", "wire in_space = 1\x27b0 ? (z_addr[31:16] == 16\x27hFF00)")
'
mutate "48h configures on a Zorro III board" $A '
s = s.replace("if (!z_addr[8] && ra == 8\x27h48) lat_hi <= wbyte(o);", "if (!z_addr[8] && ra == 8\x27h48) begin lat_hi <= wbyte(o); configured <= 1\x27b1; end")
'
mutate "a word at 44h takes 48h latch for A23-A16" $A '
s = s.replace("base <= {wbyte(2\x27d0), wbyte(2\x27d1)};", "base <= {wbyte(2\x27d0), lat_hi};")
'
mutate "a byte at 44h ignores 48h latch" $A '
s = s.replace("base <= {wbyte(o), lat_hi};", "base <= {wbyte(o), 8\x27h00};")
'
mutate "4Ch does not shut up" $A '
s = s.replace("if (!z_addr[8] && ra == 8\x27h4C) shutup <= 1\x27b1;", "")
'
mutate "/CFGOUT only when configured" $A '
s = s.replace("assign cfgout = configured | shutup;", "assign cfgout = configured;")
'
mutate "/CFGOUT only when shut up" $A '
s = s.replace("assign cfgout = configured | shutup;", "assign cfgout = shutup;")
'
mutate "the body decoded on A31-A20 only" $V '
s = s.replace("z_addr[31:16] == base;", "z_addr[31:20] == base[15:4];")
'
mutate "the body answers when not configured" $V '
s = s.replace("wire hit_body = z_req && configured && !shutup && z_addr[31:16] == base;", "wire hit_body = z_req && !shutup && z_addr[31:16] == base;")
'
mutate "the transports byte-reversed" $V '
s = s.replace("t_be    <= z_be;", "t_be    <= {z_be[0], z_be[1], z_be[2], z_be[3]};")
s = s.replace("t_wdata <= z_wdata;", "t_wdata <= {z_wdata[7:0], z_wdata[15:8], z_wdata[23:16], z_wdata[31:24]};")
s = s.replace("rd    <= t_rdata;", "rd    <= {t_rdata[7:0], t_rdata[15:8], t_rdata[23:16], t_rdata[31:24]};")
'
mutate "the transport address off by a long" $V '
s = s.replace("t_addr  <= {off[11:2], 2\x27b00};", "t_addr  <= {off[11:3], 3\x27b000};")
'
mutate "an unfitted transport passed through" $V '
s = s.replace("if (off[11:9] < 3\x27(N_DEV) || N_DEV >= 8) begin", "if (1\x27b1) begin")
'
mutate "the ID register reads ZVI0" $V '
s = s.replace("localparam logic [31:0] ID = 32\x27h5A56_494F;", "localparam logic [31:0] ID = 32\x27h5A56_4930;")
'
mutate "the transport count off by one" $V '
s = s.replace("2\x27d1: rd <= 32\x27(N_DEV);", "2\x27d1: rd <= 32\x27(N_DEV - 1);")
'
mutate "+1008h does not show the interrupt" $V '
s = s.replace("2\x27d2: rd <= {31\x27d0, irq};", "2\x27d2: rd <= 32\x27h0;")
'
mutate "the interrupt on /INT6" $V '
s = s.replace("assign int2_pull = live && !INT6;", "assign int2_pull = live && INT6;")
s = s.replace("assign int6_pull = live && INT6;", "assign int6_pull = live && !INT6;")
'
mutate "the interrupt live before configuration" $V '
s = s.replace("wire live = configured && !shutup && irq;", "wire live = !shutup && irq;")
'
mutate "the interrupt live after shut up" $V '
s = s.replace("wire live = configured && !shutup && irq;", "wire live = (configured || shutup) && irq;")
'
mutate "a write to the board not given to the transports" $V '
s = s.replace("t_we    <= z_we;", "t_we    <= 1\x27b0;")
'

mut_summary
