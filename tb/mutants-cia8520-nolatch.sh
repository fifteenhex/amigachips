#!/usr/bin/env bash
# mutants-cia8520-nolatch.sh - the 8520 built with TOD_LATCH=0.
#
# Only what the parameter adds: TODHI freezes nothing.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=cia8520
MUT_GFLAGS=-GTOD_LATCH=0
MUT_TB=tb/tb_cia8520_nolatch.cpp
MUT_SRC="common/ac_edge.sv cia8520/cia8520.sv cia8520/cia8520_timer.sv \
         cia8520/cia8520_tod.sv cia8520/cia8520_sp.sv cia8520/cia8520_int.sv"
MUT_INC="common cia8520"
trap mut_cleanup EXIT
mut_init

mutate "TODHI freezes the other bytes after all" cia8520/cia8520_tod.sv '
s = s.replace("end else if (rd_hi && TOD_LATCH) begin", "end else if (rd_hi) begin")
'

mut_summary
