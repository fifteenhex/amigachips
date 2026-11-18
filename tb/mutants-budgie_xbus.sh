#!/usr/bin/env bash
# mutants-budgie_xbus.sh - the A1200's 32-to-16 bridge.
#
# The strobe mutations are the same shape as Bridgette's, because it is
# the same rule; the ones worth having here are /DBR, which Bridgette
# has no equivalent of, and the data phase.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=budgie_xbus
MUT_TB=tb/tb_budgie_xbus.cpp
MUT_SRC="budgie/budgie_xbus.sv"
MUT_INC="budgie"
trap mut_cleanup EXIT
mut_init

mutate "the two strobes swap" budgie/budgie_xbus.sv '
s = s.replace("""    assign uds_n = ~(active & ~a0);
    assign lds_n = ~(active & (a0 | ~is_byte));""",
"""    assign uds_n = ~(active & (a0 | ~is_byte));
    assign lds_n = ~(active & ~a0);""")
'

mutate "/UDS follows A0 the wrong way round" budgie/budgie_xbus.sv '
s = s.replace("    assign uds_n = ~(active & ~a0);", "    assign uds_n = ~(active & a0);")
'

mutate "/LDS forgets the size: a word at an odd address" budgie/budgie_xbus.sv '
s = s.replace("    assign lds_n = ~(active & (a0 | ~is_byte));",
              "    assign lds_n = ~(active & a0);")
'

mutate "/LDS ignores A0" budgie/budgie_xbus.sv '
s = s.replace("    assign lds_n = ~(active & (a0 | ~is_byte));",
              "    assign lds_n = ~(active & ~is_byte);")
'

mutate "SIZE = 00 is read as the small case" budgie/budgie_xbus.sv '
s = s.replace("    wire is_byte = (siz == 2'"'"'b01);", "    wire is_byte = (siz == 2'"'"'b00);")
'

mutate "any size with bit 0 set is a byte" budgie/budgie_xbus.sv '
s = s.replace("    wire is_byte = (siz == 2'"'"'b01);", "    wire is_byte = siz[0];")
'

mutate "the strobes happen without a cycle" budgie/budgie_xbus.sv '
s = s.replace("    wire active = ~as_n & ~rga_n & dbr_n;", "    wire active = ~rga_n & dbr_n;")
'

mutate "the strobes happen for cycles to anybody" budgie/budgie_xbus.sv '
s = s.replace("    wire active = ~as_n & ~rga_n & dbr_n;", "    wire active = ~as_n & dbr_n;")
'

mutate "/DBR is ignored: Alice is driven over" budgie/budgie_xbus.sv '
s = s.replace("    wire active = ~as_n & ~rga_n & dbr_n;", "    wire active = ~as_n & ~rga_n;")
'

mutate "/DBR is read the wrong way round" budgie/budgie_xbus.sv '
s = s.replace("    wire active = ~as_n & ~rga_n & dbr_n;", "    wire active = ~as_n & ~rga_n & ~dbr_n;")
'

mutate "/XEN is asserted all the time" budgie/budgie_xbus.sv '
s = s.replace("    assign xen_n = ~active;", "    assign xen_n = 1'"'"'b0;")
'

# NOT "/XEN follows a strobe rather than the access", which looks like a
# bug and is not one: with `active` true at least one strobe is always
# asserted -- /UDS when A0 is 0 and /LDS when it is 1 -- so
# `uds_n & lds_n` is the same function as `~active`. A mutation that
# cannot change the behaviour is not a test of anything, and leaving it
# in would report NOT COVERED forever for a hole that does not exist.
# What IS worth mutating is the data phase leaking into the enable:
mutate "/XEN waits for the data phase" budgie/budgie_xbus.sv '
s = s.replace("    assign xen_n = ~active;", "    assign xen_n = ~(active & ~ds_n);")
'

mutate "the chipset gets the CPU low half" budgie/budgie_xbus.sv '
s = s.replace("    assign x_dout   = cpu_din[31:16];", "    assign x_dout   = cpu_din[15:0];")
'

mutate "a read lands on the CPU low half" budgie/budgie_xbus.sv '
s = s.replace("    assign cpu_dout = {x_din, 16'"'"'h0000};",
              "    assign cpu_dout = {16'"'"'h0000, x_din};")
'

mutate "a read is mirrored onto both halves" budgie/budgie_xbus.sv '
s = s.replace("    assign cpu_dout = {x_din, 16'"'"'h0000};",
              "    assign cpu_dout = {x_din, x_din};")
'

mutate "the two directions swap" budgie/budgie_xbus.sv '
s = s.replace("""    assign cpu_doe = active & ~ds_n &  rw;
    assign x_doe   = active & ~ds_n & ~rw;""",
"""    assign cpu_doe = active & ~ds_n & ~rw;
    assign x_doe   = active & ~ds_n &  rw;""")
'

mutate "both directions are driven at once" budgie/budgie_xbus.sv '
s = s.replace("""    assign cpu_doe = active & ~ds_n &  rw;
    assign x_doe   = active & ~ds_n & ~rw;""",
"""    assign cpu_doe = active & ~ds_n;
    assign x_doe   = active & ~ds_n;""")
'

mutate "the data phase is not waited for" budgie/budgie_xbus.sv '
s = s.replace("""    assign cpu_doe = active & ~ds_n &  rw;
    assign x_doe   = active & ~ds_n & ~rw;""",
"""    assign cpu_doe = active &  rw;
    assign x_doe   = active & ~rw;""")
'

mutate "data is driven while Alice has the bus" budgie/budgie_xbus.sv '
s = s.replace("""    assign cpu_doe = active & ~ds_n &  rw;
    assign x_doe   = active & ~ds_n & ~rw;""",
"""    assign cpu_doe = ~as_n & ~rga_n & ~ds_n &  rw;
    assign x_doe   = ~as_n & ~rga_n & ~ds_n & ~rw;""")
'

mut_summary
