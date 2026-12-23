#!/usr/bin/env bash
# mutants-a2065.sh - see tb/mutate-lib.sh for why this exists.
#
# The A2065: the board's AutoConfig (the Zorro II half of the shared
# block), its decode, the RAM's byte order on both of its ports, the
# LANCE's registers and interrupt, and the SIA's part of the wire (the
# echo, the heartbeat, the preamble and sync, the bit order). The LANCE
# itself is retrochips' and has its own suite; its sources are reached
# through a link to the submodule in the work directory, since
# mutate-lib copies rtl/ alone.
# SPDX-License-Identifier: GPL-2.0-or-later
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=a2065
MUT_TB=tb/tb_a2065.cpp
MUT_SRC="zorro/zorro_autoconfig.sv ../retrochips/rtl/am7990/am7990_tx.sv ../retrochips/rtl/am7990/am7990_rx.sv ../retrochips/rtl/am7990/am7990.sv a2065/a2065_sia.sv a2065/a2065.sv"
MUT_INC="zorro a2065 ../retrochips/rtl/am7990"
MUT_GFLAGS="-GSERIAL=1193046"
trap mut_cleanup EXIT
mut_init
ln -s "$PWD/retrochips" "$MUT_WORK/retrochips"
A=zorro/zorro_autoconfig.sv
C=a2065/a2065.sv
S=a2065/a2065_sia.sv

mutate "the Zorro III configuration layout on a Zorro II board" $C '
s = s.replace(".ZORRO3(1\x27b0),", ".ZORRO3(1\x27b1),")
'
mutate "Zorro II: the low nybble at R + 100h" $A '
s = s.replace("lo = ZORRO3 ? a[8] : a[1];", "lo = a[8];")
'
mutate "Zorro II: 48h does not configure" $A '
s = s.replace("""                        if (ra == 8\x27h48) begin
                            base <= {8\x27h00, wbyte(o)};
                            configured <= 1\x27b1;
                        end""", "")
