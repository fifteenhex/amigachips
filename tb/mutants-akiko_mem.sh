#!/usr/bin/env bash
# mutants-akiko_mem.sh - the CD32's chip RAM controller.
#
# The lane mutations are the ones that matter: each writes a byte to
# the wrong address, which is the most destructive thing this project
# can get wrong, and all sixteen size-and-offset cases are enumerated
# in the testbench so each has somewhere to fail.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=akiko_mem
MUT_TB=tb/tb_akiko_mem.cpp
MUT_SRC="akiko/akiko_mem.sv"
MUT_INC="akiko"
trap mut_cleanup EXIT
mut_init

mutate "SIZE = 00 is read as nothing rather than four" akiko/akiko_mem.sv '
s = s.replace("    wire [2:0] bytes = (siz == 2'"'"'b00) ? 3'"'"'d4 : 3'"'"'(siz);",
              "    wire [2:0] bytes = 3'"'"'(siz);")
'

mutate "SIZE = 00 is read as one byte" akiko/akiko_mem.sv '
s = s.replace("    wire [2:0] bytes = (siz == 2'"'"'b00) ? 3'"'"'d4 : 3'"'"'(siz);",
              "    wire [2:0] bytes = (siz == 2'"'"'b00) ? 3'"'"'d1 : 3'"'"'(siz);")
'

mutate "the lane order is reversed" akiko/akiko_mem.sv '
s = s.replace("        assign cas_lane_n[b] = cas_in_n | ~active[3 - b];",
              "        assign cas_lane_n[b] = cas_in_n | ~active[b];")
'

mutate "the offset is ignored: lanes start at zero" akiko/akiko_mem.sv '
s = s.replace("            if (3'"'"'(b) >= 3'"'"'({1'"'"'b0, a1a0}) && 3'"'"'(b) < 3'"'"'({1'"'"'b0, a1a0}) + bytes)",
              "            if (3'"'"'(b) < bytes)")
'

mutate "the size is ignored: one lane per cycle" akiko/akiko_mem.sv '
s = s.replace("            if (3'"'"'(b) >= 3'"'"'({1'"'"'b0, a1a0}) && 3'"'"'(b) < 3'"'"'({1'"'"'b0, a1a0}) + bytes)",
              "            if (3'"'"'(b) == 3'"'"'({1'"'"'b0, a1a0}))")
'

mutate "the lane sum wraps in two bits" akiko/akiko_mem.sv '
s = s.replace("            if (3'"'"'(b) >= 3'"'"'({1'"'"'b0, a1a0}) && 3'"'"'(b) < 3'"'"'({1'"'"'b0, a1a0}) + bytes)",
              "            if (3'"'"'(b) >= 3'"'"'({1'"'"'b0, a1a0}) && 2'"'"'(b) < a1a0 + 2'"'"'(bytes))")
'

mutate "the end of the range is inclusive" akiko/akiko_mem.sv '
s = s.replace("3'"'"'(b) < 3'"'"'({1'"'"'b0, a1a0}) + bytes)",
              "3'"'"'(b) <= 3'"'"'({1'"'"'b0, a1a0}) + bytes)")
'

mutate "a DMA cycle gets the CPU lane decode" akiko/akiko_mem.sv '
s = s.replace("    wire [3:0] active = alice ? alice_lanes : lanes;",
              "    wire [3:0] active = lanes;")
'

