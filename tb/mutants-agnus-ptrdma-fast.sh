#!/usr/bin/env bash
# mutants-agnus-ptrdma-fast.sh - the pointers built with AUD_LC_AT_ON.
#
# Only what the parameter adds: the first reload after a channel comes on
# takes AUDxLC as it was then. Each mutation is a way the note starts at
# the loop again (the chip with a fast CPU) or a later reload is wrong.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_ptrdma
MUT_GFLAGS=-GAUD_LC_AT_ON=1
MUT_TB=tb/tb_agnus_ptrdma_fast.cpp
MUT_SRC="agnus8367/agnus_ptrdma.sv"
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
mut_init

mutate "the snapshot is never used" agnus8367/agnus_ptrdma.sv '
s = s.replace("ptr <= aud_reload[n] ? (armed ? lc_on : lc) : ptr + 20\x27d1;",
              "ptr <= aud_reload[n] ? lc : ptr + 20\x27d1;")
'

mutate "the snapshot is used for every reload" agnus8367/agnus_ptrdma.sv '
s = s.replace("                end else if (aud_ack[n] && aud_reload[n])\n                    armed <= 1\x27b0;", "                end")
'

mutate "the snapshot is not taken" agnus8367/agnus_ptrdma.sv '
s = s.replace("                    lc_on <= lc;", "                    lc_on <= lc_on;")
'

mutate "taken on every clock DMA is on, not when it comes on" agnus8367/agnus_ptrdma.sv '
s = s.replace("                if (aud_on[n] && !on_q) begin", "                if (aud_on[n]) begin")
'

mut_summary
