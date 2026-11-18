#!/usr/bin/env bash
# mutants-superbuster.sh - the Zorro III bus controller.
#
# The arbitration mutations live in mutants-buster.sh, since the arbiter
# is instantiated rather than copied. What is mutated here is what the
# *Zorro III Bus Specification* states and this chip has to get right:
# the multiplexed cycle, the bus collision, the one-ahead /MTACK rule,
# the Zorro II cycle's S-state timing, and the registration strobe.
#
# The one that matters most on real hardware is still enabling the data
# buffers during the address phase -- that is the address and a card's
# data driver meeting on the same wires.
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
s = s.replace("                        ph <= P_ADDR;",
              "                        ph <= P_ADDR;\n                        doe_q <= 1\x27b1;")
'

mutate "the data buffers are never on" superbuster/superbuster.sv '
s = s.replace("    assign doe = doe_q & ~fcs_n;", "    assign doe = 1\x27b0;")
'

mutate "the data buffers stay on after the cycle" superbuster/superbuster.sv '
s = s.replace("    assign doe = doe_q & ~fcs_n;", "    assign doe = doe_q;")
'

mutate "the address is latched on /FCS rising" superbuster/superbuster.sv '
s = s.replace("                end else if (fcs_fall && wait_n) begin", "                end else if (fcs_rise && wait_n) begin")
'

mutate "the address is latched every clock of the cycle" superbuster/superbuster.sv '
s = s.replace("            latch_q  <= 1\x27b0;\n            dlatch_q <= 1\x27b0;",
              "            latch_q  <= ~fcs_n;\n            dlatch_q <= 1\x27b0;")
'

mutate "a Zorro II access lets the low address go too" superbuster/superbuster.sv '
s = s.replace("    assign addr_hold = ~fcs_n & ~z3_cycle;", "    assign addr_hold = 1\x27b0;")
'

mutate "the low address is held for a Zorro III cycle as well" superbuster/superbuster.sv '
s = s.replace("    assign addr_hold = ~fcs_n & ~z3_cycle;", "    assign addr_hold = ~fcs_n;")
'

# ---- the bus collision ---------------------------------------------------

mutate "two slaves answering is not a collision" superbuster/superbuster.sv '
s = s.replace("    wire collision   = ~fcs_n & ((answers > 4\x27d1) | (any_answer & local_cycle));",
              "    wire collision   = ~fcs_n & (any_answer & local_cycle);")
'

mutate "one slave answering is a collision" superbuster/superbuster.sv '
s = s.replace("    wire collision   = ~fcs_n & ((answers > 4\x27d1) | (any_answer & local_cycle));",
              "    wire collision   = ~fcs_n & ((answers > 4\x27d0) | (any_answer & local_cycle));")
'

mutate "a slave answering a local bus address is allowed" superbuster/superbuster.sv '
s = s.replace("    wire collision   = ~fcs_n & ((answers > 4\x27d1) | (any_answer & local_cycle));",
              "    wire collision   = ~fcs_n & (answers > 4\x27d1);")
'

mutate "a collision is reported outside a cycle too" superbuster/superbuster.sv '
s = s.replace("    wire collision   = ~fcs_n & ((answers > 4\x27d1) | (any_answer & local_cycle));",
              "    wire collision   = ((answers > 4\x27d1) | (any_answer & local_cycle));")
'

# ---- multiple transfer cycles --------------------------------------------

mutate "/MTCR goes out whether the master wants more or not" superbuster/superbuster.sv '
s = s.replace("                        mtcr_q <= mt_want & cpu_master;",
              "                        mtcr_q <= cpu_master;")
'

mutate "the controller strobes for a cycle a card is mastering" superbuster/superbuster.sv '
s = s.replace("                        mtcr_q <= mt_want & cpu_master;\n                        mt_run <= mt_want & cpu_master;",
              "                        mtcr_q <= mt_want;\n                        mt_run <= mt_want;")
'

mutate "a slave that cannot do multiple transfers gets them anyway" superbuster/superbuster.sv '
s = s.replace("                    ph <= (~mtack_n & mt_want) ? P_SHORT : P_DATA;",
              "                    ph <= mt_want ? P_SHORT : P_DATA;")
'

mutate "/MTACK is read live at the end of a short cycle" superbuster/superbuster.sv '
s = s.replace("                    if (mtack_live && mt_want)", "                    if (~mtack_n && mt_want)")
'