mutate "everybody gets all four lanes" akiko/akiko_mem.sv '
s = s.replace("    wire [3:0] active = alice ? alice_lanes : lanes;",
              "    wire [3:0] active = 4'"'"'b1111;")
'

mutate "/DBR is read the wrong way round" akiko/akiko_mem.sv '
s = s.replace("    wire alice = ~dbr_n;", "    wire alice = dbr_n;")
'

mutate "a lane is strobed without the incoming /CAS" akiko/akiko_mem.sv '
s = s.replace("        assign cas_lane_n[b] = cas_in_n | ~active[3 - b];",
              "        assign cas_lane_n[b] = ~active[3 - b];")
'

mutate "/RAS is inverted" akiko/akiko_mem.sv '
s = s.replace("    assign ras_n = ras_in_n;", "    assign ras_n = ~ras_in_n;")
'

mutate "/BWE follows the incoming /CAS rather than /WE" akiko/akiko_mem.sv '
s = s.replace("    assign bwe_n = we_in_n;", "    assign bwe_n = cas_in_n;")
'

mutate "the data path directions swap" akiko/akiko_mem.sv '
s = s.replace("    assign cpu_doe = cpu_cycle &  rw;     // a read: memory to CPU",
              "    assign cpu_doe = cpu_cycle & ~rw;")
s = s.replace("""    assign ram_doe[1] = (cpu_cycle & ~rw) | alice_even_write;
    assign ram_doe[0] = (cpu_cycle & ~rw) | alice_even_read;""",
"""    assign ram_doe[1] = (cpu_cycle & rw) | alice_even_write;
    assign ram_doe[0] = (cpu_cycle & rw) | alice_even_read;""")
'

mutate "both sides are driven at once" akiko/akiko_mem.sv '
s = s.replace("    assign cpu_doe = cpu_cycle &  rw;     // a read: memory to CPU",
              "    assign cpu_doe = cpu_cycle;")
s = s.replace("""    assign ram_doe[1] = (cpu_cycle & ~rw) | alice_even_write;
    assign ram_doe[0] = (cpu_cycle & ~rw) | alice_even_read;""",
"""    assign ram_doe[1] = cpu_cycle | alice_even_write;
    assign ram_doe[0] = cpu_cycle | alice_even_read;""")
'

mutate "the data buffers ignore /DBR" akiko/akiko_mem.sv '
s = s.replace("    wire cpu_cycle = ~ramen_n & ~as_n & dbr_n & bg_n;",
              "    wire cpu_cycle = ~ramen_n & ~as_n & bg_n;")
'

mutate "the data buffers ignore the bus grant" akiko/akiko_mem.sv '
s = s.replace("    wire cpu_cycle = ~ramen_n & ~as_n & dbr_n & bg_n;",
              "    wire cpu_cycle = ~ramen_n & ~as_n & dbr_n;")
'

mutate "the data buffers ignore the select" akiko/akiko_mem.sv '
s = s.replace("    wire cpu_cycle = ~ramen_n & ~as_n & dbr_n & bg_n;",
              "    wire cpu_cycle = ~as_n & dbr_n & bg_n;")
'

mutate "the data buffers ignore /AS" akiko/akiko_mem.sv '
s = s.replace("    wire cpu_cycle = ~ramen_n & ~as_n & dbr_n & bg_n;",
              "    wire cpu_cycle = ~ramen_n & dbr_n & bg_n;")
'

mutate "the two buses are crossed" akiko/akiko_mem.sv '
s = s.replace("    assign cpu_dout = ram_din;", "    assign cpu_dout = cpu_din;")
s = s.replace("""                                       : cpu_din;""",
"""                                       : ram_din;""")
'

mutate "BDRA(1) is inverted" akiko/akiko_mem.sv '
s = s.replace("    assign bdra1_out = dra1_in;", "    assign bdra1_out = ~dra1_in;")
'

mutate "BDRA(1) buffers DRA(0) instead" akiko/akiko_mem.sv '
s = s.replace("    assign bdra1_out = dra1_in;", "    assign bdra1_out = dra0_in;")
'

mutate "BDRA(1) is tied low" akiko/akiko_mem.sv '
s = s.replace("    assign bdra1_out = dra1_in;", "    assign bdra1_out = 1'"'"'b0;")
'

# ---- DRA(0): WHICH HALF of the 32-bit word Alice is talking to ----------
#
# Her own data bus is sixteen bits against this memory\x27s thirty-two, so
# every access of hers is half a long word. The same pin, the same
# reading and the same mutations as the A1200\x27s bridge -- see
# tb/mutants-budgie.sh. The first two are a machine where every blit and
# every disk sector into chip RAM destroys the word beside it.

mutate "Alice\x27s cycles take all four lanes, whatever DRA(0) says" akiko/akiko_mem.sv '
s = s.replace("""    wire [3:0] alice_lanes = dra0_in ? 4\x27b1100   // D15-D0:  offsets 2, 3
                                     : 4\x27b0011;  // D31-D16: offsets 0, 1""",
"""    wire [3:0] alice_lanes = 4\x27b1111;""")
'

mutate "the halves are the other way round" akiko/akiko_mem.sv '
s = s.replace("""    wire [3:0] alice_lanes = dra0_in ? 4\x27b1100   // D15-D0:  offsets 2, 3
                                     : 4\x27b0011;  // D31-D16: offsets 0, 1""",
"""    wire [3:0] alice_lanes = dra0_in ? 4\x27b0011 : 4\x27b1100;""")
'

mutate "DRA(0) is ignored and one half is always used" akiko/akiko_mem.sv '
s = s.replace("""    wire [3:0] alice_lanes = dra0_in ? 4\x27b1100   // D15-D0:  offsets 2, 3
                                     : 4\x27b0011;  // D31-D16: offsets 0, 1""",
"""    wire [3:0] alice_lanes = 4\x27b0011;""")
'

mutate "the even word is not moved to the half Alice can see" akiko/akiko_mem.sv '
s = s.replace("    wire alice_even       = alice & ~dra0_in;",
              "    wire alice_even       = 1\x27b0;")
'

mutate "the move happens for the odd word instead" akiko/akiko_mem.sv '
s = s.replace("    wire alice_even       = alice & ~dra0_in;",
              "    wire alice_even       = alice & dra0_in;")
'

mutate "the direction of the move is backwards" akiko/akiko_mem.sv '
s = s.replace("""    wire alice_even_read  = alice_even &  we_in_n;
    wire alice_even_write = alice_even & ~we_in_n;""",
"""    wire alice_even_read  = alice_even & ~we_in_n;
    wire alice_even_write = alice_even &  we_in_n;""")
'

mutate "a read of the even word moves the half Alice can already see" akiko/akiko_mem.sv '
s = s.replace("""                    : alice_even_read  ? {16\x27h0000, ram_din[31:16]}""",
"""                    : alice_even_read  ? {16\x27h0000, ram_din[15:0]}""")
'

mutate "a write of the even word sends the wrong half up" akiko/akiko_mem.sv '
s = s.replace("""    assign ram_dout = alice_even_write ? {ram_din[15:0], 16\x27h0000}""",
"""    assign ram_dout = alice_even_write ? {ram_din[31:16], 16\x27h0000}""")
'

mutate "both halves are driven on a cycle of hers" akiko/akiko_mem.sv '
s = s.replace("""    assign ram_doe[1] = (cpu_cycle & ~rw) | alice_even_write;
    assign ram_doe[0] = (cpu_cycle & ~rw) | alice_even_read;""",
"""    assign ram_doe[1] = (cpu_cycle & ~rw) | alice_even;
    assign ram_doe[0] = (cpu_cycle & ~rw) | alice_even;""")
'

mut_summary
