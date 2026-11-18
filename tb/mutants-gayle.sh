#!/usr/bin/env bash
# mutants-gayle.sh - Gayle.
#
# The two that matter are the serially-read ID register (software
# identifies the chip by it, so a constant means no hard disk is found)
# and the interrupt register's INVERTED clear -- write a zero to clear,
# a one to leave alone, which is the opposite of every other register in
# the machine.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=gayle
MUT_TB=tb/tb_gayle.cpp
MUT_SRC="gayle/gayle.sv"
MUT_INC="common gayle"
trap mut_cleanup EXIT
mut_init

mutate "the ID register returns a constant" gayle/gayle.sv '
s = s.replace("    wire id_bit = ~id_cnt[1] | id_cnt[0];   // 1, 1, 0, 1",
              "    wire id_bit = 1\x27b1;")
'

mutate "the ID sequence is 1,0,1,1" gayle/gayle.sv '
s = s.replace("    wire id_bit = ~id_cnt[1] | id_cnt[0];   // 1, 1, 0, 1",
              "    wire id_bit = ~id_cnt[0] | id_cnt[1];")
'

mutate "a write does not restart the ID sequence" gayle/gayle.sv '
s = s.replace("""            if (!rw)
                id_cnt <= 2\x27d0;          // a write restarts it
            else""",
"""            if (1\x27b0)
                id_cnt <= 2\x27d0;
            else""")
'

mutate "the ID register does not advance" gayle/gayle.sv '
s = s.replace("                id_cnt <= id_cnt + 2\x27d0 + 2\x27d1;", "                id_cnt <= id_cnt;")
s = s.replace("                id_cnt <= id_cnt + 2\x27d1;", "                id_cnt <= id_cnt;")
'

mutate "the interrupt clear is the usual way round" gayle/gayle.sv '
s = s.replace("        else if (sel_intreq && !rw && !din[15])",
              "        else if (sel_intreq && !rw && din[15])")
'

mutate "any write to the interrupt register clears it" gayle/gayle.sv '
s = s.replace("        else if (sel_intreq && !rw && !din[15])",
              "        else if (sel_intreq && !rw)")
'

mutate "the drive interrupt is not latched" gayle/gayle.sv '
s = s.replace("""        else if (ide_intrq)
            intreq <= 1\x27b1;""", """        else if (1\x27b0)
            intreq <= 1\x27b1;""")
'

mutate "the interrupt enable is ignored" gayle/gayle.sv '
s = s.replace("    assign int2_pull = intreq & intena;", "    assign int2_pull = intreq;")
'

mutate "the enable clears the request as well" gayle/gayle.sv '
s = s.replace("""        else if (sel_intena && !rw)
            intena <= din[15];""",
"""        else if (sel_intena && !rw)
            intena <= din[15];
        else if (1\x27b0)
            intena <= 1\x27b0;""")
s = s.replace("""        else if (ide_intrq)
            intreq <= 1\x27b1;""",
"""        else if (sel_intena && !rw && !din[15])
            intreq <= 1\x27b0;
        else if (ide_intrq)
            intreq <= 1\x27b1;""")
'

mutate "CS1 and CS2 swapped" gayle/gayle.sv '
s = s.replace("""    wire ide_cs2    = ide_region & da_page[0];      // pages 1 and 3
    wire ide_cs1    = ide_region & ~da_page[0];     // pages 0 and 2""",
"""    wire ide_cs2    = ide_region & ~da_page[0];
    wire ide_cs1    = ide_region & da_page[0];""")
'

mutate "the 8-bit speed region is the wrong pages" gayle/gayle.sv '
s = s.replace("    assign ide_slow  = da_page[1];                  // pages 2 and 3",
              "    assign ide_slow  = da_page[0];")
'

mutate "the IDE region extends into the reserved pages" gayle/gayle.sv '
s = s.replace("    wire ide_region = in_da & (da_page < 4\x27d4);",
              "    wire ide_region = in_da & (da_page < 4\x27d8);")
'

mutate "the ATA register comes from the wrong address bits" gayle/gayle.sv '
s = s.replace("    assign ide_reg   = addr[4:2];", "    assign ide_reg   = addr[3:1];")
'

mutate "ROM is writable" gayle/gayle.sv '
s = s.replace("    assign rome_n = ~(rom_range & acc & rw);        // ROM is read-only",
              "    assign rome_n = ~(rom_range & acc);")
'

mutate "OVL does not map ROM over address 0" gayle/gayle.sv '
s = s.replace("    wire rom_ovl = ovl & bank0;", "    wire rom_ovl = 1\x27b0;")
'

