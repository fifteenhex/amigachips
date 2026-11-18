#!/usr/bin/env bash
# mutants-gayle_pcmcia.sh - the credit-card slot's pins.
#
# Most of these are about not damaging a card: powering up a slot on
# one card detect, strobing an empty connector, latching a status pin
# the card has moved on from. The two-detect rule is the one worth
# having -- the pins are at opposite corners so that a half-inserted
# card is detectable, and a core with one `present` input throws that
# away.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=gayle_pcmcia
MUT_TB=tb/tb_gayle_pcmcia.cpp
MUT_SRC="gayle/gayle_pcmcia.sv"
MUT_INC="gayle"
trap mut_cleanup EXIT
mut_init

mutate "one card detect is enough" gayle/gayle_pcmcia.sv '
s = s.replace("    assign present = ~cd1_n & ~cd2_n;", "    assign present = ~cd1_n | ~cd2_n;")
'

mutate "only one detect is looked at" gayle/gayle_pcmcia.sv '
s = s.replace("    assign present = ~cd1_n & ~cd2_n;", "    assign present = ~cd1_n;")
'

mutate "the detects are read the wrong way round" gayle/gayle_pcmcia.sv '
s = s.replace("    assign present = ~cd1_n & ~cd2_n;", "    assign present = cd1_n & cd2_n;")
'

mutate "the buffers come on without a card" gayle/gayle_pcmcia.sv '
s = s.replace("    assign cc_ena_n = ~(present & card_ena);", "    assign cc_ena_n = ~card_ena;")
'

mutate "the buffers come on without software asking" gayle/gayle_pcmcia.sv '
s = s.replace("    assign cc_ena_n = ~(present & card_ena);", "    assign cc_ena_n = ~present;")
'

mutate "the reset bit is inverted" gayle/gayle_pcmcia.sv '
s = s.replace("    assign cc_reset = card_reset;", "    assign cc_reset = ~card_reset;")
'

mutate "a strobe reaches an empty slot" gayle/gayle_pcmcia.sv '
s = s.replace("    wire active = present & card_ena & ~as_n & ~ds_n;",
              "    wire active = card_ena & ~as_n & ~ds_n;")
'

mutate "a strobe reaches a slot whose buffers are off" gayle/gayle_pcmcia.sv '
s = s.replace("    wire active = present & card_ena & ~as_n & ~ds_n;",
              "    wire active = present & ~as_n & ~ds_n;")
'

mutate "a strobe does not wait for the data phase" gayle/gayle_pcmcia.sv '
s = s.replace("    wire active = present & card_ena & ~as_n & ~ds_n;",
              "    wire active = present & card_ena & ~as_n;")
'

mutate "a strobe does not need a cycle" gayle/gayle_pcmcia.sv '
s = s.replace("    wire active = present & card_ena & ~as_n & ~ds_n;",
              "    wire active = present & card_ena & ~ds_n;")
'

mutate "the memory strobes swap" gayle/gayle_pcmcia.sv '
s = s.replace("""    assign oe_n   = ~(mem_cycle &  rw);
    assign we_n   = ~(mem_cycle & ~rw);""",
"""    assign oe_n   = ~(mem_cycle & ~rw);
    assign we_n   = ~(mem_cycle &  rw);""")
'

mutate "the I/O strobes swap" gayle/gayle_pcmcia.sv '
s = s.replace("""    assign iord_n = ~(io_cycle  &  rw);
    assign iowr_n = ~(io_cycle  & ~rw);""",
"""    assign iord_n = ~(io_cycle  & ~rw);
    assign iowr_n = ~(io_cycle  &  rw);""")
'

mutate "an I/O cycle gets the memory strobes as well" gayle/gayle_pcmcia.sv '
s = s.replace("    wire mem_cycle = active & (mem_window | attr_window);",
              "    wire mem_cycle = active & (mem_window | attr_window | io_window);")
'

mutate "a memory cycle gets the I/O strobes as well" gayle/gayle_pcmcia.sv '
s = s.replace("    wire io_cycle  = active & io_window;",
              "    wire io_cycle  = active & (io_window | mem_window);")
'

mutate "attribute memory is not reached by the memory strobes" gayle/gayle_pcmcia.sv '
s = s.replace("    wire mem_cycle = active & (mem_window | attr_window);",
              "    wire mem_cycle = active & mem_window;")
'

mutate "/REG is asserted for common memory instead" gayle/gayle_pcmcia.sv '
s = s.replace("    assign reg_n = ~(attr_window | io_window);",
              "    assign reg_n = ~(mem_window | io_window);")
'

mutate "/REG ignores an I/O cycle" gayle/gayle_pcmcia.sv '
s = s.replace("    assign reg_n = ~(attr_window | io_window);", "    assign reg_n = ~attr_window;")
'

mutate "/REG is inverted" gayle/gayle_pcmcia.sv '
s = s.replace("    assign reg_n = ~(attr_window | io_window);",
              "    assign reg_n = (attr_window | io_window);")
'

# A LATCH INSTEAD OF THE PINS, which is the failure this block is
# shaped to avoid: a status bit held past the condition it reports.
# For the battery bits that means reporting a dead cell after the
# user has changed it.
mutate "the battery bits swap" gayle/gayle_pcmcia.sv '
s = s.replace("""                     ~bvd2_n,     // battery warning
                     ~bvd1_n,     // battery dead""",
"""                     ~bvd1_n,
                     ~bvd2_n,""")
'

mutate "write protect and busy swap" gayle/gayle_pcmcia.sv '
s = s.replace("""    assign status = {~busy_n,     // busy
                     ~wp_n,       // write protected""",
"""    assign status = {~wp_n,
                     ~busy_n,""")
'

mutate "the status bits are not inverted" gayle/gayle_pcmcia.sv '
s = s.replace("                     ~wp_n,       // write protected",
              "                     wp_n,")
'

mutate "the slot A0 is tied low" gayle/gayle_pcmcia.sv '
s = s.replace("    assign cc_a0 = a0;", "    assign cc_a0 = 1'"'"'b0;")
'

# A LATCH INSTEAD OF THE PINS, which is the failure this block is shaped
# to avoid: a status bit held past the condition it reports. For the
# battery bits that means reporting a dead cell after the user has
# changed it.
mutate "a status bit is latched rather than read from its pin" gayle/gayle_pcmcia.sv '
s = s.replace("    assign status = {~busy_n,     // busy", "    assign status = {busy_q,")
s = s.replace("module gayle_pcmcia (", "module gayle_pcmcia (\n    input  var logic clk,")
s = s.replace("    assign present = ~cd1_n & ~cd2_n;",
              "    logic busy_q;\n    always_ff @(posedge clk) busy_q <= ~busy_n;\n    assign present = ~cd1_n & ~cd2_n;")
'

mut_summary
