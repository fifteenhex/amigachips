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
                end else if (mem_req && wait_n) begin""",
"""                if (mem_req && wait_n) begin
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
s = s.replace("""            ST_COL: begin
                dram_addr <= col_addr;""",
"""            ST_COL: begin
                dram_addr <= row_addr;""")
'

mutate "/RAS falls before the row address is presented" ramsey/ramsey.sv '
s = s.replace("""                    dram_addr <= row_addr;
                    open_row  <= row_addr;
                    page_cnt  <= \x270;
                    state     <= ST_ROW;""",
"""                    ras_n     <= 1\x27b0;
                    dram_addr <= row_addr;
                    open_row  <= row_addr;
                    page_cnt  <= \x270;
                    state     <= ST_ROW;""")
'

mutate "/WE is asserted for reads as well as writes" ramsey/ramsey.sv '
s = s.replace("                we_n      <= ~mem_wr;", "                we_n      <= 1\x27b0;")
'

mutate "page mode is always on" ramsey/ramsey.sv '
s = s.replace("                end else if (page_mode) begin",
              "                end else if (1\x27b1) begin")
'

mutate "page mode never engages" ramsey/ramsey.sv '
s = s.replace("                end else if (page_mode) begin",
              "                end else if (1\x27b0) begin")
'

mutate "a page stays open across a row change" ramsey/ramsey.sv '
s = s.replace("""                    if (row_addr == open_row) begin""",
              """                    if (1\x27b1) begin""")
'

mutate "there is no precharge between cycles" ramsey/ramsey.sv '
s = s.replace("""            ST_PRECHARGE: begin
                ras_n <= 1\x27b1;
                cas_n <= 1\x27b1;""",
"""            ST_PRECHARGE: begin
                cas_n <= 1\x27b1;""")
'

# ---- burst mode ----------------------------------------------------------

mutate "/CBACK is asserted whether or not BURST is set" ramsey/ramsey.sv '
s = s.replace("    assign cback_n = ~(burst & ~cbreq_n);", "    assign cback_n = cbreq_n;")
'

mutate "/CBACK is never asserted" ramsey/ramsey.sv '
s = s.replace("    assign cback_n = ~(burst & ~cbreq_n);", "    assign cback_n = 1\x27b1;")
'

mutate "a burst runs whether or not BURST is set" ramsey/ramsey.sv '
s = s.replace("                bursting   <= burst & ~cbreq_n;",
              "                bursting   <= ~cbreq_n;")
'

# /CBREQ is checked TWICE -- when the burst starts and again at each
# transfer, where the CPU is allowed to drop it -- so removing one of
# them cannot fail. Both go: without /CBREQ there is no burst at all,
# however BURST is set.
mutate "a burst runs even without /CBREQ" ramsey/ramsey.sv '
s = s.replace("                bursting   <= burst & ~cbreq_n;",
              "                bursting   <= burst;")
s = s.replace("                    end else if (cbreq_n) begin",
              "                    end else if (1\x27b0) begin")
'

mutate "a burst is five transfers" ramsey/ramsey.sv '
s = s.replace("                burst_left <= 3\x27d3;", "                burst_left <= 3\x27d4;")
'

mutate "a burst is three transfers" ramsey/ramsey.sv '
s = s.replace("                burst_left <= 3\x27d3;", "                burst_left <= 3\x27d2;")
'

mutate "a burst starts at the beginning of the line, not the word asked for" ramsey/ramsey.sv '
s = s.replace("                burst_cnt  <= col_addr[1:0];", "                burst_cnt  <= 2\x27d0;")
'

mutate "the column does not walk through the line" ramsey/ramsey.sv '
s = s.replace("                        burst_cnt  <= burst_cnt + 2\x27d1;",
              "                        burst_cnt  <= burst_cnt;")
'

mutate "WRAP is ignored, so a burst always wraps" ramsey/ramsey.sv '
s = s.replace("                    end else if (burst_cnt == 2\x27d3 && !wrap) begin",
              "                    end else if (1\x27b0) begin")
'

mutate "WRAP is inverted" ramsey/ramsey.sv '
s = s.replace("                    end else if (burst_cnt == 2\x27d3 && !wrap) begin",
              "                    end else if (burst_cnt == 2\x27d3 && wrap) begin")
'

mutate "the CPU cannot end a burst early" ramsey/ramsey.sv '
s = s.replace("                    end else if (cbreq_n) begin",
              "                    end else if (1\x27b0) begin")
