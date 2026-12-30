#!/usr/bin/env bash
# mutants-agnus_fat.sh - Fat Agnus's wrapper.
#
# Only the wrapper's own additions are mutated: Agnus itself has its own
# suites. The chip RAM wrap is the one that matters -- on a 512 KB part
# address $080000 IS $000000, and a program written for 1 MB silently
# overwrites its own screen.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_fat
MUT_TB=tb/tb_agnus_fat.cpp
MUT_SRC="agnus8367/agnus_fat.sv agnus8367/agnus8367.sv \
         agnus8367/agnus_beam.sv agnus8367/agnus_copper.sv \
         agnus8367/agnus_blitter.sv agnus8367/agnus_dma.sv \
         agnus8367/agnus_bpldma.sv agnus8367/agnus_ptrdma.sv"
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
mut_init

mutate "the chip RAM wrap is not applied" agnus8367/agnus_fat.sv '
s = s.replace("    wire [20:1] wrapped_addr = mem_addr & RAM_MASK;",
              "    wire [20:1] wrapped_addr = mem_addr;")
'

mutate "the part believes it has 2 MB" agnus8367/agnus_fat.sv '
s = s.replace("    parameter int CHIP_RAM_512K = 1,", "    parameter int CHIP_RAM_512K = 4,")
'

mutate "the chip identification is non-zero on an OCS part" agnus8367/agnus_fat.sv '
s = s.replace("    parameter logic [6:0] CHIP_ID = 7\x27h00", "    parameter logic [6:0] CHIP_ID = 7\x27h20")
'

mutate "the identification overwrites LOF as well" agnus8367/agnus_fat.sv '
s = s.replace("            dout = {agnus_dout[15], ident, agnus_dout[7:0]};",
              "            dout = {1\x27b0, ident, agnus_dout[7:0]};")
'

mutate "the identification is merged into every register" agnus8367/agnus_fat.sv '
s = s.replace("        if (sel_vposr)", "        if (1\x27b1)")
'

mutate "the DRAM row and column halves are swapped" agnus8367/agnus_fat.sv '
s = s.replace("""    wire [9:0] row_half = addr_q[20:11];
    wire [9:0] col_half = addr_q[10:1];""",
"""    wire [9:0] row_half = addr_q[10:1];
    wire [9:0] col_half = addr_q[20:11];""")
'

mutate "the column address is never presented" agnus8367/agnus_fat.sv '
s = s.replace("""            D_COL: begin
                dram_addr <= col_half;""",
"""            D_COL: begin
                dram_addr <= row_half;""")
'

mutate "/RAS falls before the row is presented" agnus8367/agnus_fat.sv '
s = s.replace("""            D_ROWSET: begin
                dram_addr <= row_half;""",
"""            D_ROWSET: begin
                ras_n     <= 1\x27b0;
                dram_addr <= row_half;""")
'

mutate "the column replaces the row on the latching edge" agnus8367/agnus_fat.sv '
s = s.replace("""            D_ROW: begin
                // /RAS low with the ROW still on the pins.
                ras_n  <= 1\x27b0;""",
"""            D_ROW: begin
                ras_n     <= 1\x27b0;
                dram_addr <= col_half;""")
'

# NOT MUTATED ANY MORE, and worth saying why. The DRAM address is
# latched at the start of the cycle, and that USED to be load-bearing:
# the bitplane pointer advanced when Agnus was granted its slot, so the
# address on the wire changed part way through and a controller reading
# it live presented the row of one word and the column of the next.
#
# Since the memory-latency stage went into agnus8367 (see
# doc/agnus_alice.md) a client advances its pointer when the MEMORY
# answers, which is the end of the cycle -- so the address is stable
# throughout it and the mutation that removes the latch can no longer
# be made to fail. The latch stays: it is what makes this controller
# independent of whether its client holds the address still, and that
# is a contract worth not relying on. But it is now unobservable, and
# an unobservable mutation is reported as uncovered rather than left to
# look like a passing test.

mutate "no DRAM cycles are generated at all" agnus8367/agnus_fat.sv '
s = s.replace("                if (mem_req) begin\n                    addr_q <= wrapped_addr;",
              "                if (1\x27b0) begin\n                    addr_q <= wrapped_addr;")
'

mutate "/CAS is left low after the access" agnus8367/agnus_fat.sv '
s = s.replace("""                cas_n     <= 1'"'"'b1;
                dram_we_n <= 1'"'"'b1;
                if (WIDE_MEM""",
"""                dram_we_n <= 1'"'"'b1;
                if (WIDE_MEM""")
'

# The row must come UP when page mode is off, which is the other half
# of the same state. A controller that left it low without a held-row
# state would never precharge.
mutate "/RAS is left low with page mode off" agnus8367/agnus_fat.sv '
s = s.replace("""                end else begin
                    ras_n  <= 1'"'"'b1;
                    dstate <= D_IDLE;
                end
            end
            D_HELD: begin""",
"""                end else begin
                    dstate <= D_IDLE;
                end
            end
            D_HELD: begin""")
'

# An OCS part does not HAVE a programmable beam: the ECS registers are
# not there, and writes to those addresses do nothing. A core that
# implements them unconditionally is a chip that answers to registers
# the real one ignores.
mutate "BEAMCON0 is writable on an OCS part too" agnus8367/agnus_beam.sv '
s = s.replace("        end else if (we && ECS != 0) begin", "        end else if (we) begin")
'

# FMODE is AGA's. On a six-plane part a write to $1FC must leave the
# fetch alone -- a core that widened it anyway would write BPLxDAT four
# times per plane, and Denise's 16-bit shifter would show the last of
# the four and throw away three quarters of the picture.
#
# TWO guards stop that, and either on its own is enough: the register is
# only written when PLANES >= 8, and the word count is forced to one
# when PLANES < 8. So a mutation that removes one of them cannot fail,
# and this one removes BOTH. The belt and the braces both stay --
# "AGA's register is not there" and "a six-plane fetch is one word" are
# different statements and each is worth making -- but the suite says
# plainly that they overlap.
mutate "a six-plane part widens its fetch too" agnus8367/agnus_bpldma.sv '
s = s.replace("        if (PLANES < 8)\n            words = 3\x27d1;\n        else begin",
              "        if (1\x27b0)\n            words = 3\x27d1;\n        else begin")
s = s.replace("                if (PLANES >= 8 && addr == A_FMODE[8:1]) fmode <= din;",
              "                if (addr == A_FMODE[8:1]) fmode <= din;")
'

mutate "the two generated clocks are the same" agnus8367/agnus_fat.sv '
s = s.replace("    assign clk_cck = clkdiv[1];", "    assign clk_cck = clkdiv[0];")
'

mutate "no clocks are generated" agnus8367/agnus_fat.sv '
s = s.replace("""        else
            clkdiv <= clkdiv + 2\x27d1;""", """        else
            clkdiv <= clkdiv;""")
'

# ---- the answer reaches the pins ---------------------------------------------

mutate "the read enable is not connected through" agnus8367/agnus_fat.sv '
s = s.replace("        .dout_oe(dout_oe),", "        .dout_oe(),")
s = s.replace("    output var logic         dout_oe,    // this chip is answering",
              "    output var logic         dout_oe = 1\x27b0,  // this chip is answering")
'

mutate "the blitter does not ask for the next word ahead: three colour clocks an A to D word" agnus8367/agnus_blitter.sv '
old = "if (pad_cycles == 2\x27d0 && !(word_left <= 12\x27d1 && line_left <= 16\x27d1)) begin"
assert old in s
s = s.replace(old, "if (1\x27b0) begin")
'


mut_summary
