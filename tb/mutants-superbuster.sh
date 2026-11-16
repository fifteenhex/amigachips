#!/usr/bin/env bash
# mutants-superbuster.sh - the Zorro III bus controller.
#
# The arbitration mutations live in mutants-buster.sh, since the arbiter
# is instantiated rather than copied. What is mutated here is the
# multiplexed cycle -- and the one that matters most is enabling the
# data buffers during the address phase, which on a real backplane is
# the address and a card's data driver meeting on the same wires.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=superbuster
MUT_TB=tb/tb_superbuster.cpp
MUT_SRC="superbuster/superbuster.sv buster/buster.sv"
MUT_INC="superbuster buster"
trap mut_cleanup EXIT
mut_init

# ---- the multiplexed cycle -----------------------------------------------

mutate "the data buffers are on during the address phase" superbuster/superbuster.sv '
s = s.replace("    assign doe = (ph == P_DATA) | (ph == P_MULTI);",
              "    assign doe = (ph != P_IDLE);")
'

mutate "the data buffers are never on" superbuster/superbuster.sv '
s = s.replace("    assign doe = (ph == P_DATA) | (ph == P_MULTI);",
              "    assign doe = 1\x27b0;")
'

mutate "the buffers stay on through a burst\x27s end" superbuster/superbuster.sv '
s = s.replace("    assign doe = (ph == P_DATA) | (ph == P_MULTI);",
              "    assign doe = 1\x27b1;")
'

mutate "there is no address phase" superbuster/superbuster.sv '
s = s.replace("""                    if (z3_cycle) begin
                        ph      <= P_ADDR;
                        latch_q <= 1\x27b1;
                    end else begin
                        ph <= P_DATA;
                    end""",
"""                    ph <= P_DATA;""")
'

mutate "a Zorro II cycle gets an address phase too" superbuster/superbuster.sv '
s = s.replace("                    if (z3_cycle) begin", "                    if (1\x27b1) begin")
'

mutate "the address is not latched" superbuster/superbuster.sv '
s = s.replace("                        latch_q <= 1\x27b1;", "                        latch_q <= 1\x27b0;")
'

mutate "the address is latched every clock of the cycle" superbuster/superbuster.sv '
s = s.replace("""            latch_q <= 1\x27b0;
            mtack_q <= 1\x27b0;""",
"""            latch_q <= ~fcs_n;
            mtack_q <= 1\x27b0;""")
'

mutate "the cycle does not end with /FCS" superbuster/superbuster.sv '
s = s.replace("""            P_DATA: begin
                if (fcs_n) begin
                    ph <= P_IDLE;
                end else if""",
"""            P_DATA: begin
                if (1\x27b0) begin
                    ph <= P_IDLE;
                end else if""")
'

mutate "a cycle starts without /FCS" superbuster/superbuster.sv '
s = s.replace("                if (~fcs_n) begin", "                if (1\x27b1) begin")
'

# ---- multiple transfer cycles --------------------------------------------

mutate "a transfer is granted to a card that has not claimed the cycle" superbuster/superbuster.sv '
s = s.replace("                end else if (~mtcr_n && ~slave_n && z3_cycle) begin",
              "                end else if (~mtcr_n && z3_cycle) begin")
'

mutate "a Zorro II cycle can burst" superbuster/superbuster.sv '
s = s.replace("                end else if (~mtcr_n && ~slave_n && z3_cycle) begin",
              "                end else if (~mtcr_n && ~slave_n) begin")
'

mutate "the transfer is never acknowledged" superbuster/superbuster.sv '
s = s.replace("    assign mtack_n    = ~mtack_q;", "    assign mtack_n    = 1\x27b1;")
'

mutate "the acknowledgement is inverted" superbuster/superbuster.sv '
s = s.replace("    assign mtack_n    = ~mtack_q;", "    assign mtack_n    = mtack_q;")
'

mutate "only one extra transfer is granted" superbuster/superbuster.sv '
s = s.replace("""                else
                    mtack_q <= 1\x27b1; // and another""", "")
'

mutate "a burst does not end when the card stops asking" superbuster/superbuster.sv '
s = s.replace("""                else if (mtcr_n)
                    ph <= P_DATA;    // that was the last one""", "")
'

mutate "a burst does not end with /FCS" superbuster/superbuster.sv '
s = s.replace("""            P_MULTI: begin
                if (fcs_n)
                    ph <= P_IDLE;""",
"""            P_MULTI: begin
                if (1\x27b0)
                    ph <= P_IDLE;""")
'

# ---- the Zorro II strobe and the buffers ---------------------------------

mutate "/CCS is driven on a Zorro III cycle as well" superbuster/superbuster.sv '
s = s.replace("    assign ccs_n = z3_cycle ? 1\x27b1 : as_n;", "    assign ccs_n = as_n;")
'

mutate "/CCS is never driven" superbuster/superbuster.sv '
s = s.replace("    assign ccs_n = z3_cycle ? 1\x27b1 : as_n;", "    assign ccs_n = 1\x27b1;")
'

mutate "the buffer direction is inverted" superbuster/superbuster.sv '
s = s.replace("    assign ddir = rw;", "    assign ddir = ~rw;")
'

mutate "/OWN comes from the wrong place" superbuster/superbuster.sv '
s = s.replace("        .own_n(own_n), .doe(), .ddir(),", "        .own_n(), .doe(own_n), .ddir(),")
'

mut_summary
