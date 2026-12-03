#!/usr/bin/env bash
# mutants-agnus_copper.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_copper
MUT_TB=tb/tb_agnus_copper.cpp
MUT_SRC="agnus8367/agnus_copper.sv"
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
mut_init

mutate "CDANG ignored: the copper may write anything" agnus8367/agnus_copper.sv '
s = s.replace("""    wire       dest_ok   = (move_dest >= 8\x27h40)
                         | (cdang & ((ECS != 0) | (move_dest >= 8\x27h20)));""",
"""    wire       dest_ok   = 1\x27b1;""")
'

mutate "CDANG always on" agnus8367/agnus_copper.sv '
s = s.replace("                         | (cdang & ((ECS != 0) | (move_dest >= 8\x27h20)));",
              "                         | ((ECS != 0) | (move_dest >= 8\x27h20));")
'

mutate "the copper may write below \$040 with CDANG on OCS" agnus8367/agnus_copper.sv '
s = s.replace("                         | (cdang & ((ECS != 0) | (move_dest >= 8\x27h20)));",
              "                         | cdang;")
'

mutate "an illegal MOVE is skipped instead of halting the copper" agnus8367/agnus_copper.sv '
s = s.replace("                                state    <= ST_HALT;",
              "                                state    <= ST_FETCH1;")
'

mutate "a halted copper keeps asking for slots" agnus8367/agnus_copper.sv '
s = s.replace("                ST_HALT: dma_req <= 1\x27b0;",
              "                ST_HALT: dma_req <= 1\x27b1;")
'

mutate "BFD sense inverted" agnus8367/agnus_copper.sv '
s = s.replace("    wire        bfd   = dma_data[15];", "    wire        bfd   = ~dma_data[15];")
'

mutate "BFD ignored: never waits for the blitter" agnus8367/agnus_copper.sv '
s = s.replace("                   & (wait_bfd | ~blitter_busy);", "                   & 1\x27b1;")
'

mutate "WAIT compares for equality, not at-or-past" agnus8367/agnus_copper.sv '
s = s.replace("    wire wait_done = ((beam & wait_mask) >= (want & wait_mask))",
              "    wire wait_done = ((beam & wait_mask) == (want & wait_mask))")
'

mutate "the wait mask is ignored" agnus8367/agnus_copper.sv '
s = s.replace("                        wait_mask <= mask;", "                        wait_mask <= 16\x27hFFFF;")
'

mutate "the vertical mask top bit is not forced" agnus8367/agnus_copper.sv '
s = s.replace("    wire [15:0] mask  = {1\x27b1, dma_data[14:8], dma_data[7:1], 1\x27b0};",
              "    wire [15:0] mask  = {1\x27b0, dma_data[14:8], dma_data[7:1], 1\x27b0};")
'

mutate "MOVE and WAIT decoded the wrong way round" agnus8367/agnus_copper.sv '
s = s.replace("                        end else if (!ir1[0]) begin", "                        end else if (ir1[0]) begin")
'

mutate "SKIP skips one word, not one instruction" agnus8367/agnus_copper.sv '
s = s.replace("""                        if (skip_next) begin
                            // This whole instruction is thrown away.
                            skip_next <= 1\x27b0;
                            state     <= ST_FETCH1;
                        end else if (!ir1[0]) begin""",
"""                        if (1\x27b0) begin
                            skip_next <= 1\x27b0;
                            state     <= ST_FETCH1;
                        end else if (!ir1[0]) begin""")
'

mutate "SKIP skips when the beam has NOT passed" agnus8367/agnus_copper.sv '
s = s.replace("                            skip_next <= beam_reached;", "                            skip_next <= ~beam_reached;")
'

mutate "the vertical blank does not restart the list" agnus8367/agnus_copper.sv '
s = s.replace("            if (jmp1 || vblank_start) begin", "            if (jmp1) begin")
'

mutate "COPJMP2 runs list 1" agnus8367/agnus_copper.sv '
s = s.replace("""            end else if (jmp2) begin
                pc        <= cop2lc;""", """            end else if (jmp2) begin
                pc        <= cop1lc;""")
'

mutate "copper DMA cannot be disabled" agnus8367/agnus_copper.sv '
s = s.replace("            end else if (!dma_ena) begin", "            end else if (1\x27b0) begin")
'
mutate "a finished WAIT goes straight to the next fetch" agnus8367/agnus_copper.sv '
s = s.replace("""                    if (wait_done)
                        state <= ST_WAKE;""",
"""                    if (wait_done)
                        state <= ST_FETCH1;""")
'

mut_summary
