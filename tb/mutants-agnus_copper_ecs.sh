#!/usr/bin/env bash
# mutants-agnus_copper_ecs.sh - the copper built with ECS=1.
#
# Only what ECS changes: CDANG opens every register.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_copper
MUT_GFLAGS=-GECS=1
MUT_TB=tb/tb_agnus_copper_ecs.cpp
MUT_SRC="agnus8367/agnus_copper.sv"
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
mut_init

mutate "ECS CDANG opens only \$040 up, as OCS" agnus8367/agnus_copper.sv '
s = s.replace("                         | (cdang & ((ECS != 0) | (move_dest >= 8\x27h20)));",
              "                         | (cdang & (move_dest >= 8\x27h20));")
'

mutate "ECS without CDANG opens everything" agnus8367/agnus_copper.sv '
s = s.replace("                         | (cdang & ((ECS != 0) | (move_dest >= 8\x27h20)));",
              "                         | (ECS != 0);")
'

mutate "an illegal MOVE is skipped instead of halting the copper" agnus8367/agnus_copper.sv '
s = s.replace("                                state    <= ST_HALT;",
              "                                state    <= ST_FETCH1;")
'

mut_summary
