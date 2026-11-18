#!/usr/bin/env bash
# mutants-buster.sh - the A2000's Zorro II bus arbiter.
#
# Every one of these is an arbiter that works on a quiet machine. That
# is the whole difficulty with bus arbitration: the failures need two
# masters and a busy bus, which is exactly what a hand-written check
# does not produce by accident.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=buster
MUT_TB=tb/tb_buster.cpp
MUT_SRC="buster/buster.sv"
MUT_INC="buster"
trap mut_cleanup EXIT
mut_init

# ---- asking ---------------------------------------------------------------

mutate "the CPU is never asked for the bus" buster/buster.sv '
s = s.replace("    assign cpu_br_n = ~any_request;", "    assign cpu_br_n = 1\x27b1;")
'

mutate "the request to the CPU is inverted" buster/buster.sv '
s = s.replace("    assign cpu_br_n = ~any_request;", "    assign cpu_br_n = any_request;")
'

mutate "only one slot can ask" buster/buster.sv '
s = s.replace("    wire any_request = |(~br_n);", "    wire any_request = ~br_n[0];")
'

# ---- when a grant may be issued -------------------------------------------

mutate "a grant is issued in the middle of a cycle" buster/buster.sv '
s = s.replace("    wire bus_free = ~cpu_bg_n & as_n & dtack_n & bgack_n;",
              "    wire bus_free = ~cpu_bg_n & dtack_n & bgack_n;")
'

mutate "a grant ignores /DTACK" buster/buster.sv '
s = s.replace("    wire bus_free = ~cpu_bg_n & as_n & dtack_n & bgack_n;",
              "    wire bus_free = ~cpu_bg_n & as_n & bgack_n;")
'

mutate "a grant is issued while another card has the bus" buster/buster.sv '
s = s.replace("        end else if (found && bus_free && bgack_n) begin",
              "        end else if (found && (~cpu_bg_n & as_n & dtack_n)) begin")
'

mutate "a grant is issued without the CPU having answered" buster/buster.sv '
s = s.replace("    wire bus_free = ~cpu_bg_n & as_n & dtack_n & bgack_n;",
              "    wire bus_free = as_n & dtack_n & bgack_n;")
'

# ---- the grant itself -----------------------------------------------------

mutate "the grant stays out after the card has taken the bus" buster/buster.sv '
s = s.replace("""            if (~bgack_n)
                granted <= 1\x27b0;""",
"""            if (1\x27b0)
                granted <= 1\x27b0;""")
'

mutate "every asking slot is granted at once" buster/buster.sv '
s = s.replace("""        bg_n = {SLOTS{1\x27b1}};
        if (granted)
            bg_n[last] = 1\x27b0;""",
"""        bg_n = {SLOTS{1\x27b1}};
        if (granted)
            bg_n = br_n;""")
'

mutate "the grant goes to the wrong slot" buster/buster.sv '
s = s.replace("            bg_n[last] = 1\x27b0;", "            bg_n[0] = 1\x27b0;")
'

mutate "a card that withdraws its request hangs the arbiter" buster/buster.sv '
s = s.replace("""            else if (br_n[last])
                granted <= 1\x27b0;""", "")
'

# ---- fairness -------------------------------------------------------------

mutate "fixed priority instead of round robin" buster/buster.sv '
s = s.replace("            s = SW\x27((int\x27({1\x27b0, last}) + i) % SLOTS);",
              "            s = SW\x27((i - 1) % SLOTS);")
'

mutate "the round robin does not remember who went last" buster/buster.sv '
s = s.replace("""        end else if (found && bus_free && bgack_n) begin
            granted <= 1\x27b1;
            last    <= winner;""",
"""        end else if (found && bus_free && bgack_n) begin
            granted <= 1\x27b1;""")
'

mutate "the round robin starts at the last winner, so it repeats" buster/buster.sv '
s = s.replace("        for (int i = 1; i <= SLOTS; i++) begin",
              "        for (int i = 0; i < SLOTS; i++) begin")
'

# ---- the buffers ----------------------------------------------------------

mutate "/OWN never asserts" buster/buster.sv '
s = s.replace("    assign own_n = bgack_n;", "    assign own_n = 1\x27b1;")
'

mutate "/OWN follows the grant rather than the acknowledgement" buster/buster.sv '
s = s.replace("    assign own_n = bgack_n;", "    assign own_n = ~granted;")
'

mutate "the data buffers are on between cycles too" buster/buster.sv '
s = s.replace("    assign doe  = ~as_n;", "    assign doe  = 1\x27b1;")
'

mutate "the buffer direction is inverted" buster/buster.sv '
s = s.replace("    assign ddir = rw;", "    assign ddir = ~rw;")
'

mutate "/SLAVEn is read the wrong way round" buster/buster.sv '
s = s.replace("    wire [SLOTS-1:0] answering = ~slave_n;", "    wire [SLOTS-1:0] answering = slave_n;")
'

mutate "one answering card is reported as a collision" buster/buster.sv '
s = s.replace("    assign collision = ~as_n & (answers > 4'"'"'d1);",
              "    assign collision = ~as_n & (answers > 4'"'"'d0);")
'

mutate "two answering cards are not a collision" buster/buster.sv '
s = s.replace("    assign collision = ~as_n & (answers > 4'"'"'d1);",
              "    assign collision = ~as_n & (answers > 4'"'"'d2);")
'

mutate "a collision is reported without a cycle" buster/buster.sv '
s = s.replace("    assign collision = ~as_n & (answers > 4'"'"'d1);",
              "    assign collision = (answers > 4'"'"'d1);")
'

mutate "any_slave needs more than one card" buster/buster.sv '
s = s.replace("    assign any_slave = (answers != 4'"'"'d0);", "    assign any_slave = (answers > 4'"'"'d1);")
'

mutate "the answers are counted as one bussed line" buster/buster.sv '
s = s.replace("""            if (answering[i]) answers = answers + 4'"'"'d1;""",
              """            if (answering[i]) answers = 4'"'"'d1;""")
'

mut_summary
