#!/usr/bin/env bash
# mutants-paula-pots.sh - POTGO and the paddle counters.
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=paula_pots
MUT_TB=tb/tb_paula_pots.cpp
MUT_SRC="paula8364/paula_pots.sv"
MUT_INC="common paula8364"
trap mut_cleanup EXIT
mut_init

mutate "POTGOR reads the output register, not the pins" paula8364/paula_pots.sv '
s = s.replace("""            dout = {potgo_hi[7], pin_q[3], potgo_hi[5], pin_q[2],
                    potgo_hi[3], pin_q[1], potgo_hi[1], pin_q[0],
                    8\x27h00};""",
"""            dout = {potgo_hi[7], potgo_hi[6], potgo_hi[5], potgo_hi[4],
                    potgo_hi[3], potgo_hi[2], potgo_hi[1], potgo_hi[0],
                    8\x27h00};""")
'

mutate "OUT and DAT bits swapped" paula8364/paula_pots.sv '
s = s.replace("""        assign pot_oe[i]  = potgo_hi[1 + 2*i];
        assign pot_out[i] = potgo_hi[2*i];""",
"""        assign pot_oe[i]  = potgo_hi[2*i];
        assign pot_out[i] = potgo_hi[1 + 2*i];""")
'

mutate "all four pin pairs share one POTGO bit" paula8364/paula_pots.sv '
s = s.replace("        assign pot_oe[i]  = potgo_hi[1 + 2*i];",
              "        assign pot_oe[i]  = potgo_hi[1];")
'

mutate "POT0DAT X and Y swapped" paula8364/paula_pots.sv '
s = s.replace("            dout = {count[1], count[0]};        // Y high, X low",
              "            dout = {count[0], count[1]};")
'

mutate "POT0DAT and POT1DAT read the same counters" paula8364/paula_pots.sv '
s = s.replace("            dout = {count[3], count[2]};",
              "            dout = {count[1], count[0]};")
'

mutate "counters wrap instead of saturating" paula8364/paula_pots.sv '
s = s.replace("""            else if (hsync_tick && !pot_in[i] && !pot_oe[i]
                     && count[i] != 8\x27hFF)""",
"""            else if (hsync_tick && !pot_in[i] && !pot_oe[i])""")
'

mutate "counters count while the pin is HIGH" paula8364/paula_pots.sv '
s = s.replace("            else if (hsync_tick && !pot_in[i] && !pot_oe[i]",
              "            else if (hsync_tick &&  pot_in[i] && !pot_oe[i]")
'

mutate "a pin driven as an output still counts" paula8364/paula_pots.sv '
s = s.replace("            else if (hsync_tick && !pot_in[i] && !pot_oe[i]",
              "            else if (hsync_tick && !pot_in[i] && 1\x27b1"
)
'

mutate "START does not reset the counters" paula8364/paula_pots.sv '
s = s.replace("""            else if (start)
                count[i] <= 8\x27d0;""",
"""            else if (1\x27b0)
                count[i] <= 8\x27d0;""")
'

mutate "START is stored in POTGO" paula8364/paula_pots.sv '
s = s.replace("            potgo_hi <= din[15:8];", "            potgo_hi <= din[15:8] | {7\x27b0, din[0]};")
'

mutate "counters free-run instead of counting scanlines" paula8364/paula_pots.sv '
s = s.replace("            else if (hsync_tick && !pot_in[i] && !pot_oe[i]",
              "            else if (1\x27b1 && !pot_in[i] && !pot_oe[i]")
'

mut_summary