mutate "/MTACK is sampled at the strobe\x27s rising edge" superbuster/superbuster.sv '
s = s.replace("""                    mtcr_q     <= 1\x27b1;
                    mtack_live <= ~mtack_n;""",
"""                    mtcr_q     <= 1\x27b1;""")
s = s.replace("""                end else if (xfer_done) begin
                    mtcr_q <= 1\x27b0;""",
"""                end else if (xfer_done) begin
                    mtcr_q     <= 1\x27b0;
                    mtack_live <= ~mtack_n;""")
'

mutate "a master that has had enough is ignored" superbuster/superbuster.sv '
s = s.replace("                    if (mtack_live && mt_want)", "                    if (mtack_live)")
'

mutate "the strobe is never dropped between short cycles" superbuster/superbuster.sv '
s = s.replace("                end else if (xfer_done) begin\n                    mtcr_q <= 1\x27b0;",
              "                end else if (xfer_done) begin\n                    mtcr_q <= 1\x27b1;")
'

# ---- a Zorro II cycle inside a Zorro III one -----------------------------

mutate "/FCS is not synchronised on the CDAC edge" superbuster/superbuster.sv '
s = s.replace("                else if (cdac_fall) ph <= Z2_S3;", "                else                ph <= Z2_S3;")
'

mutate "/CCS comes out on the falling edge of 7M" superbuster/superbuster.sv '
s = s.replace("                end else if (c7m_rise) begin\n                    ccs_q <= 1\x27b1;",
              "                end else if (c7m_fall) begin\n                    ccs_q <= 1\x27b1;")
'

mutate "a read asserts its strobes at S4, like a write" superbuster/superbuster.sv '
s = s.replace("                    if (rw) ds_q <= DS_Z2;", "                    if (1\x27b0) ds_q <= DS_Z2;")
s = s.replace("                    if (!rw) ds_q <= DS_Z2;", "                    ds_q <= DS_Z2;")
'

mutate "a write asserts its strobes with /CCS, like a read" superbuster/superbuster.sv '
s = s.replace("                    if (rw) ds_q <= DS_Z2;", "                    ds_q <= DS_Z2;")
'

mutate "all four data strobes go out for a Zorro II card" superbuster/superbuster.sv '
s = s.replace("    localparam logic [3:0] DS_Z2 = 4\x27b0011;   // /DS3 and /DS2 low",
              "    localparam logic [3:0] DS_Z2 = 4\x27b0000;")
'

mutate "the wrong two data strobes go out" superbuster/superbuster.sv '
s = s.replace("    localparam logic [3:0] DS_Z2 = 4\x27b0011;   // /DS3 and /DS2 low",
              "    localparam logic [3:0] DS_Z2 = 4\x27b1100;")
'

mutate "DOE arrives with /CCS instead of at S4" superbuster/superbuster.sv '
s = s.replace("                end else if (c7m_rise) begin\n                    ccs_q <= 1\x27b1;",
              "                end else if (c7m_rise) begin\n                    ccs_q <= 1\x27b1;\n                    doe_q <= 1\x27b1;")
'

mutate "the automatic /DTACK ignores XRDY" superbuster/superbuster.sv '
s = s.replace("                    adtack_q <= xrdy;", "                    adtack_q <= 1\x27b1;")
s = s.replace("                    if (c7m_rise) adtack_q <= adtack_q | xrdy;",
              "                    if (c7m_rise) adtack_q <= 1\x27b1;")
'

mutate "the controller never answers for a card" superbuster/superbuster.sv '
s = s.replace("                    adtack_q <= xrdy;", "                    adtack_q <= 1\x27b0;")
s = s.replace("                    if (c7m_rise) adtack_q <= adtack_q | xrdy;",
              "                    if (c7m_rise) adtack_q <= 1\x27b0;")
'

mutate "a card\x27s own /DTACK is ignored" superbuster/superbuster.sv '
s = s.replace("                        end else if (~dtack_n || adtack_q) begin",
              "                        end else if (adtack_q) begin")
'

mutate "the data is latched at the sampling edge" superbuster/superbuster.sv '
s = s.replace("""                        if (taking) begin""",
"""                        if (taking || ~dtack_n || adtack_q) begin""")
'

mutate "/CCS is left asserted after the data is taken" superbuster/superbuster.sv '
s = s.replace("""                            dlatch_q <= 1\x27b1;
                            ccs_q    <= 1\x27b0;""",
"""                            dlatch_q <= 1\x27b1;""")
'

mutate "the data strobes are left asserted" superbuster/superbuster.sv '
s = s.replace("""                            ccs_q    <= 1\x27b0;
                            ds_q     <= 4\x27b1111;""",
"""                            ccs_q    <= 1\x27b0;""")
'

