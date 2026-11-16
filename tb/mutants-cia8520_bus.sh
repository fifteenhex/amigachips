#!/usr/bin/env bash
# mutants-cia8520_bus.sh - the 8520's 6800/E-clock bus interface.
#
# The two counts this layer has to get right -- one access strobe and
# one internal tick per E period -- both have failure modes that boot an
# Amiga and then behave strangely, so both are mutated here. A doubled
# tick runs every timer in the machine at double speed; a doubled strobe
# makes an ICR read clear interrupts that arrived between its halves.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=cia8520_bus
MUT_TB=tb/tb_cia8520_bus.cpp
MUT_SRC="common/ac_edge.sv cia8520/cia8520.sv cia8520/cia8520_timer.sv \
         cia8520/cia8520_tod.sv cia8520/cia8520_sp.sv cia8520/cia8520_int.sv \
         cia8520/cia8520_bus.sv"
MUT_INC="common cia8520"
trap mut_cleanup EXIT
mut_init

# ---- the two counts ----------------------------------------------------

mutate "ticks on BOTH E edges: every timer runs double speed" cia8520/cia8520_bus.sv '
s = s.replace("        .phi2_en  (e_fall),     // the chip advances once per E period",
              "        .phi2_en  (e_fall | (~e_prev & e_meta2)),")
'

mutate "ticks on the rising edge instead of the falling" cia8520/cia8520_bus.sv '
s = s.replace("    wire e_fall = e_prev & ~e_meta2;",
              "    wire e_fall = ~e_prev & e_meta2;")
'

mutate "the chip ticks on every core clock" cia8520/cia8520_bus.sv '
s = s.replace("        .phi2_en  (e_fall),     // the chip advances once per E period",
              "        .phi2_en  (1\x27b1),")
'

# ---- /CS and the access ------------------------------------------------

# NOT MUTATED. The access strobe is deliberately not gated by /CS in
# this layer -- cia8520.sv does it (`acc = bus_en & cs`), and gating in
# both places made the one here unreachable by any test. The behaviour
# IS covered, by "a write with /CS high does not land" in the testbench.

mutate "/CS ignored for the register read path" cia8520/cia8520_bus.sv '
s = s.replace("    wire sel = cs & e_high;", "    wire sel = e_high;")
'

# ---- the data bus ------------------------------------------------------

mutate "data bus driven during writes too" cia8520/cia8520_bus.sv '
s = s.replace("    assign d_oe = sel & rw_meta2;", "    assign d_oe = sel;")
'

mutate "data bus driven whenever E is high" cia8520/cia8520_bus.sv '
s = s.replace("    assign d_oe = sel & rw_meta2;", "    assign d_oe = e_high & rw_meta2;")
'

mutate "data bus driven permanently" cia8520/cia8520_bus.sv '
s = s.replace("    assign d_oe = sel & rw_meta2;", "    assign d_oe = 1\x27b1;")
'

# ---- reset -------------------------------------------------------------

mutate "no reset debounce: a glitch on /RES resets the chip" cia8520/cia8520_bus.sv '
s = s.replace("res_cnt >= CW\x27(RESET_FILTER - 1)", "1\x27b1")
'

# NOT MUTATED, and this one is a genuine blind spot rather than
# redundancy. The power-on reset depends on res_stable starting
# asserted, which matters on real hardware: an FPGA honours the
# declaration initialiser in its bitstream, so the chip is held in reset
# from the first clock without /RES ever having been low. Verilator is
# run here with --x-initial fast, which zeroes every uninitialised flop,
# so an unreset chip is indistinguishable from a reset one in
# simulation. Nothing in a testbench can cover this; it has to be
# checked on the hardware.

mut_summary
