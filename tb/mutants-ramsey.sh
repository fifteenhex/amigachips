#!/usr/bin/env bash
# mutants-ramsey.sh - Ramsey, the DRAM controller.
#
# Refresh is not optional: DRAM forgets. And the version register is
# load-bearing -- page mode is broken on a RAMSEY-04 and crashes an
# A4000, so tools read the version to decide whether to enable it.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=ramsey
MUT_TB=tb/tb_ramsey.cpp
MUT_SRC="ramsey/ramsey.sv"
MUT_INC="common ramsey"
trap mut_cleanup EXIT
mut_init

mutate "refresh never happens" ramsey/ramsey.sv '
s = s.replace("                if (ref_pending && !refresh_off) begin\n                    // Refresh first.",
              "                if (1\x27b0) begin\n                    // Refresh first.")
'

mutate "the refresh rate field is ignored" ramsey/ramsey.sv '
s = s.replace("""    wire [RW_-1:0] ref_top =
        (refrate == 2\x27d0) ? RW_\x27(REFRESH_0) :
        (refrate == 2\x27d1) ? RW_\x27(REFRESH_1) :
        (refrate == 2\x27d2) ? RW_\x27(REFRESH_2) : RW_\x27(0);""",
"""    wire [RW_-1:0] ref_top = RW_\x27(REFRESH_0);""")
'

mutate "rate 3 refreshes instead of disabling" ramsey/ramsey.sv '
s = s.replace("    wire refresh_off = (refrate == 2\x27d3);", "    wire refresh_off = 1\x27b0;")
'

mutate "refresh is always off" ramsey/ramsey.sv '
s = s.replace("    wire refresh_off = (refrate == 2\x27d3);", "    wire refresh_off = 1\x27b1;")
'

mutate "an access outranks a pending refresh" ramsey/ramsey.sv '
s = s.replace("""                if (ref_pending && !refresh_off) begin
                    // Refresh first. Memory contents beat latency.
                    state       <= ST_REFRESH;
                    refresh_cyc <= 1\x27b1;
                    ras_n       <= 1\x27b0;
                end else if (mem_req) begin""",
"""                if (mem_req) begin
                    dram_addr <= row_addr;
                    open_row  <= row_addr;
                    page_cnt  <= \x27""" + chr(48) + """;
                    state     <= ST_ROW;
                end else if (ref_pending && !refresh_off) begin
                    state       <= ST_REFRESH;
                    refresh_cyc <= 1\x27b1;
                    ras_n       <= 1\x27b0;
                end else if (1\x27b0) begin""")
'

mutate "the version register reports a RAMSEY-04" ramsey/ramsey.sv '
s = s.replace("    parameter logic [7:0] VERSION = 8\x27h0F,", "    parameter logic [7:0] VERSION = 8\x27h0D,")
'

mutate "the version register is writable" ramsey/ramsey.sv '
s = s.replace("""        else if (sel_ctrl && !rw)
            ctrl <= din;""",
"""        else if ((sel_ctrl || sel_vers) && !rw)
            ctrl <= din;""")
s = s.replace("            dout    = VERSION;", "            dout    = ctrl;")
'

mutate "the control and version registers are the same address" ramsey/ramsey.sv '
s = s.replace("    wire sel_vers = acc & (addr == A_VERS);", "    wire sel_vers = acc & (addr == A_CTRL);")
'

mutate "the row and column halves are swapped" ramsey/ramsey.sv '
s = s.replace("""    wire [10:0] col_addr = ramwidth ? mem_addr[12:2]
                                    : {1\x27b0, mem_addr[11:2]};
    wire [10:0] row_addr = ramwidth ? mem_addr[23:13]
                                    : {1\x27b0, mem_addr[21:12]};""",
"""    wire [10:0] row_addr = ramwidth ? mem_addr[12:2]
                                    : {1\x27b0, mem_addr[11:2]};
    wire [10:0] col_addr = ramwidth ? mem_addr[23:13]
                                    : {1\x27b0, mem_addr[21:12]};""")
'

mutate "the RAM width bit is ignored" ramsey/ramsey.sv '
s = s.replace("""    wire [10:0] col_addr = ramwidth ? mem_addr[12:2]
                                    : {1\x27b0, mem_addr[11:2]};""",
"""    wire [10:0] col_addr = {1\x27b0, mem_addr[11:2]};""")
'

mutate "the column address is never presented" ramsey/ramsey.sv '
s = s.replace("""                ras_n     <= 1\x27b0;
                dram_addr <= col_addr;""",
"""                ras_n     <= 1\x27b0;
                dram_addr <= row_addr;""")
'

mutate "/RAS falls before the row address is presented" ramsey/ramsey.sv '
s = s.replace("""                end else if (mem_req) begin
                    dram_addr <= row_addr;
                    open_row  <= row_addr;""",
"""                end else if (mem_req) begin
                    ras_n     <= 1\x27b0;
                    dram_addr <= row_addr;
                    open_row  <= row_addr;""")
'

mutate "/WE is asserted for reads as well as writes" ramsey/ramsey.sv '
s = s.replace("                we_n      <= ~mem_wr;\n                state     <= ST_COL;",
              "                we_n      <= 1\x27b0;\n                state     <= ST_COL;")
'

mutate "page mode is always on" ramsey/ramsey.sv '
s = s.replace("                if (page_mode)\n                    state <= ST_PAGE_OPEN;",
              "                if (1\x27b1)\n                    state <= ST_PAGE_OPEN;")
'

mutate "page mode never engages" ramsey/ramsey.sv '
s = s.replace("                if (page_mode)\n                    state <= ST_PAGE_OPEN;",
              "                if (1\x27b0)\n                    state <= ST_PAGE_OPEN;")
'

mutate "a page stays open across a row change" ramsey/ramsey.sv '
s = s.replace("""                    if (row_addr == open_row) begin
                        dram_addr <= col_addr;
                        we_n      <= ~mem_wr;
                        state     <= ST_COL;
                    end else begin
                        // A different row: the page has to close first.
                        state <= ST_PRECHARGE;
                    end""",
"""                    dram_addr <= col_addr;
                    we_n      <= ~mem_wr;
                    state     <= ST_COL;""")
'

mutate "there is no precharge between cycles" ramsey/ramsey.sv '
s = s.replace("""            ST_PRECHARGE: begin
                ras_n <= 1\x27b1;
                cas_n <= 1\x27b1;""",
"""            ST_PRECHARGE: begin
                cas_n <= 1\x27b1;""")
'

mut_summary
