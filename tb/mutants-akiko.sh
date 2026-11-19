#!/usr/bin/env bash
# mutants-akiko.sh - Akiko's chunky-to-planar converter.
#
# The transpose is the whole chip. Every way of getting it wrong gives a
# recognisable picture in the wrong colours, or mirrored in blocks of 32
# pixels, so the mutations are all orderings and index slips.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=akiko
MUT_TB=tb/tb_akiko.cpp
MUT_SRC="akiko/akiko.sv"
MUT_INC="common akiko"
trap mut_cleanup EXIT
mut_init

mutate "the transpose is mirrored: pixel 0 in the LSB" akiko/akiko.sv '
s = s.replace("                r[31 - n] = pixel[n][p];", "                r[n] = pixel[n][p];")
'

mutate "the bit taken from each pixel is inverted in order" akiko/akiko.sv '
s = s.replace("                r[31 - n] = pixel[n][p];", "                r[31 - n] = pixel[n][3\x27d7 - p];")
'

mutate "the plane order is reversed" akiko/akiko.sv '
s = s.replace("    wire [31:0] c2p_long  = plane(rd_idx);",
              "    wire [31:0] c2p_long  = plane(3\x27d7 - rd_idx);")
'

mutate "every read returns plane 0" akiko/akiko.sv '
s = s.replace("    wire [31:0] c2p_long  = plane(rd_idx);",
              "    wire [31:0] c2p_long  = plane(3\x27d0);")
'

mutate "the plane advances on both halves of a longword" akiko/akiko.sv '
s = s.replace("            end else if (rd_c2p && addr[1]) begin", "            end else if (rd_c2p) begin")
'

mutate "the plane advances on the FIRST half" akiko/akiko.sv '
s = s.replace("            end else if (rd_c2p && addr[1]) begin",
              "            end else if (rd_c2p && !addr[1]) begin")
'

mutate "the two bytes of a written word are swapped" akiko/akiko.sv '
s = s.replace("""                pixel[{wr_idx[3:0], 1\x27b0}] <= din[15:8];
                pixel[{wr_idx[3:0], 1\x27b1}] <= din[7:0];""",
"""                pixel[{wr_idx[3:0], 1\x27b0}] <= din[7:0];
                pixel[{wr_idx[3:0], 1\x27b1}] <= din[15:8];""")
'

mutate "a write does not advance the pixel index" akiko/akiko.sv '
s = s.replace("                wr_idx <= wr_idx + 5\x27d1;", "                wr_idx <= wr_idx;")
'

mutate "a write does not restart the read order" akiko/akiko.sv '
s = s.replace("                rd_idx <= 3\x27d0;        // a write restarts the read order",
              "                rd_idx <= rd_idx;")
'

mutate "the longword halves are read low first" akiko/akiko.sv '
s = s.replace("    wire [15:0] c2p_word  = c2p_half ? c2p_long[15:0] : c2p_long[31:16];",
              "    wire [15:0] c2p_word  = c2p_half ? c2p_long[31:16] : c2p_long[15:0];")
'

mutate "the identification value is wrong" akiko/akiko.sv '
s = s.replace("    localparam logic [31:0] AKIKO_ID = 32\x27hC0CACAFE;",
              "    localparam logic [31:0] AKIKO_ID = 32\x27hC0FFEE00;")
'

mutate "the identification register halves are swapped" akiko/akiko.sv '
s = s.replace("    wire [15:0] id_word = addr[1] ? AKIKO_ID[15:0] : AKIKO_ID[31:16];",
              "    wire [15:0] id_word = addr[1] ? AKIKO_ID[31:16] : AKIKO_ID[15:0];")
'

mutate "the C2P port is decoded at the wrong address" akiko/akiko.sv '
s = s.replace("    wire sel_c2p = in_akiko & (addr[15:2] == 14\x27(9\x27h038 >> 2));",
              "    wire sel_c2p = in_akiko & (addr[15:2] == 14\x27(9\x27h030 >> 2));")
