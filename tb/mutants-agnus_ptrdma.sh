#!/usr/bin/env bash
# mutants-agnus_ptrdma.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_ptrdma
MUT_TB=tb/tb_agnus_ptrdma.cpp
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
MUT_SRC="agnus8367/agnus_ptrdma.sv"
mut_init

mutate "AUDxLC is used as the pointer itself" agnus8367/agnus_ptrdma.sv '
s = s.replace("        assign aud_addr[20*n +: 20] = ptr;", "        assign aud_addr[20*n +: 20] = lc;")
'

mutate "an audio reload does nothing" agnus8367/agnus_ptrdma.sv '
s = s.replace("ptr <= aud_reload[n] ? (armed ? lc_on : lc) : ptr + 20\x27d1;", "ptr <= ptr + 20\x27d1;")
'

mutate "a reload reloads every channel" agnus8367/agnus_ptrdma.sv '
s = s.replace("ptr <= aud_reload[n] ? (armed ? lc_on : lc) : ptr + 20\x27d1;", "ptr <= (|aud_reload) ? lc : ptr + 20\x27d1;")
'

mutate "the reload is applied before the slot fetches (a click a loop)" agnus8367/agnus_ptrdma.sv '
s = s.replace("""            else if (aud_ack[n])
                ptr <= aud_reload[n] ? (armed ? lc_on : lc) : ptr + 20\x27d1;""",
"""            else if (aud_reload[n])
                ptr <= lc;
            else if (aud_ack[n])
                ptr <= ptr + 20\x27d1;""")
'

mutate "an audio grant advances every channel" agnus8367/agnus_ptrdma.sv '
s = s.replace("            else if (aud_ack[n])", "            else if (|aud_ack)")
'

mutate "writing AUDxLC moves the working pointer too" agnus8367/agnus_ptrdma.sv '
s = s.replace("""            if (rst)
                ptr <= \x27""" + chr(48) + """;
            else if (aud_ack[n])""",
"""            if (rst)
                ptr <= \x27""" + chr(48) + """;
            else if (wr_lo)
                ptr[15:1] <= din[15:1];
            else if (aud_ack[n])""")
'

mutate "all audio channels share one location register" agnus8367/agnus_ptrdma.sv '
s = s.replace("        wire wr_hi = we & (addr == A_AUD0LC[8:1] + 8\x27(8 * n));",
              "        wire wr_hi = we & (addr == A_AUD0LC[8:1]);")
s = s.replace("        wire wr_lo = we & (addr == A_AUD0LC[8:1] + 8\x27(8 * n + 1));",
              "        wire wr_lo = we & (addr == A_AUD0LC[8:1] + 8\x27d1);")
'

mutate "all sprites share one pointer" agnus8367/agnus_ptrdma.sv '
s = s.replace("        wire wr_hi = we & (addr == A_SPR0PT[8:1] + 8\x27(2 * n));",
              "        wire wr_hi = we & (addr == A_SPR0PT[8:1]);")
s = s.replace("        wire wr_lo = we & (addr == A_SPR0PT[8:1] + 8\x27(2 * n + 1));",
              "        wire wr_lo = we & (addr == A_SPR0PT[8:1] + 8\x27d1);")
'

mutate "a sprite grant advances every sprite" agnus8367/agnus_ptrdma.sv '
s = s.replace("            else if (spr_ack[n])", "            else if (|spr_ack)")
'

mutate "the disk pointer does not advance" agnus8367/agnus_ptrdma.sv '
s = s.replace("        else if (dsk_ack)\n            dskpt <= dskpt + 20\x27d1;",
              "        else if (1\x27b0)\n            dskpt <= dskpt + 20\x27d1;")
'

mutate "the pointer high word is dropped" agnus8367/agnus_ptrdma.sv '
s = s.replace("            dskpt[20:16] <= din[4:0];", "            dskpt[20:16] <= 5\x27d0;")
'
mut_summary
