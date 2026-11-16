#!/usr/bin/env bash
# mutants-denise_priority.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=denise_priority
MUT_TB=tb/tb_denise_priority.cpp
MUT_INC="common denise8362"
trap mut_cleanup EXIT
MUT_SRC="denise8362/denise_priority.sv"
mut_init

mutate "sprite wins on g <= P instead of g < P" denise8362/denise_priority.sv '
s = s.replace("                         & ({1\x27b0, front_pair} < pf_pri);",
              "                         & ({1\x27b0, front_pair} <= pf_pri);")
'

mutate "pair priority order reversed" denise8362/denise_priority.sv '
s = s.replace("""        if      (pair_on[0]) begin front_pair = 2\x27d0; any_sprite = 1\x27b1; end
        else if (pair_on[1]) begin front_pair = 2\x27d1; any_sprite = 1\x27b1; end
        else if (pair_on[2]) begin front_pair = 2\x27d2; any_sprite = 1\x27b1; end
        else if (pair_on[3]) begin front_pair = 2\x27d3; any_sprite = 1\x27b1; end""",
"""        if      (pair_on[3]) begin front_pair = 2\x27d3; any_sprite = 1\x27b1; end
        else if (pair_on[2]) begin front_pair = 2\x27d2; any_sprite = 1\x27b1; end
        else if (pair_on[1]) begin front_pair = 2\x27d1; any_sprite = 1\x27b1; end
        else if (pair_on[0]) begin front_pair = 2\x27d0; any_sprite = 1\x27b1; end""")
'

mutate "PF1P and PF2P fields swapped" denise8362/denise_priority.sv '
s = s.replace("""    wire [2:0] pf2p   = bplcon2[5:3];
    wire [2:0] pf1p   = bplcon2[2:0];""",
"""    wire [2:0] pf2p   = bplcon2[2:0];
    wire [2:0] pf1p   = bplcon2[5:3];""")
'

mutate "PF2PRI inverted" denise8362/denise_priority.sv '
s = s.replace("    wire       pf2pri = bplcon2[6];", "    wire       pf2pri = ~bplcon2[6];")
'

mutate "sprite colour base is 16 + 2g, not 16 + 4g" denise8362/denise_priority.sv '
s = s.replace("                         : (6\x27d16 + {2\x27b00, front_pair, 2\x27b00}",
              "                         : (6\x27d16 + {3\x27b000, front_pair, 1\x27b0}")
'

mutate "an attached pair uses only its even sprite" denise8362/denise_priority.sv '
s = s.replace("        assign pair_val[g] = attach[g] ? {odd_v, even_v}",
              "        assign pair_val[g] = attach[g] ? {2\x27b00, even_v}")
'

mutate "playfield 2 colours start at 1, not 9" denise8362/denise_priority.sv '
s = s.replace("                    pf_index = {2\x27b00, 1\x27b1, pf2};   // colours 9..15",
              "                    pf_index = {3\x27b000, pf2};")
'

mutate "a transparent playfield still hides sprites" denise8362/denise_priority.sv '
s = s.replace("""        else if (pf_on)
            index = pf_index;
        else if (any_sprite)
            index = spr_index;""",
"""        else if (1\x27b1)
            index = pf_index;
        else if (any_sprite)
            index = spr_index;""")
'
mut_summary
