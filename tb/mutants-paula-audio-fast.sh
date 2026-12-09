#!/usr/bin/env bash
# mutants-paula-audio-fast.sh - Paula's audio built with DMAOFF_RESTART.
#
# Only what the parameter adds: a channel whose DMA went off and came
# back while it was playing starts again from AUDxLC. Each mutation is a
# way the restart either does not happen (the note is lost, as on the
# real chip with a fast CPU) or happens when it should not.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=paula_audio
MUT_GFLAGS=-GDMAOFF_RESTART=1
MUT_TB=tb/tb_paula_audio_fast.cpp
MUT_SRC="paula8364/paula_audio.sv paula8364/paula_audio_channel.sv"
MUT_INC="common paula8364"
trap mut_cleanup EXIT
mut_init

mutate "the restart never happens" paula8364/paula_audio_channel.sv '
s = s.replace("    wire restart = DMAOFF_RESTART && playing && off_seen && dmaena;",
              "    wire restart = 1\x27b0;")
'

mutate "DMA off is not seen" paula8364/paula_audio_channel.sv '
s = s.replace("            off_seen <= playing & ~dmaena;",
              "            off_seen <= 1\x27b0;")
'

mutate "the restart does not wait for DMA to come back" paula8364/paula_audio_channel.sv '
s = s.replace("    wire restart = DMAOFF_RESTART && playing && off_seen && dmaena;",
              "    wire restart = DMAOFF_RESTART && playing && ~dmaena;")
'

mutate "the restart fires while DMA was never off" paula8364/paula_audio_channel.sv '
s = s.replace("    wire restart = DMAOFF_RESTART && playing && off_seen && dmaena;",
              "    wire restart = DMAOFF_RESTART && playing && dmaena;")
'

mutate "the parameter does not reach the channels" paula8364/paula_audio.sv '
s = s.replace("        paula_audio_channel #(.DMAOFF_RESTART(DMAOFF_RESTART)) u_ch (",
              "        paula_audio_channel u_ch (")
'

mut_summary