'

mutate "a burst transfer opens a new row each time" ramsey/ramsey.sv '
s = s.replace("""            ST_BURST: begin
                // The next long word of the line: the row is still
                // open, so this is a column and a strobe.
                ras_n     <= 1\x27b0;""",
"""            ST_BURST: begin
                ras_n     <= 1\x27b1;""")
'

# ---- /STERM and /WAIT --------------------------------------------------------
#
# From the A4000/A3000 Hardware Developer Notes §11.1. Each of these is
# a chip that fights a local-bus cache for the 68030's termination
# inputs, which the document is explicit about: the cache asserts /STERM
# before it knows whether it hit, and reruns the cycle if it missed.

mutate "/WAIT is ignored" ramsey/ramsey.sv '
s = s.replace("                end else if (mem_req && wait_n) begin",
              "                end else if (mem_req) begin")
s = s.replace("                end else if (mem_req && !mem_ack && wait_n) begin",
              "                end else if (mem_req && !mem_ack) begin")
'

mutate "/WAIT withholds the answer but not the decode" ramsey/ramsey.sv '
s = s.replace("""            ST_DATA: begin
                mem_ack <= 1\x27b1;""",
"""            ST_DATA: begin
                mem_ack <= wait_n;""")
s = s.replace("                end else if (mem_req && wait_n) begin",
              "                end else if (mem_req) begin")
'

mutate "the terminations are driven whatever /WAIT says" ramsey/ramsey.sv '
s = s.replace("    assign term_oe = wait_n;", "    assign term_oe = 1\x27b1;")
'

mutate "the terminations are never driven" ramsey/ramsey.sv '
s = s.replace("    assign term_oe = wait_n;", "    assign term_oe = 1\x27b0;")
'

mutate "the output enable is inverted" ramsey/ramsey.sv '
s = s.replace("    assign term_oe = wait_n;", "    assign term_oe = ~wait_n;")
'

mutate "/STERM is inverted" ramsey/ramsey.sv '
s = s.replace("    assign sterm_n = ~mem_ack;", "    assign sterm_n = mem_ack;")
'

mutate "/STERM only terminates the first transfer of a burst" ramsey/ramsey.sv '
s = s.replace("    assign sterm_n = ~mem_ack;", "    assign sterm_n = ~(mem_ack & ~bursting);")
'

mutate "/WAIT blocks the registers too" ramsey/ramsey.sv '
s = s.replace("    wire acc      = ~as_n;", "    wire acc      = ~as_n & wait_n;")
'

# ---- the four banks and the four byte lanes ----------------------------------
#
# From the A3000 Rev 9 schematic's pin table. The first one is the
# frightening one: a refresh that reaches one bank leaves three quarters
# of memory decaying, which is a machine that works for a few seconds
# after a cold boot and then corrupts whatever it is not touching.

mutate "a refresh reaches only the addressed bank" ramsey/ramsey.sv '
s = s.replace("        assign ras_bank_n[b] = ras_n | ~(refresh_cyc | (bank == 2\x27(b)));",
              "        assign ras_bank_n[b] = ras_n | ~(bank == 2\x27(b));")
'

mutate "every access strobes every bank" ramsey/ramsey.sv '
s = s.replace("        assign ras_bank_n[b] = ras_n | ~(refresh_cyc | (bank == 2\x27(b)));",
              "        assign ras_bank_n[b] = ras_n;")
'

mutate "the bank comes from the wrong address bits" ramsey/ramsey.sv '
s = s.replace("    wire [1:0] bank = mem_addr[BANK_BIT+1 -: 2];",
              "    wire [1:0] bank = mem_addr[BANK_BIT+3 -: 2];")
'

mutate "a byte write strobes every lane" ramsey/ramsey.sv '
s = s.replace("    wire [3:0] lanes = mem_wr ? mem_be : 4\x27b1111;",
              "    wire [3:0] lanes = 4\x27b1111;")
'

mutate "a read strobes only the lanes it asked for" ramsey/ramsey.sv '
s = s.replace("    wire [3:0] lanes = mem_wr ? mem_be : 4\x27b1111;",
              "    wire [3:0] lanes = mem_be;")
'

mutate "the byte enables are inverted" ramsey/ramsey.sv '
s = s.replace("    wire [3:0] lanes = mem_wr ? mem_be : 4\x27b1111;",
              "    wire [3:0] lanes = mem_wr ? ~mem_be : 4\x27b1111;")
'

