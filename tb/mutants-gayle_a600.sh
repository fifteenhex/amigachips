#!/usr/bin/env bash
# mutants-gayle_a600.sh - Gayle on a 68000 bus.
#
# The two terminations are one parameter apart, and the mistake worth
# guarding against is a chip that drives BOTH: an A600's Gayle pulling
# /DTACK while an A1200's drives /DSACK is one part, and a build that
# did both would answer a cycle twice.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=gayle_a600
MUT_TB=tb/tb_gayle_a600.cpp
MUT_SRC="gayle/gayle_a600.sv gayle/gayle.sv"
MUT_INC="common gayle"
trap mut_cleanup EXIT
mut_init

mutate "the A600 build is wired as an A1200" gayle/gayle_a600.sv '
s = s.replace("    gayle #(.CPU32(0)) u_gayle (", "    gayle #(.CPU32(1)) u_gayle (")
'

# (The mirror of this -- an A1200 build that drives /DTACK as well --
# is in mutants-gayle.sh. Removing the CPU32 test HERE would change
# nothing, because this build has CPU32 = 0, and a mutation nothing can
# contradict is not a mutation.)

mutate "/DTACK is never asserted" gayle/gayle.sv '
s = s.replace("    assign dtack_pull = (CPU32 == 0) & acc & mine;",
              "    assign dtack_pull = 1\x27b0;")
'

mutate "a CIA cycle is acknowledged too" gayle/gayle.sv '
s = s.replace("    wire mine = ram_range | rom_range | reg_range | ide_region",
              "    wire mine = ram_range | rom_range | reg_range | ide_region | cia_range")
'

# ---- the /DTACK path, which only this build has ------------------------------
#
# Moved here from mutants-gayle.sh when the A1200 build stopped driving
# /DTACK at all: a mutation of a signal the testbench's chip does not
# have is a mutation nothing can catch.

mutate "Gayle acknowledges everything, mapped or not" gayle/gayle.sv '
s = s.replace("    assign dtack_pull = (CPU32 == 0) & acc & mine;",
              "    assign dtack_pull = (CPU32 == 0) & acc;")
'

mutate "IDE accesses are not acknowledged" gayle/gayle.sv '
s = s.replace("    wire mine = ram_range | rom_range | reg_range | ide_region",
              "    wire mine = ram_range | rom_range | reg_range")
'

mut_summary
