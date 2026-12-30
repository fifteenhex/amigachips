#!/usr/bin/env bash
# mutants-paula-uart.sh - Paula's serial port.
#
# The interesting ones are about the stop bit (software's job, via the
# shift-until-empty rule) and the receiver's sampling point, which was
# wrong in the first version of this module and produced every byte
# shifted up by one.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=paula_uart
MUT_TB=tb/tb_paula_uart.cpp
MUT_SRC="paula8364/paula_uart.sv"
MUT_INC="common paula8364"
trap mut_cleanup EXIT
mut_init

mutate "RX samples half a bit in, catching the start bit" paula8364/paula_uart.sv '
s = s.replace("                        rx_cnt  <= rx_first;",
              "                        rx_cnt  <= {1\x27b0, bitper[15:1]};")
'

mutate "RX samples at the bit boundary" paula8364/paula_uart.sv '
s = s.replace("    wire [15:0] rx_first = (rx_first_full > 16\x27d3) ? rx_first_full - 16\x27d2",
              "    wire [15:0] rx_first = (rx_first_full > 16\x27d3) ? bitper")
'

mutate "RX shifts MSB first" paula8364/paula_uart.sv '
s = s.replace("                        rx_shift <= {rxds, rx_shift[8:1]};",
              "                        rx_shift <= {rx_shift[7:0], rxds};")
'

mutate "RX word not re-aligned in 8-bit mode" paula8364/paula_uart.sv '
s = s.replace("wire [8:0] rx_aligned = longmode ? rx_data : {1\x27b0, rx_data[8:1]};",
              "wire [8:0] rx_aligned = rx_data;")
'

mutate "LONG mode ignored: always 8 bits" paula8364/paula_uart.sv '
s = s.replace("wire [3:0] rx_want = longmode ? 4\x27d9 : 4\x27d8;",
              "wire [3:0] rx_want = 4\x27d8;")
'

mutate "bit period off by one" paula8364/paula_uart.sv '
s = s.replace("wire [15:0]  bitper   = {1\x27b0, serper[14:0]} + 16\x27d1;",
              "wire [15:0]  bitper   = {1\x27b0, serper[14:0]} + 16\x27d2;")
'

mutate "TX counts 8 bits instead of shifting until empty" paula8364/paula_uart.sv '
s = s.replace("                    end else if (tx_shift[15:1] == 15\x27d0) begin",
              "                    end else if (tx_shift[15:9] == 7\x27d0) begin")
'

mutate "TX sends no start bit" paula8364/paula_uart.sv '
s = s.replace("                        tx_start_bit <= 1\x27b1;",
              "                        tx_start_bit <= 1\x27b0;")
'

mutate "TX shifts MSB first" paula8364/paula_uart.sv '
s = s.replace("                        tx_shift <= {1\x27b0, tx_shift[15:1]};",
              "                        tx_shift <= {tx_shift[14:0], 1\x27b0};")
'

mutate "TXD idles low" paula8364/paula_uart.sv '
s = s.replace("""        else if (!tx_busy)
            txd = 1\x27b1;""",
"""        else if (!tx_busy)
            txd = 1\x27b0;""")
'

mutate "UARTBRK ignored" paula8364/paula_uart.sv '
s = s.replace("""        if (uartbrk)
            txd = 1\x27b0;""",
"""        if (1\x27b0)
            txd = 1\x27b0;""")
'

mutate "no TBE interrupt" paula8364/paula_uart.sv '
s = s.replace("                        txint        <= 1\x27b1;   // TBE: send me another",
              "                        txint        <= 1\x27b0;")
'

mutate "no RBF interrupt" paula8364/paula_uart.sv '
s = s.replace("                        rxint    <= 1\x27b1;", "                        rxint    <= 1\x27b0;")
'

mutate "TSRE never clears" paula8364/paula_uart.sv '
s = s.replace("                        tsre         <= 1\x27b0;", "                        tsre         <= 1\x27b1;")
'

# NOT MUTATED, and not a gap. "OVRUN sets even when RBF is clear" is
# unobservable by construction: OVRUN is cleared whenever RBF is clear,
# and "software has read it" / "software has not read it" are exact
# complements, so the clear always wins. The module used to guard the
# set as well, in the same always_ff, where the later assignment
# silently dominated -- dead logic that no test could ever reach. It is
# now one decision with the clear first, so there is nothing left to
# mutate. The behaviour itself IS covered: a word received with RBF
# clear must not set OVRUN, and one received with RBF set must.

mutate "OVRUN never clears" paula8364/paula_uart.sv '
s = s.replace("""        else if (!rbf_mirror)
            ovrun <= 1\x27b0;""",
"""        else if (1\x27b0)
            ovrun <= 1\x27b0;""")
'

mutate "SERDATR status bits in the wrong order" paula8364/paula_uart.sv '
s = s.replace("            dout = {ovrun, rbf_mirror, tbe, tsre, rxds, 2\x27b00, rx_aligned};",
              "            dout = {ovrun, rbf_mirror, tsre, tbe, rxds, 2\x27b00, rx_aligned};")
'

mutate "SERDATR does not report RXD" paula8364/paula_uart.sv '
s = s.replace("            dout = {ovrun, rbf_mirror, tbe, tsre, rxds, 2\x27b00, rx_aligned};",
              "            dout = {ovrun, rbf_mirror, tbe, tsre, 1\x27b0, 2\x27b00, rx_aligned};")
'

mutate "SERPER and SERDAT are the same register" paula8364/paula_uart.sv '
s = s.replace("            if (wr_per) serper <= din;", "            if (wr_dat) serper <= din;")
'

mutate "a SERDAT write leaves TBE set" paula8364/paula_uart.sv '
s = s.replace("            if (wr_dat) tbe <= 1\x27b0;", "")
'

mutate "TSRE waits a bit time on the empty shifter" paula8364/paula_uart.sv '
s = s.replace("end else if (tx_shift[15:1] == 15\x27d0) begin",
              "end else if (tx_shift == 16\x27d0) begin")
'

mut_summary
