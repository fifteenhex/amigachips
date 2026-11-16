#!/usr/bin/env bash
# mutants-gary5719.sh - put each of Gary's plausible bugs back and check
# that tb_gary5719 fails.
#
#     tb/mutants-gary5719.sh
#
# Gary's failure modes are all quiet, which is why this list is mostly
# single-bit slips rather than missing features. A decode boundary wrong
# by one address line gives a machine that boots and then corrupts one
# region; a /DTACK for an address nothing answers gives reads of $FFFF
# that look like dead RAM; a /ROME on a write drives the ROM against the
# CPU. Each of those is one character of Verilog.
#
# See tb/mutate-lib.sh for why this exists at all.
#
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh

MUT_TOP=gary5719
MUT_TB=tb/tb_gary5719.cpp
MUT_SRC="gary5719/gary5719.sv"
MUT_INC="common gary5719"

trap mut_cleanup EXIT
mut_init

# ---- the overlay: without this an Amiga cannot start -------------------

mutate "OVL does not map ROM to address 0" gary5719/gary5719.sv '
s = s.replace("wire rom_overlay = ovl & bank0;", "wire rom_overlay = 1\x27b0;")
'

mutate "OVL does not suppress chip RAM at 0" gary5719/gary5719.sv '
s = s.replace("wire ram_range  = (bank0 & ~ovl) | eram_range;",
              "wire ram_range  = bank0 | eram_range;")
'

# ---- decode boundaries ------------------------------------------------

# Chip RAM as a 4 MB bank instead of 2 MB: one address line.
mutate "chip RAM decoded 2 bits wide, not 3" gary5719/gary5719.sv '
s = s.replace("wire bank0 = (a[23:21] == 3\x27b000);",
              "wire bank0 = (a[23:22] == 2\x27b00);")
'

# Kickstart at $F00000 instead of $F80000.
mutate "Kickstart ROM window off by one bit" gary5719/gary5719.sv '
s = s.replace("wire rom_hi = (a[23:19] == 5\x27b11111);",
              "wire rom_hi = (a[23:20] == 4\x27b1111);")
'

mutate "register space overlaps the RTC" gary5719/gary5719.sv '
s = s.replace("wire reg_range = (a[23:17] == 7\x27b1101111);",
              "wire reg_range = (a[23:19] == 5\x27b11011);")
'

mutate "/VPA asserted for the whole of bank 5" gary5719/gary5719.sv '
s = s.replace("wire cia_range = bank5 & (a[20:17] == 4\x27b1111);",
              "wire cia_range = bank5;")
'

mutate "/BLS asserted in chip RAM too" gary5719/gary5719.sv '
s = s.replace("assign bls_n = ~bank6;", "assign bls_n = ~(bank6 | bank0);")
'

# ---- ROM is read-only --------------------------------------------------

mutate "ROM enabled on writes as well as reads" gary5719/gary5719.sv '
s = s.replace("assign rome_n = ~(rom_range & qual & prw);",
              "assign rome_n = ~(rom_range & qual);")
'

# ---- the qualifier -----------------------------------------------------

mutate "selects not qualified by /AS" gary5719/gary5719.sv '
s = s.replace("wire qual = ~as_n & dtack_n_int & ovr_n;",
              "wire qual = dtack_n_int & ovr_n;")
'

mutate "/OVR does not suppress the selects" gary5719/gary5719.sv '
s = s.replace("wire qual = ~as_n & dtack_n_int & ovr_n;",
              "wire qual = ~as_n & dtack_n_int;")
'

# ---- cycle termination -------------------------------------------------

mutate "/DTACK for every address, mapped or not" gary5719/gary5719.sv '
s = s.replace("""    wire dtack_want = ~as_n & ovr_n & dbr_n & xrdy & bgack_n
                    & dtack_device & vpa_n
                    & (~uds_n | ~lds_n);""",
"""    wire dtack_want = ~as_n & ovr_n & dbr_n & xrdy & bgack_n
                    & vpa_n
                    & (~uds_n | ~lds_n);""")
'

# NOT MUTATED, and this is not a gap: removing the `vpa_n` term from
# dtack_want changes nothing observable, because the CIA range is not in
# `dtack_device` either -- it is in bank 5, and dtack_device covers banks
# 0, 6 and 7 only. The term is deliberate belt-and-braces for anyone who
# later widens dtack_device, not load-bearing today, so there is no
# mutation that isolates it. The case it protects against IS covered,
# from the other side, by "/DTACK for every address, mapped or not".

mutate "/DBR ignored: CPU acknowledged during chipset DMA" gary5719/gary5719.sv '
s = s.replace("wire dtack_want = ~as_n & ovr_n & dbr_n & xrdy & bgack_n",
              "wire dtack_want = ~as_n & ovr_n & xrdy & bgack_n")
'

mutate "XRDY ignored: no wait states possible" gary5719/gary5719.sv '
s = s.replace("wire dtack_want = ~as_n & ovr_n & dbr_n & xrdy & bgack_n",
              "wire dtack_want = ~as_n & ovr_n & dbr_n & bgack_n")
'

mutate "/BGACK ignored: another master gets our /DTACK" gary5719/gary5719.sv '
s = s.replace("wire dtack_want = ~as_n & ovr_n & dbr_n & xrdy & bgack_n",
              "wire dtack_want = ~as_n & ovr_n & dbr_n & xrdy")
'

mutate "/DTACK held after the cycle ends" gary5719/gary5719.sv '
s = s.replace("wire dtack_n_int = ~(dtack_q & ~as_n);",
              "wire dtack_n_int = ~dtack_q;")
'

mutate "/DTACK for a cycle with no data strobe" gary5719/gary5719.sv '
s = s.replace("""                    & dtack_device & vpa_n
                    & (~uds_n | ~lds_n);""",
"""                    & dtack_device & vpa_n;""")
'

# ---- the rest ----------------------------------------------------------

mutate "RTC read and write enables swapped" gary5719/gary5719.sv '
s = s.replace("""    assign rtcr_n = ~(rtc_range & qual &  prw);
    assign rtcw_n = ~(rtc_range & qual & ~prw);""",
"""    assign rtcr_n = ~(rtc_range & qual & ~prw);
    assign rtcw_n = ~(rtc_range & qual &  prw);""")
'

mutate "video bus read and write buffers swapped" gary5719/gary5719.sv '
s = s.replace("""    assign cdr_n = ~(video_cycle &  prw);
    assign cdw_n = ~(video_cycle & ~prw);""",
"""    assign cdr_n = ~(video_cycle & ~prw);
    assign cdw_n = ~(video_cycle &  prw);""")
'

mutate "video buffers enabled during chipset DMA" gary5719/gary5719.sv '
s = s.replace("wire video_cycle = (ram_range | reg_range) & ~as_n & dbr_n;",
              "wire video_cycle = (ram_range | reg_range) & ~as_n;")
'

mutate "disk write enable inverted" gary5719/gary5719.sv '
s = s.replace("assign dkweb =  dkwe;", "assign dkweb = ~dkwe;")
'

mutate "MTR0D follows /MTR instead of latching" gary5719/gary5719.sv '
s = s.replace("assign mtr0d = mtr0_q;", "assign mtr0d = ~mtr_n;")
'

mutate "/KRES does not pull /RESET" gary5719/gary5719.sv '
s = s.replace("assign reset_pull = ~kres_n;", "assign reset_pull = 1\x27b0;")
'

mut_summary