mutate "/DTACK is sampled on the rising edge of 7M" superbuster/superbuster.sv '
s = s.replace("                    if (c7m_fall) begin", "                    if (c7m_rise) begin")
'

# ---- the timeout and the registration ------------------------------------

mutate "a cycle nobody answers runs forever" superbuster/superbuster.sv '
s = s.replace("                if (age == TIMEOUT[$bits(age)-1:0]) berr_q <= 1\x27b1;",
              "                if (1\x27b0) berr_q <= 1\x27b1;")
'

mutate "/BERR is never released" superbuster/superbuster.sv '
s = s.replace("            if (fcs_rise) begin\n                berr_q <= 1\x27b0;",
              "            if (fcs_rise) begin\n                berr_q <= berr_q;")
'

mutate "a registration is a level, as on Zorro II" superbuster/superbuster.sv '
s = s.replace("                if (!br_at_7m[i] && br_prev[i])", "                if (!br_at_7m[i])")
'

mutate "the registration strobe is sampled on the core clock" superbuster/superbuster.sv '
s = s.replace("        if (c7m_rise) begin\n            br_prev  <= br_at_7m;",
              "        if (1\x27b1) begin\n            br_prev  <= br_at_7m;")
'

mutate "registering never comes undone" superbuster/superbuster.sv '
s = s.replace("                    reg_q[i] <= ~reg_q[i];", "                    reg_q[i] <= 1\x27b1;")
'

mutate "a timed-out cycle leaves its master registered" superbuster/superbuster.sv '
s = s.replace("        if (berr_q && fcs_rise)\n            reg_q[grant_q] <= 1\x27b0;",
              "        if (1\x27b0)\n            reg_q[grant_q] <= 1\x27b0;")
'

mutate "the unregistering loses a race with the 7M edge" superbuster/superbuster.sv '
s = s.replace("""        end

        // A timed-out cycle unregisters its master, and this is NOT in""",
"""        end else

        // A timed-out cycle unregisters its master, and this is NOT in""")
'

mutate "the grant never moves" superbuster/superbuster.sv '
s = s.replace("                    if (reg_q[i]) grant_q <= i;", "                    if (1\x27b0) grant_q <= i;")
'

mutate "the grant moves in the middle of a cycle" superbuster/superbuster.sv '
s = s.replace("            if (fcs_n && lock_n) begin\n                for (int k = SLOTS; k > 0; k--) begin",
              "            if (1\x27b1) begin\n                for (int k = SLOTS; k > 0; k--) begin")
'

# ---- the Zorro II strobe and the buffers ---------------------------------

mutate "the direction is inverted" superbuster/superbuster.sv '
s = s.replace("    assign ddir = rw;", "    assign ddir = ~rw;")
'

mutate "/WAIT is ignored and the cycle starts anyway" superbuster/superbuster.sv '
s = s.replace("                end else if (fcs_fall && wait_n) begin", "                end else if (fcs_fall) begin")
'

mutate "/WAIT is read the wrong way round" superbuster/superbuster.sv '
s = s.replace("                end else if (fcs_fall && wait_n) begin", "                end else if (fcs_fall && ~wait_n) begin")
'

mutate "/LOCK does not hold the grant" superbuster/superbuster.sv '
s = s.replace("            if (fcs_n && lock_n) begin", "            if (fcs_n) begin")
'

mutate "/LOCK is read the wrong way round" superbuster/superbuster.sv '
s = s.replace("            if (fcs_n && lock_n) begin", "            if (fcs_n && ~lock_n) begin")
'

mutate "the cache inhibit is not latched for the cycle" superbuster/superbuster.sv '
s = s.replace("    assign cache_inhibit = cinh_q;", "    assign cache_inhibit = ~ciin_n;")
'

mutate "the cache inhibit never clears" superbuster/superbuster.sv '
s = s.replace("        else if (fcs_rise)   cinh_q <= 1\x27b0;   // the cycle is over", "")
'

mutate "the cache inhibit is never set" superbuster/superbuster.sv '
s = s.replace("        else if (~ciin_n)    cinh_q <= 1\x27b1;", "")
'

mutate "both data buffers come on for a Zorro II cycle" superbuster/superbuster.sv '
s = s.replace("    assign dboe1_n = ~(doe & z3_cycle);", "    assign dboe1_n = ~doe;")
'

mutate "the high address group comes on for a Zorro II cycle" superbuster/superbuster.sv '
s = s.replace("    assign aboe2_n = ~(addr_driven & z3_cycle);", "    assign aboe2_n = ~addr_driven;")
'

