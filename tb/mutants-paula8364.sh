#!/usr/bin/env bash
# mutants-paula8364.sh - Paula's chip-level wiring.
#
# Each block is mutation-tested on its own. These are the mistakes that
# only exist once they are wired together: an interrupt routed to the
# wrong bit, ADKCON not reaching the UART, RBF not crossing back, and
# two blocks answering the same address.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=paula8364
MUT_TB=tb/tb_paula8364.cpp
MUT_SRC="paula8364/paula8364.sv paula8364/paula_int.sv \
         paula8364/paula_audio.sv paula8364/paula_audio_channel.sv \
         paula8364/paula_floppy.sv paula8364/paula_uart.sv \
         paula8364/paula_pots.sv"
MUT_INC="common paula8364"
trap mut_cleanup EXIT
mut_init

# ---- interrupt routing --------------------------------------------------

mutate "CIA-A and CIA-B interrupts swapped" paula8364/paula8364.sv '
s = s.replace(".int2(int2), .int3(int3), .int6(int6),",
              ".int2(int6), .int3(int3), .int6(int2),")
'

mutate "the blitter interrupt wired to VERTB" paula8364/paula8364.sv '
s = s.replace(".vbl(vbl), .tbe(txint), .rbf(rxint),",
              ".vbl(int3), .tbe(txint), .rbf(rxint),")
'

mutate "the UART interrupts swapped" paula8364/paula8364.sv '
s = s.replace(".vbl(vbl), .tbe(txint), .rbf(rxint),",
              ".vbl(vbl), .tbe(rxint), .rbf(txint),")
'

mutate "the disk block and sync interrupts swapped" paula8364/paula8364.sv '
s = s.replace(".dskblk(int_dskblk), .dsksyn(int_dsksyn), .aud(aud_int),",
              ".dskblk(int_dsksyn), .dsksyn(int_dskblk), .aud(aud_int),")
'

mutate "the audio interrupts never reach the controller" paula8364/paula8364.sv '
s = s.replace(".dskblk(int_dskblk), .dsksyn(int_dsksyn), .aud(aud_int),",
              ".dskblk(int_dskblk), .dsksyn(int_dsksyn), .aud(4\x27b0),")
'

# ---- the signals that cross between blocks --------------------------------

mutate "ADKCON does not reach the UART" paula8364/paula8364.sv '
s = s.replace(".uartbrk(adkcon[11]), .rbf_mirror(rbf_mirror),",
              ".uartbrk(1\x27b0), .rbf_mirror(rbf_mirror),")
'

mutate "UARTBRK taken from the wrong ADKCON bit" paula8364/paula8364.sv '
s = s.replace(".uartbrk(adkcon[11]), .rbf_mirror(rbf_mirror),",
              ".uartbrk(adkcon[10]), .rbf_mirror(rbf_mirror),")
'

mutate "RBF does not cross back to SERDATR" paula8364/paula8364.sv '
s = s.replace(".uartbrk(adkcon[11]), .rbf_mirror(rbf_mirror),",
              ".uartbrk(adkcon[11]), .rbf_mirror(1\x27b0),")
'

mutate "the audio channels never see their pending bits" paula8364/paula8364.sv '
s = s.replace(".dmaena(aud_dmaena), .int_pending(aud_pending), .strhor(strhor),",
              ".dmaena(aud_dmaena), .int_pending(4\x27b0), .strhor(strhor),")
'

# ---- the read bus -----------------------------------------------------------

mutate "a block is left out of the read bus" paula8364/paula8364.sv '
s = s.replace("    assign dout = dout_int | dout_audio | dout_floppy | dout_uart | dout_pots;",
              "    assign dout = dout_audio | dout_floppy | dout_uart | dout_pots;")
'

mutate "the pots are left out of the read bus" paula8364/paula8364.sv '
s = s.replace("    assign dout = dout_int | dout_audio | dout_floppy | dout_uart | dout_pots;",
              "    assign dout = dout_int | dout_audio | dout_floppy | dout_uart;")
'

# Two blocks answering the same address: make the interrupt controller
# answer ADKCONR as well. The read bus ORs, so the address returns the
# OR of two registers.
mutate "two blocks answer the same address" paula8364/paula_int.sv '
s = s.replace("""        else if (sel_intreqr)
            dout = {1\x27b0, intreq};""",
"""        else if (sel_intreqr || addr == 8\x27h08)
            dout = {1\x27b0, intreq};""")
'

# ---- the register bus reaching the blocks -------------------------------------

mutate "the write strobe does not reach the pots" paula8364/paula8364.sv '
s = s.replace("""        .addr(addr), .we(we), .din(din), .dout(dout_pots),
        .hsync_tick(hsync_tick),""",
"""        .addr(addr), .we(1\x27b0), .din(din), .dout(dout_pots),
        .hsync_tick(hsync_tick),""")
'

mutate "the scanline tick does not reach the pots" paula8364/paula8364.sv '
s = s.replace("        .hsync_tick(hsync_tick),", "        .hsync_tick(1\x27b0),")
'

mut_summary
