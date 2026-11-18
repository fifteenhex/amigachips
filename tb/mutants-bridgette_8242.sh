#!/usr/bin/env bash
# mutants-bridgette_8242.sh - Bridgette as the package says it is.
#
# The chip is a switch matrix, so every mutation here is "route it
# somewhere else" -- swap the halves, swap the directions, forget who
# owns the chip bus, make a latch transparent. The last of those is the
# one worth having: a transparent path passes every routing check and
# only fails when the source changes under the hold.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=bridgette_8242
MUT_TB=tb/tb_bridgette_8242.cpp
MUT_SRC="bridgette/bridgette_8242.sv"
MUT_INC="bridgette"
trap mut_cleanup EXIT
mut_init

mutate "the chip-side latch is transparent" bridgette/bridgette_8242.sv '
s = s.replace("    wire [31:0] from_c = clatch_n ? held_c : cd_in;",
              "    wire [31:0] from_c = cd_in;")
'

mutate "the chip-side latch never opens" bridgette/bridgette_8242.sv '
s = s.replace("    wire [31:0] from_c = clatch_n ? held_c : cd_in;",
              "    wire [31:0] from_c = held_c;")
'

mutate "the chip-side latch captures on the wrong edge" bridgette/bridgette_8242.sv '
s = s.replace("    always_ff @(posedge clatch_n)", "    always_ff @(negedge clatch_n)")
'

mutate "the expansion latch is transparent" bridgette/bridgette_8242.sv '
s = s.replace("    wire [15:0] from_x = held_x;", "    wire [15:0] from_x = xd_in;")
'

mutate "XSTORED records the wrong direction" bridgette/bridgette_8242.sv '
s = s.replace("        stored_q <= xdir;", "        stored_q <= ~xdir;")
'

mutate "the expansion enables select the wrong half" bridgette/bridgette_8242.sv '
s = s.replace("    assign xd_out = ~xoeh_n ? near[31:16] : near[15:0];",
              "    assign xd_out = ~xoeh_n ? near[15:0] : near[31:16];")
'

mutate "both expansion enables at once give the low half" bridgette/bridgette_8242.sv '
s = s.replace("    assign xd_out = ~xoeh_n ? near[31:16] : near[15:0];",
              "    assign xd_out = ~xoel_n ? near[15:0] : near[31:16];")
'

mutate "the expansion bus is driven in both directions" bridgette/bridgette_8242.sv '
s = s.replace("    assign xd_oe  = ~xdir & (~xoel_n | ~xoeh_n);",
              "    assign xd_oe  = (~xoel_n | ~xoeh_n);")
'

mutate "the expansion bus is driven with neither enable" bridgette/bridgette_8242.sv '
s = s.replace("    assign xd_oe  = ~xdir & (~xoel_n | ~xoeh_n);",
              "    assign xd_oe  = ~xdir;")
'

mutate "the expansion bus needs BOTH enables to be driven" bridgette/bridgette_8242.sv '
s = s.replace("    assign xd_oe  = ~xdir & (~xoel_n | ~xoeh_n);",
              "    assign xd_oe  = ~xdir & (~xoel_n & ~xoeh_n);")
'

mutate "the chip bus is driven when it is the source" bridgette/bridgette_8242.sv '
s = s.replace("""    assign cd_oe[0] = ~coel_n & ~chip_src;
    assign cd_oe[1] = ~coeh_n & ~chip_src;""",
"""    assign cd_oe[0] = ~coel_n & chip_src;
    assign cd_oe[1] = ~coeh_n & chip_src;""")
'

mutate "the chip bus halves ignore their enables" bridgette/bridgette_8242.sv '
s = s.replace("""    assign cd_oe[0] = ~coel_n & ~chip_src;
    assign cd_oe[1] = ~coeh_n & ~chip_src;""",
"""    assign cd_oe[0] = ~chip_src;
    assign cd_oe[1] = ~chip_src;""")
'

mutate "the chip bus halves swap their enables" bridgette/bridgette_8242.sv '
s = s.replace("""    assign cd_oe[0] = ~coel_n & ~chip_src;
    assign cd_oe[1] = ~coeh_n & ~chip_src;""",
"""    assign cd_oe[0] = ~coeh_n & ~chip_src;
    assign cd_oe[1] = ~coel_n & ~chip_src;""")
