#!/usr/bin/env bash
# mutants-amber.sh - the A3000's line doubler.
#
# The bug this suite was written around was real and is the obvious one:
# the pixel arriving on the same clock as the line start was stored at
# index 0 and then overwritten by the next one, so every line was a
# pixel short and the picture sheared.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=amber
MUT_TB=tb/tb_amber.cpp
MUT_SRC="amber/amber.sv"
MUT_INC="amber"
trap mut_cleanup EXIT
mut_init

# ---- the doubling itself -------------------------------------------------

mutate "the line is shown once, not twice" amber/amber.sv '
s = s.replace("""                    if (!second) begin
                        // Round again. THIS is the line doubling.
                        second <= 1\x27b1;""",
"""                    if (1\x27b0) begin
                        second <= 1\x27b1;""")
'

mutate "the line is shown for ever" amber/amber.sv '
s = s.replace("""                    end else begin
                        // Both copies shown; wait for the next line.
                        active <= 1\x27b0;
                    end""",
"""                    end else begin
                        second <= 1\x27b0;
                    end""")
'

mutate "the banks never swap, so one line is shown for ever" amber/amber.sv '
s = s.replace("            wr_bank  <= ~wr_bank;", "            wr_bank  <= wr_bank;")
'

mutate "the buffer being written is the one being read" amber/amber.sv '
s = s.replace("    wire [11:0] read_int = linebuf[!wr_bank][out_x];",
              "    wire [11:0] read_int = linebuf[wr_bank][out_x];")
'
mutate "the first pixel of every line is lost" amber/amber.sv '
s = s.replace("            in_x     <= in_pix_en ? XW\x27(1) : XW\x27(0);",
              "            in_x     <= XW\x27(0);")
'

mutate "the pixel at the line start goes into the old bank" amber/amber.sv '
s = s.replace("    wire           wr_sel = in_line ? !wr_bank : wr_bank;",
              "    wire           wr_sel = wr_bank;")
'

mutate "the pixel at the line start goes where the counter points" amber/amber.sv '
s = s.replace("    wire [XW-1:0]  wr_x   = in_line ? XW\x27(0) : in_x;",
              "    wire [XW-1:0]  wr_x   = in_x;")
'

mutate "the output runs backwards" amber/amber.sv '
s = s.replace("                    out_x <= out_x + 1\x27b1;", "                    out_x <= out_x - 1\x27b1;")
'

mutate "the output line is one pixel short" amber/amber.sv '
s = s.replace("                if (out_x >= len - 1\x27b1) begin",
              "                if (out_x >= len - XW\x27(2)) begin")
'

mutate "the line length is not measured, but fixed" amber/amber.sv '
s = s.replace("            len      <= in_x;", "            len      <= XW\x27(40);")
'

mutate "the output does not restart at each line" amber/amber.sv '
s = s.replace("""            if (in_line) begin
                // Start on the line that has just finished arriving.
                out_x  <= \x270;
                second <= 1\x27b0;""",
"""            if (in_line) begin
                second <= 1\x27b0;""")
'

mutate "a line of no pixels is shown anyway" amber/amber.sv '
s = s.replace("                active <= (in_x != 0);", "                active <= 1\x27b1;")
'

# ---- the sync ------------------------------------------------------------

mutate "no sync is generated at all" amber/amber.sv '
s = s.replace("""    wire gen_hsync = active
                   & (out_x >= hs_at_q) & (out_x < hs_at_q + hs_len_q);""",
"""    wire gen_hsync = 1\x27b0;""")
'

mutate "the sync is generated where the picture is" amber/amber.sv '
s = s.replace("                   & (out_x >= hs_at_q) & (out_x < hs_at_q + hs_len_q);",
              "                   & (out_x < hs_len_q);")
'

mutate "the sync is as long as the whole line" amber/amber.sv '
s = s.replace("                   & (out_x >= hs_at_q) & (out_x < hs_at_q + hs_len_q);",
              "                   & (out_x >= hs_at_q);")
'

mutate "the sync position is not measured per line" amber/amber.sv '
s = s.replace("""            hs_at_q  <= hs_at;
            hs_len_q <= hs_len;""",
"""            hs_at_q  <= XW\x27(0);
            hs_len_q <= hs_len;""")
'

mutate "the sync is measured from the wrong end" amber/amber.sv '
s = s.replace("""                if (!hs_run) begin
                    hs_at  <= in_x;
                    hs_run <= 1\x27b1;
                end""",
"""                begin
                    hs_at  <= in_x;
                end""")
'

mutate "the input sync does not reach the measurement" amber/amber.sv '
s = s.replace("            if (in_hsync) begin", "            if (1\x27b0) begin")
'

# ---- bypass and the vertical sync ----------------------------------------

mutate "bypass does nothing" amber/amber.sv '
s = s.replace("    assign out_rgb    = bypass ? in_rgb    : (active ? read_px : 12\x27h000);",
              "    assign out_rgb    = active ? read_px : 12\x27h000;")
'

mutate "bypass still doubles the sync" amber/amber.sv '
s = s.replace("    assign out_hsync  = bypass ? in_hsync  : gen_hsync;",
              "    assign out_hsync  = gen_hsync;")
'

mutate "the pixel enable is always on, even in bypass" amber/amber.sv '
s = s.replace("    assign out_pix_en = bypass ? in_pix_en : 1\x27b1;",
              "    assign out_pix_en = 1\x27b1;")
'

mutate "the vertical sync is dropped" amber/amber.sv '
s = s.replace("    assign out_vsync  = bypass ? in_vsync  : vsync_q;",
              "    assign out_vsync  = bypass ? in_vsync  : 1\x27b0;")
'

mutate "both line stores are written at once" amber/amber.sv '
s = s.replace("    assign buf_c_we  = in_pix_en & (wr_sel == 1\x27b0);",
              "    assign buf_c_we  = in_pix_en;")
'

mutate "the two stores swap" amber/amber.sv '
s = s.replace("""    assign buf_c_we  = in_pix_en & (wr_sel == 1\x27b0);
    assign buf_d_we  = in_pix_en & (wr_sel == 1\x27b1);""",
"""    assign buf_c_we  = in_pix_en & (wr_sel == 1\x27b1);
    assign buf_d_we  = in_pix_en & (wr_sel == 1\x27b0);""")
'

mutate "a store is written with no pixel enable" amber/amber.sv '
s = s.replace("    assign buf_d_we  = in_pix_en & (wr_sel == 1\x27b1);",
              "    assign buf_d_we  = (wr_sel == 1\x27b1);")
'

mutate "the stores are written with stale data" amber/amber.sv '
s = s.replace("    assign buf_c_out = in_rgb;", "    assign buf_c_out = 12\x27h000;")
'

mutate "the write address is never reset" amber/amber.sv '
s = s.replace("    assign rstw_c_n = ~(in_line & (wr_sel == 1\x27b0));",
              "    assign rstw_c_n = 1\x27b1;")
'

mutate "both write addresses are reset together" amber/amber.sv '
s = s.replace("    assign rstw_c_n = ~(in_line & (wr_sel == 1\x27b0));",
              "    assign rstw_c_n = ~in_line;")
'

mutate "the read address is never reset" amber/amber.sv '
s = s.replace("    assign rstr_l_n = ~(in_line | out_wrap);", "    assign rstr_l_n = 1\x27b1;")
'

mutate "the read address is not reset for the second copy" amber/amber.sv '
s = s.replace("    assign rstr_l_n = ~(in_line | out_wrap);", "    assign rstr_l_n = ~in_line;")
'

mut_summary