'

mutate "the identification register overlaps the C2P port" akiko/akiko.sv '
s = s.replace("    wire sel_id  = in_akiko & (addr[15:2] == 14\x27d0);",
              "    wire sel_id  = in_akiko;")
'

mutate "nothing in Akiko is acknowledged" akiko/akiko.sv '
s = s.replace("    assign dtack_pull = acc & in_akiko;", "    assign dtack_pull = 1\x27b0;")
'

mutate "everything is acknowledged, Akiko or not" akiko/akiko.sv '
s = s.replace("    assign dtack_pull = acc & in_akiko;", "    assign dtack_pull = acc;")
'

# ---- the NVRAM's two wires -----------------------------------------------

mutate "the I2C lines are driven high as well as low" akiko/akiko.sv '
s = s.replace("""    assign sda_pull = sda_dir & ~sda_dat;
    assign scl_pull = scl_dir & ~scl_dat;""",
"""    assign sda_pull = sda_dir | ~sda_dat;
    assign scl_pull = scl_dir | ~scl_dat;""")
'

mutate "a read gives the register back instead of the pins" akiko/akiko.sv '
s = s.replace("""            i2c_word[I2C_SDA_BIT] = sda_in;
            i2c_word[I2C_SCL_BIT] = scl_in;""",
"""            i2c_word[I2C_SDA_BIT] = sda_dat;
            i2c_word[I2C_SCL_BIT] = scl_dat;""")
'

mutate "the two wires swap" akiko/akiko.sv '
s = s.replace("""            sda_dat <= din[I2C_SDA_BIT];
            scl_dat <= din[I2C_SCL_BIT];""",
"""            sda_dat <= din[I2C_SCL_BIT];
            scl_dat <= din[I2C_SDA_BIT];""")
'

mutate "the lines come up as outputs, driven low" akiko/akiko.sv '
s = s.replace("""            sda_dir <= 1\x27b0;
            scl_dir <= 1\x27b0;""",
"""            sda_dir <= 1\x27b1;
            scl_dir <= 1\x27b1;""")
'

mutate "the I2C register is not writable" akiko/akiko.sv '
s = s.replace("        end else if (acc && !rw && sel_i2c_dat) begin", "        end else if (1\x27b0) begin")
'

mutate "the I2C register answers the chip identification\x27s address" akiko/akiko.sv '
s = s.replace("    wire sel_i2c     = in_akiko & (addr[15:2] == 14\x27(I2C_OFFSET >> 2));",
              "    wire sel_i2c     = in_akiko & (addr[15:2] == 14\x27d0);")
'

# ---- the NVRAM port's DIRECTION register ---------------------------------
#
# $B80030 is the data and $B80032 the direction, and a line is driven
# only where the direction says so. Every mutation here is a machine
# whose NVRAM is unreadable: the CD32 keeps its settings and a game's
# saves in it.

mutate "the direction register is ignored: data alone drives the lines" akiko/akiko.sv '
s = s.replace("""    assign sda_pull = sda_dir & ~sda_dat;
    assign scl_pull = scl_dir & ~scl_dat;""",
"""    assign sda_pull = ~sda_dat;
    assign scl_pull = ~scl_dat;""")
'

mutate "an output drives the data rather than its complement" akiko/akiko.sv '
s = s.replace("""    assign sda_pull = sda_dir & ~sda_dat;
    assign scl_pull = scl_dir & ~scl_dat;""",
"""    assign sda_pull = sda_dir & sda_dat;
    assign scl_pull = scl_dir & scl_dat;""")
'

mutate "the two registers are the same one" akiko/akiko.sv '
s = s.replace("    wire sel_i2c_dir = sel_i2c &  addr[1];",
              "    wire sel_i2c_dir = sel_i2c & ~addr[1];")
'

mutate "the direction register reads the pins instead of itself" akiko/akiko.sv '
s = s.replace("""        if (sel_i2c_dir) begin""",
"""        if (1\x27b0) begin""")
'

mut_summary