mutate "/DB16 is asserted for a Zorro III cycle" superbuster/superbuster.sv '
s = s.replace("    assign db16_n  = ~(~fcs_n & ~z3_cycle);", "    assign db16_n  = ~(~fcs_n & z3_cycle);")
'

mutate "/DB16 is asserted with no cycle at all" superbuster/superbuster.sv '
s = s.replace("    assign db16_n  = ~(~fcs_n & ~z3_cycle);", "    assign db16_n  = z3_cycle;")
'

mutate "the data buffers follow the address phase" superbuster/superbuster.sv '
s = s.replace("    assign dboe0_n = ~doe;", "    assign dboe0_n = ~addr_driven;")
'

mutate "the address buffers follow the data phase" superbuster/superbuster.sv '
s = s.replace("    assign aboe0_n = ~addr_driven;", "    assign aboe0_n = ~doe;")
'

mutate "the address buffers ignore the Zorro II hold" superbuster/superbuster.sv '
s = s.replace("    wire addr_driven = addr_latch | addr_hold;", "    wire addr_driven = addr_latch;")
'

mutate "/D2P ignores who is master" superbuster/superbuster.sv '
s = s.replace("    wire to_processor = cpu_master ? rw : ~rw;", "    wire to_processor = rw;")
'

mutate "/D2P points the wrong way" superbuster/superbuster.sv '
s = s.replace("    assign d2p_n = ~to_processor;", "    assign d2p_n = to_processor;")
'

mutate "DBLT latches at the wrong moment" superbuster/superbuster.sv '
s = s.replace("    assign dblt = data_latch;", "    assign dblt = ~data_latch;")
'

# THE BUG THIS BLOCK WAS WRITTEN WITH, reinjected: latching the poll
# every clock means the cards releasing /SLAVEn overwrites the
# answers, so a cycle a card had claimed is autovectored.
mutate "the poll is latched after the cards let go" superbuster/superbuster.sv '
s = s.replace("                    ivec_answers <= ivec_answers | answering;",
              "                    ivec_answers <= answering;")
s = s.replace("                if (ivec_cnt < 4\x27d2) begin", "                if (1\x27b1) begin")
'

mutate "the vector phase is entered with nobody answering" superbuster/superbuster.sv '
s = s.replace("                        ph <= (|ivec_answers) ? P_IVEC : P_IDLE;",
              "                        ph <= P_IVEC;")
'

mutate "an answered poll is autovectored anyway" superbuster/superbuster.sv '
s = s.replace("                        ph <= (|ivec_answers) ? P_IVEC : P_IDLE;",
              "                        ph <= P_IDLE;")
'

mutate "/MTCR is never negated for the poll" superbuster/superbuster.sv '
s = s.replace("                    mtcr_q <= 1\x27b0;\n                    if (ivec_cnt >= 4\x27d3)",
              "                    if (ivec_cnt >= 4\x27d3)")
'

mutate "the HIGHEST answering slot is picked" superbuster/superbuster.sv '
s = s.replace("        for (int i = SLOTS - 1; i >= 0; i--)",
              "        for (int i = 0; i < SLOTS; i++)")
'

mutate "every answering slot is driven back" superbuster/superbuster.sv '
s = s.replace("    assign slave_oe    = (ph == P_IVEC) ? ivec_pick : \x270;",
              "    assign slave_oe    = (ph == P_IVEC) ? ivec_answers : \x270;")
'

mutate "/SLAVEn is driven back outside the vector phase" superbuster/superbuster.sv '
s = s.replace("    assign slave_oe    = (ph == P_IVEC) ? ivec_pick : \x270;",
              "    assign slave_oe    = ivec_pick;")
'

mutate "/DS0 is asserted for every cycle" superbuster/superbuster.sv '
s = s.replace("    assign ds0_n = ~(ph == P_IVEC);", "    assign ds0_n = ~(ph != P_IDLE);")
'

mutate "an interrupt cycle latches an address it does not have" superbuster/superbuster.sv '
s = s.replace("                    latch_q      <= 1\x27b0;   // no address to latch",
              "                    latch_q      <= 1\x27b1;")
'

mutate "an interrupt cycle is run as an ordinary one" superbuster/superbuster.sv '
s = s.replace("                if (fcs_fall && wait_n && ivec_cycle) begin",
              "                if (1\x27b0) begin")
'

mutate "the vector phase never ends" superbuster/superbuster.sv '
s = s.replace("                if (!dtack_n || ivec_cnt >= 4\x27d12) begin",
              "                if (1\x27b0) begin")
'

mut_summary