'
mutate "Zorro II: 4Ah configures" $A '
s = s.replace("if (ra == 8\x27h48) begin\n                            base <= {8\x27h00, wbyte(o)};", "if (ra == 8\x27h48 || ra == 8\x27h4A) begin\n                            base <= {8\x27h00, wbyte(o)};")
'
mutate "er_Type a Zorro III board" $C '
s = s.replace(".ER_TYPE(8\x27hC1),", ".ER_TYPE(8\x27h81),")
'
mutate "product 5Ah" $C '
s = s.replace(".ER_PRODUCT(8\x27h70),", ".ER_PRODUCT(8\x27h5A),")
'
mutate "manufacturer 0201h" $C '
s = s.replace(".ER_MANUF(16\x27h0202),", ".ER_MANUF(16\x27h0201),")
'
mutate "the serial number not the address" $C '
s = s.replace(".ER_SERIAL(SERIAL)", ".ER_SERIAL(32\x27h0)")
'
mutate "the body decoded on A23-A20 only" $C '
s = s.replace("z_addr[23:16] == base;", "z_addr[23:20] == base[7:4];")
'
mutate "+0000h answers as the LANCE" $C '
s = s.replace("end else if (off[14]) begin\n                        z_slave <= 1\x27b1;", "end else begin\n                        z_slave <= 1\x27b1;")
'
mutate "RDP and RAP swapped" $C '
s = s.replace("reg_adr  = odd;", "reg_adr  = !odd;")
'
mutate "the CPU sees the RAM byte-swapped" $C '
s = s.replace("rd <= {ram_hi[widx], ram_lo[widx], ram_hi[widx], ram_lo[widx]};", "rd <= {ram_lo[widx], ram_hi[widx], ram_lo[widx], ram_hi[widx]};")
s = s.replace("if (wbe[1]) ram_hi[widx] <= wd[15:8];\n                            if (wbe[0]) ram_lo[widx] <= wd[7:0];", "if (wbe[1]) ram_lo[widx] <= wd[15:8];\n                            if (wbe[0]) ram_hi[widx] <= wd[7:0];")
'
mutate "a CPU byte write writes the word" $C '
s = s.replace("if (wbe[1]) ram_hi[widx] <= wd[15:8];\n                            if (wbe[0]) ram_lo[widx] <= wd[7:0];", "ram_hi[widx] <= wd[15:8];\n                            ram_lo[widx] <= wd[7:0];")
'
mutate "the RAM only 16K (A14 not decoded)" $C '
s = s.replace("wire [13:0] widx     = {off[14:2], odd};", "wire [13:0] widx     = {1\x27b0, off[13:2], odd};")
'
mutate "the LANCE sees the RAM byte-swapped" $C '
s = s.replace("mem_rdata <= {ram_hi[mem_addr[14:1]], ram_lo[mem_addr[14:1]]};", "mem_rdata <= {ram_lo[mem_addr[14:1]], ram_hi[mem_addr[14:1]]};")
'
mutate "the LANCE writes its lanes swapped" $C '
s = s.replace("if (mem_be[1]) ram_hi[mem_addr[14:1]] <= mem_wdata[15:8];", "if (mem_be[1]) ram_hi[mem_addr[14:1]] <= mem_wdata[7:0];")
s = s.replace("if (mem_be[0]) ram_lo[mem_addr[14:1]] <= mem_wdata[7:0];", "if (mem_be[0]) ram_lo[mem_addr[14:1]] <= mem_wdata[15:8];")
'
mutate "the LANCE word address off by one bit" $C '
s = s.replace("mem_rdata <= {ram_hi[mem_addr[14:1]], ram_lo[mem_addr[14:1]]};", "mem_rdata <= {ram_hi[mem_addr[15:2]], ram_lo[mem_addr[15:2]]};")
'
mutate "the LANCE answered before its data" $C '
s = s.replace("        end else if (l_pend) begin\n            mem_done <= 1\x27b1;", "        end else if (l_pend) begin\n            mem_done <= 1\x27b0;\n            mem_rdata <= 16\x27h0;")
'
mutate "/INT2 not wired" $C '
s = s.replace("assign int2_pull = intr_pull;", "assign int2_pull = 1\x27b0;")
'
mutate "the SIA does not hear its own transmission" $S '
s = s.replace("rena    <= 1\x27b1;        // the echo", "rena    <= 1\x27b0;        // the echo")
'
mutate "no heartbeat" $S '
s = s.replace("if (hb_wait == 4\x27d1) hb_on <= 4\x27(HB_LEN);", "")
'
mutate "62 bits skipped on the way out (the sync kept)" $S '
s = s.replace("t_skip <= 7\x27d64; t_bit <= 3\x27d0; t_sr <= 8\x27d0; tena_q <= 1\x27b0;", "t_skip <= 7\x27d62; t_bit <= 3\x27d0; t_sr <= 8\x27d0; tena_q <= 1\x27b0;")
s = s.replace("                t_skip  <= 7\x27d64;", "                t_skip  <= 7\x27d62;")
'
mutate "bytes out MSB first" $S '
s = s.replace("tx_byte  <= {tx, t_sr[7:1]};", "tx_byte  <= {t_sr[1], t_sr[2], t_sr[3], t_sr[4], t_sr[5], t_sr[6], t_sr[7], tx};")
'
mutate "no sync after the preamble on the way in" $S '
s = s.replace("rx      <= (r_pre >= 7\x27d62) ? 1\x27b1 : !r_pre[0];", "rx      <= !r_pre[0];")
'
mutate "bytes in MSB first" $S '
s = s.replace("rx      <= r_sr[r_bit];", "rx      <= r_sr[3\x27d7 - r_bit];")
'
mutate "the frame in ends a byte early" $S '
s = s.replace("                        if (rx_have) begin\n                            r_sr    <= rx_byte;", "                        if (rx_have && 1\x27b0) begin\n                            r_sr    <= rx_byte;")
'

mut_summary