mutate "OVL does not suppress chip RAM" gayle/gayle.sv '
s = s.replace("    wire ram_range = bank0 & ~ovl;", "    wire ram_range = bank0;")
'

# NOT MUTATED. Gayle cannot acknowledge a CIA cycle because the CIA
# range is not in `mine` -- excluding the range IS the exclusion, so a
# second /VPA guard would be unreachable. The behaviour IS covered, by
# "but a CIA cycle is left to the 68000" in the testbench.

mutate "the card-present bit is the wrong one" gayle/gayle.sv '
s = s.replace("            dout    = {intreq, cc_present, cc_status, 8\x27h00};",
              "            dout    = {intreq, 1\x27b0, cc_status, 8\x27h00};")
'

# ---- the port size the A1200 answers with ------------------------------------

mutate "everything is a 16-bit port" gayle/gayle.sv '
s = s.replace("        if (sel_cs || sel_intreq || sel_intena || sel_cfg || sel_id)\n            size = SZ_8;",
              "        if (1\x27b0)\n            size = SZ_8;")
'

mutate "everything is an 8-bit port" gayle/gayle.sv '
s = s.replace("        else if (ram_range || rom_range || ide_region || reg_range)\n            size = SZ_16;",
              "        else if (ram_range || rom_range || ide_region || reg_range)\n            size = SZ_8;")
'

mutate "the register range is tested before the ID register" gayle/gayle.sv '
s = s.replace("""        if (sel_cs || sel_intreq || sel_intena || sel_cfg || sel_id)
            size = SZ_8;
        else if (ram_range || rom_range || ide_region || reg_range)
            size = SZ_16;""",
"""        if (ram_range || rom_range || ide_region || reg_range)
            size = SZ_16;
        else if (sel_cs || sel_intreq || sel_intena || sel_cfg || sel_id)
            size = SZ_8;""")
'

mutate "the port size is answered with no cycle in progress" gayle/gayle.sv '
s = s.replace("    assign dsack_n = (CPU32 != 0) && acc ? size : SZ_NONE;",
              "    assign dsack_n = (CPU32 != 0) ? size : SZ_NONE;")
'

mutate "the A1200 build drives /DTACK as well" gayle/gayle.sv '
s = s.replace("    assign dtack_pull = (CPU32 == 0) & acc & mine;",
              "    assign dtack_pull = acc & mine;")
'

mutate "the two size codes are swapped" gayle/gayle.sv '
s = s.replace("    localparam logic [1:0] SZ_8  = 2\x27b10;   // {DSACK1, DSACK0}\n    localparam logic [1:0] SZ_16 = 2\x27b01;",
              "    localparam logic [1:0] SZ_8  = 2\x27b01;   // {DSACK1, DSACK0}\n    localparam logic [1:0] SZ_16 = 2\x27b10;")
'

mutate "the I/O strobes swap" gayle/gayle.sv '
s = s.replace("""    assign iord_n = ~(io_cycle &  rw);
    assign iowr_n = ~(io_cycle & ~rw);""",
"""    assign iord_n = ~(io_cycle & ~rw);
    assign iowr_n = ~(io_cycle &  rw);""")
'

mutate "both I/O strobes are asserted at once" gayle/gayle.sv '
s = s.replace("""    assign iord_n = ~(io_cycle &  rw);
    assign iowr_n = ~(io_cycle & ~rw);""",
"""    assign iord_n = ~io_cycle;
    assign iowr_n = ~io_cycle;""")
'

mutate "an I/O strobe does not wait for the data phase" gayle/gayle.sv '
s = s.replace("    wire io_cycle = acc & ~ds_n & (ide_region | cc_io);",
              "    wire io_cycle = acc & (ide_region | cc_io);")
'

mutate "every cycle is an I/O cycle" gayle/gayle.sv '
s = s.replace("    wire io_cycle = acc & ~ds_n & (ide_region | cc_io);",
              "    wire io_cycle = acc & ~ds_n;")
'

mutate "the card slot shares no strobes with the drive" gayle/gayle.sv '
s = s.replace("    wire io_cycle = acc & ~ds_n & (ide_region | cc_io);",
              "    wire io_cycle = acc & ~ds_n & ide_region;")
'

mutate "the drive shares no strobes with the card slot" gayle/gayle.sv '
s = s.replace("    wire io_cycle = acc & ~ds_n & (ide_region | cc_io);",
              "    wire io_cycle = acc & ~ds_n & cc_io;")
'

mutate "the card status bits are dropped from the register" gayle/gayle.sv '
s = s.replace("            dout    = {intreq, cc_present, cc_status, 8'"'"'h00};",
              "            dout    = {intreq, cc_present, 6'"'"'b000000, 8'"'"'h00};")
'

mut_summary
