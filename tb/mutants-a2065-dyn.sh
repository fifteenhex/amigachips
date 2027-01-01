#!/usr/bin/env bash
# mutants-a2065-dyn.sh - the A2065 built with SERIAL_DYN=1.
#
# Only what the parameter adds: the AutoConfig serial number (and the LANCE's
# backoff seed) come from the serial_in input.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-or-later
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=a2065
MUT_TB=tb/tb_a2065_dyn.cpp
MUT_SRC="zorro/zorro_autoconfig.sv ../retrochips/rtl/am7990/am7990_tx.sv ../retrochips/rtl/am7990/am7990_rx.sv ../retrochips/rtl/am7990/am7990.sv a2065/a2065_sia.sv a2065/a2065.sv"
MUT_INC="zorro a2065 ../retrochips/rtl/am7990"
MUT_GFLAGS="-GSERIAL=1193046 -GSERIAL_DYN=1"
trap mut_cleanup EXIT
mut_init
ln -s "$PWD/retrochips" "$MUT_WORK/retrochips"
A=zorro/zorro_autoconfig.sv
C=a2065/a2065.sv

mutate "the autoconfig ignores serial_in" $A '
s = s.replace("wire [31:0] ser = SERIAL_DYN ? serial_dyn : ER_SERIAL;", "wire [31:0] ser = ER_SERIAL;")
'
mutate "a2065 does not pass serial_in on" $C '
s = s.replace(".serial_dyn(serial_in)", ".serial_dyn(32\x27h0)")
'
mutate "a2065 does not pass SERIAL_DYN on" $C '
s = s.replace(".SERIAL_DYN(SERIAL_DYN)", ".SERIAL_DYN(1\x27b0)")
'
mutate "serial_in byte 2 and 3 swapped" $A '
s = s.replace("6\x27h07: er_byte = sn[23:16];", "6\x27h07: er_byte = sn[15:8];")
'

mut_summary
