#!/usr/bin/env bash
# mutants-bridgette.sh - the A3000's bus buffer.
#
# All eight size-and-parity cases are enumerated in the testbench, so
# these mutations are mostly "get one of them wrong" -- which is the
# whole failure surface of the chip.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=bridgette
MUT_TB=tb/tb_bridgette.cpp
MUT_SRC="bridgette/bridgette.sv"
MUT_INC="bridgette"
trap mut_cleanup EXIT
mut_init

mutate "the two strobes swap" bridgette/bridgette.sv '
s = s.replace("""    assign uds_n = ~(active & ~a0);
    assign lds_n = ~(active & (a0 | ~is_byte));""",
"""    assign uds_n = ~(active & (a0 | ~is_byte));
    assign lds_n = ~(active & ~a0);""")
'

mutate "/UDS follows A0 the wrong way round" bridgette/bridgette.sv '
s = s.replace("    assign uds_n = ~(active & ~a0);", "    assign uds_n = ~(active & a0);")
'

mutate "/LDS does not look at the size, so a word is half transferred" bridgette/bridgette.sv '
s = s.replace("    assign lds_n = ~(active & (a0 | ~is_byte));",
              "    assign lds_n = ~(active & a0);")
'

mutate "/LDS is always asserted, so a byte write hits two registers" bridgette/bridgette.sv '
s = s.replace("    assign lds_n = ~(active & (a0 | ~is_byte));", "    assign lds_n = ~active;")
'

mutate "/UDS is always asserted" bridgette/bridgette.sv '
s = s.replace("    assign uds_n = ~(active & ~a0);", "    assign uds_n = ~active;")
'

mutate "SIZ zero is read as the smallest transfer" bridgette/bridgette.sv '
s = s.replace("    wire is_byte = (siz == 2\x27b01);", "    wire is_byte = (siz == 2\x27b00);")
'

mutate "a three-byte transfer is treated as a byte" bridgette/bridgette.sv '
s = s.replace("    wire is_byte = (siz == 2\x27b01);", "    wire is_byte = siz[0];")
'

mutate "the strobes do not need a cycle" bridgette/bridgette.sv '
s = s.replace("    wire active = ~as_n & chip_sel;", "    wire active = chip_sel;")
'

mutate "the strobes are made for every cycle, not just chipset ones" bridgette/bridgette.sv '
s = s.replace("    wire active = ~as_n & chip_sel;", "    wire active = ~as_n;")
'

mutate "the data path is byte swapped" bridgette/bridgette.sv '
s = s.replace("    assign chip_dout = cpu_din[31:16];",
              "    assign chip_dout = {cpu_din[23:16], cpu_din[31:24]};")
'

mutate "the data path takes the low half of the CPU bus" bridgette/bridgette.sv '
s = s.replace("    assign chip_dout = cpu_din[31:16];", "    assign chip_dout = cpu_din[15:0];")
'

mutate "a read is returned on the low half" bridgette/bridgette.sv '
s = s.replace("    assign cpu_dout  = {chip_din, 16\x27h0000};",
              "    assign cpu_dout  = {16\x27h0000, chip_din};")
'

mutate "a read is mirrored onto both halves" bridgette/bridgette.sv '
s = s.replace("    assign cpu_dout  = {chip_din, 16\x27h0000};",
              "    assign cpu_dout  = {chip_din, chip_din};")
'

mutate "the buffers are on between cycles" bridgette/bridgette.sv '
s = s.replace("    assign buf_en  = active;", "    assign buf_en  = 1\x27b1;")
'

mutate "the buffer direction is inverted" bridgette/bridgette.sv '
s = s.replace("    assign buf_dir = rw;", "    assign buf_dir = ~rw;")
'

mut_summary