mutate "a refresh strobes the byte lanes too" ramsey/ramsey.sv '
s = s.replace("        assign cas_lane_n[l] = cas_n | ~lanes[l];",
              "        assign cas_lane_n[l] = refresh_cyc ? ras_n : (cas_n | ~lanes[l]);")
'

mutate "RSPEED is ignored: every access runs at the fast timing" ramsey/ramsey.sv '
s = s.replace("    wire slow_ram = rspeed ^ (RSPEED_ACTIVE_LOW != 0);",
              "    wire slow_ram = 1'"'"'b0;")
'

mutate "RSPEED reads the wrong way round" ramsey/ramsey.sv '
s = s.replace("    wire slow_ram = rspeed ^ (RSPEED_ACTIVE_LOW != 0);",
              "    wire slow_ram = rspeed;")
'

mutate "slow RAM pays the extra clock every time through the row" ramsey/ramsey.sv '
s = s.replace("                state <= (slow_ram && !row_held) ? ST_ROW : ST_COL;",
              "                state <= slow_ram ? ST_ROW : ST_COL;")
'

mutate "the extra row clock is never taken" ramsey/ramsey.sv '
s = s.replace("                state <= (slow_ram && !row_held) ? ST_ROW : ST_COL;",
              "                state <= ST_COL;")
'

mutate "/BUFEN is on in precharge too" ramsey/ramsey.sv '
s = s.replace("    assign bufen_n = ~(state != ST_IDLE && state != ST_PRECHARGE);",
              "    assign bufen_n = ~(state != ST_IDLE);")
'

mutate "/BUFEN is off during a refresh" ramsey/ramsey.sv '
s = s.replace("    assign bufen_n = ~(state != ST_IDLE && state != ST_PRECHARGE);",
              "    assign bufen_n = ~(state != ST_IDLE && state != ST_PRECHARGE && state != ST_REFRESH);")
'

mutate "/BUFEN is never asserted" ramsey/ramsey.sv '
s = s.replace("    assign bufen_n = ~(state != ST_IDLE && state != ST_PRECHARGE);",
              "    assign bufen_n = 1'"'"'b1;")
'

mutate "/BUFEN is inverted" ramsey/ramsey.sv '
s = s.replace("    assign bufen_n = ~(state != ST_IDLE && state != ST_PRECHARGE);",
              "    assign bufen_n = (state != ST_IDLE && state != ST_PRECHARGE);")
'

mutate "CLK90 is CPUCLK undelayed" ramsey/ramsey.sv '
s = s.replace("    assign clk90 = cpuclk_q;", "    assign clk90 = cpuclk;")
'

mutate "CLK90 is CPUCLK inverted" ramsey/ramsey.sv '
s = s.replace("    assign clk90 = cpuclk_q;", "    assign clk90 = ~cpuclk_q;")
'

# THE DESIGN ERROR A MUTATION FOUND, reinjected: a free-running divider
# gives a waveform of the right RATE whose phase relative to the CPU
# clock is whatever reset left it at. Nothing at the pins could measure
# that until the core took CPUCLK and the testbench compared against it.
mutate "CLK90 comes from a free-running divider, not from CPUCLK" ramsey/ramsey.sv '
s = s.replace("    always_ff @(posedge clk) begin\n        if (rst) cpuclk_q <= 1'"'"'b0;\n        else     cpuclk_q <= cpuclk;\n    end",
              "    always_ff @(posedge clk) begin\n        if (rst) cpuclk_q <= 1'"'"'b0;\n        else     cpuclk_q <= ~cpuclk_q;\n    end")
'

# A0 IS A PIN OF THIS PART and both registers are at odd addresses, so a
# decode that stops at A1 answers for the byte below each of them --
# $DE0002, which is Fat Gary's hard-rekick flag. Two chips drive the bus
# and nothing in a test that visits only this chip's own addresses sees
# it. Found by wiring the chip into an emulator and asking which chip
# answers $DE0002.
mutate "the control register ignores A0" ramsey/ramsey.sv '
s = s.replace("    wire sel_ctrl = acc & (addr == A_CTRL);",
              "    wire sel_ctrl = acc & (addr[23:1] == A_CTRL[23:1]);")
'

mutate "the version register ignores A0" ramsey/ramsey.sv '
s = s.replace("    wire sel_vers = acc & (addr == A_VERS);",
              "    wire sel_vers = acc & (addr[23:1] == A_VERS[23:1]);")
'

mut_summary