'

mutate "PD is driven while Alice owns the chip bus" bridgette/bridgette_8242.sv '
s = s.replace("""    assign pd_oe[0] = ~alice & ((~coel_n & chip_src) | (~xoel_n & xdir));
    assign pd_oe[1] = ~alice & ((~coeh_n & chip_src) | (~xoeh_n & xdir));""",
"""    assign pd_oe[0] = (~coel_n & chip_src) | (~xoel_n & xdir);
    assign pd_oe[1] = (~coeh_n & chip_src) | (~xoeh_n & xdir);""")
'

mutate "PD is driven when it is itself the source" bridgette/bridgette_8242.sv '
s = s.replace("""    assign pd_oe[0] = ~alice & ((~coel_n & chip_src) | (~xoel_n & xdir));
    assign pd_oe[1] = ~alice & ((~coeh_n & chip_src) | (~xoeh_n & xdir));""",
"""    assign pd_oe[0] = ~alice & (~coel_n | (~xoel_n & xdir));
    assign pd_oe[1] = ~alice & (~coeh_n | (~xoeh_n & xdir));""")
'

mutate "PD is driven as a whole rather than per half" bridgette/bridgette_8242.sv '
s = s.replace("""    assign pd_oe[0] = ~alice & ((~coel_n & chip_src) | (~xoel_n & xdir));
    assign pd_oe[1] = ~alice & ((~coeh_n & chip_src) | (~xoeh_n & xdir));""",
"""    wire pd_any = ~alice & (((~coel_n | ~coeh_n) & chip_src)
                            | ((~xoel_n | ~xoeh_n) & xdir));
    assign pd_oe[0] = pd_any;
    assign pd_oe[1] = pd_any;""")
'

mutate "the expansion half reaches the wrong half of PD" bridgette/bridgette_8242.sv '
s = s.replace("""    assign pd_out[15:0]  = (~xoel_n & xdir) ? from_x : from_c[15:0];
    assign pd_out[31:16] = (~xoeh_n & xdir) ? from_x : from_c[31:16];""",
"""    assign pd_out[15:0]  = (~xoeh_n & xdir) ? from_x : from_c[15:0];
    assign pd_out[31:16] = (~xoel_n & xdir) ? from_x : from_c[31:16];""")
'

mutate "the chip side wins over the expansion side on PD" bridgette/bridgette_8242.sv '
s = s.replace("""    assign pd_out[15:0]  = (~xoel_n & xdir) ? from_x : from_c[15:0];
    assign pd_out[31:16] = (~xoeh_n & xdir) ? from_x : from_c[31:16];""",
"""    assign pd_out[15:0]  = from_c[15:0];
    assign pd_out[31:16] = from_c[31:16];""")
'

mutate "/CBR is ignored: CDIR always says the direction" bridgette/bridgette_8242.sv '
s = s.replace("    wire chip_src = alice ? cbr_dir : cdir;",
              "    wire chip_src = cdir;")
'

mutate "CBR_DIR always says the direction" bridgette/bridgette_8242.sv '
s = s.replace("    wire chip_src = alice ? cbr_dir : cdir;",
              "    wire chip_src = cbr_dir;")
'

mutate "the expansion side talks to PD even while Alice has the bus" bridgette/bridgette_8242.sv '
s = s.replace("    wire [31:0] near = alice ? from_c : pd_in;",
              "    wire [31:0] near = pd_in;")
'

mutate "the expansion side always talks to the chip bus" bridgette/bridgette_8242.sv '
s = s.replace("    wire [31:0] near = alice ? from_c : pd_in;",
              "    wire [31:0] near = from_c;")
'

mutate "the chip bus gets PD even while Alice has the bus" bridgette/bridgette_8242.sv '
s = s.replace("    assign cd_out = alice ? {from_x, from_x} : pd_in;",
              "    assign cd_out = pd_in;")
'

mutate "the chip bus always gets the expansion half" bridgette/bridgette_8242.sv '
s = s.replace("    assign cd_out = alice ? {from_x, from_x} : pd_in;",
              "    assign cd_out = {from_x, from_x};")
'

mutate "/CBR is read the wrong way round" bridgette/bridgette_8242.sv '
s = s.replace("    wire alice    = ~cbr_n;", "    wire alice    = cbr_n;")
'

mut_summary
