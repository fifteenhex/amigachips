#!/usr/bin/env bash
# mutants-paula-int.sh - put each of the interrupt controller's
# plausible bugs back and check that tb_paula_int fails.
#
#     tb/mutants-paula-int.sh
#
# This block is the whole machine's interrupt system, so the mutations
# are mostly about precedence and about the two behaviours software
# actually depends on: that INTEN gates the pins rather than the
# latching, and that a level-held source cannot be cleared while it is
# still asserted.
#
# See tb/mutate-lib.sh for why this exists at all.
#
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh

MUT_TOP=paula_int
MUT_TB=tb/tb_paula_int.cpp
MUT_SRC="paula8364/paula_int.sv"
MUT_INC="common paula8364"

trap mut_cleanup EXIT
mut_init

# ---- priority ----------------------------------------------------------

mutate "audio and serial priority groups swapped" paula8364/paula_int.sv '
s = s.replace("""        if (|pending[10:7])  level = 3\x27d4;   // AUD0..AUD3
        if (|pending[12:11]) level = 3\x27d5;   // RBF, DSKSYN""",
"""        if (|pending[10:7])  level = 3\x27d5;   // AUD0..AUD3
        if (|pending[12:11]) level = 3\x27d4;   // RBF, DSKSYN""")
'

mutate "PORTS at level 3 instead of 2" paula8364/paula_int.sv '
s = s.replace("if ( pending[3])     level = 3\x27d2;", "if ( pending[3])     level = 3\x27d3;")
'

mutate "EXTER group one bit too narrow" paula8364/paula_int.sv '
s = s.replace("if (|pending[14:13]) level = 3\x27d6;", "if ( pending[14])    level = 3\x27d6;")
'

mutate "BLIT left out of level 3" paula8364/paula_int.sv '
s = s.replace("if (|pending[6:4])   level = 3\x27d3;", "if (|pending[5:4])   level = 3\x27d3;")
'

# Lowest-wins instead of highest-wins: reverse the order of the tests.
mutate "priority order reversed, lowest level wins" paula8364/paula_int.sv '
s = s.replace("""        if (|pending[2:0])   level = 3\x27d1;   // TBE, DSKBLK, SOFT
        if ( pending[3])     level = 3\x27d2;   // PORTS
        if (|pending[6:4])   level = 3\x27d3;   // COPER, VERTB, BLIT
        if (|pending[10:7])  level = 3\x27d4;   // AUD0..AUD3
        if (|pending[12:11]) level = 3\x27d5;   // RBF, DSKSYN
        if (|pending[14:13]) level = 3\x27d6;   // EXTER, and bit 14""",
"""        if (|pending[14:13]) level = 3\x27d6;
        if (|pending[12:11]) level = 3\x27d5;
        if (|pending[10:7])  level = 3\x27d4;
        if (|pending[6:4])   level = 3\x27d3;
        if ( pending[3])     level = 3\x27d2;
        if (|pending[2:0])   level = 3\x27d1;""")
'

mutate "/IPL not inverted" paula8364/paula_int.sv '
s = s.replace("ipl_n <= ~level;", "ipl_n <= level;")
'

# ---- the master enable --------------------------------------------------

mutate "INTEN gates the request register, not the output" paula8364/paula_int.sv '
s = s.replace("            intreq <= after_write | sources;",
              "            intreq <= intena[14] ? (after_write | sources) : 15\x27d0;")
'

mutate "INTEN ignored entirely" paula8364/paula_int.sv '
s = s.replace("wire [15-1:0] pending = intena[14] ? (intreq & intena) : 15\x27d0;",
              "wire [15-1:0] pending = intreq & intena;")
s = s.replace("wire [14:0] pending = intena[14] ? (intreq & intena) : 15\x27d0;",
              "wire [14:0] pending = intreq & intena;")
'

mutate "the per-bit mask ignored" paula8364/paula_int.sv '
s = s.replace("wire [14:0] pending = intena[14] ? (intreq & intena) : 15\x27d0;",
              "wire [14:0] pending = intena[14] ? intreq : 15\x27d0;")
'

# ---- SET/CLR ------------------------------------------------------------

mutate "INTENA write replaces instead of set/clear" paula8364/paula_int.sv '
s = s.replace("""            if (din[15])
                intena <= intena |  din[14:0];
            else
                intena <= intena & ~din[14:0];""",
"""            intena <= din[14:0];""")
'

mutate "INTREQ SET and CLR inverted" paula8364/paula_int.sv '
s = s.replace("""            if (din[15])
                after_write = intreq |  din[14:0];
            else
                after_write = intreq & ~din[14:0];""",
"""            if (din[15])
                after_write = intreq & ~din[14:0];
            else
                after_write = intreq |  din[14:0];""")
'

# ---- the sources ---------------------------------------------------------

# The ordering bug: sources OR'd in BEFORE the write is applied means a
# clearing write wins over a still-asserted level source, so software
# can clear PORTS while CIA-A still holds its /IRQ.
mutate "a clearing write beats a held level source" paula8364/paula_int.sv '
s = s.replace("            intreq <= after_write | sources;",
              "            intreq <= after_write;")
'

mutate "EXTER wired to CIA-A instead of CIA-B" paula8364/paula_int.sv '
s = s.replace("""        int6,        // 13  EXTER   level""",
"""        int2,        // 13  EXTER   level""")
'

mutate "two audio channels share a bit" paula8364/paula_int.sv '
s = s.replace("""        aud[2],      //  9""", """        aud[3],      //  9""")
'

mutate "SOFT driven by hardware" paula8364/paula_int.sv '
s = s.replace("""        1\x27b0,        //  2  SOFT    software only""",
"""        vbl,         //  2  SOFT    software only""")
'

# ---- reads ----------------------------------------------------------------

mutate "INTENAR and INTREQR read each other" paula8364/paula_int.sv '
s = s.replace("""        if (sel_intenar)
            dout = {1\x27b0, intena};
        else if (sel_intreqr)
            dout = {1\x27b0, intreq};""",
"""        if (sel_intenar)
            dout = {1\x27b0, intreq};
        else if (sel_intreqr)
            dout = {1\x27b0, intena};""")
'

mutate "bit 15 reads back from the register" paula8364/paula_int.sv '
s = s.replace("            dout = {1\x27b0, intena};", "            dout = {1\x27b1, intena};")
'

mutate "the write-only addresses also read" paula8364/paula_int.sv '
s = s.replace("""        else
            dout = 16\x27h0000;""",
"""        else if (sel_intena)
            dout = {1\x27b0, intena};
        else
            dout = 16\x27h0000;""")
'

mutate "the RBF mirror reports the wrong bit" paula8364/paula_int.sv '
s = s.replace("assign rbf_mirror  = intreq[11];", "assign rbf_mirror  = intreq[12];")
'

mutate "audio pending bits taken from the wrong place" paula8364/paula_int.sv '
s = s.replace("assign aud_pending = intreq[10:7];", "assign aud_pending = intreq[11:8];")
'

mut_summary
