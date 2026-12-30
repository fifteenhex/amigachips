#!/usr/bin/env bash
# mutants-fatgary.sh - the A3000/A4000 bus controller.
#
# A decoder's failure modes are all off-by-one-page and all look like
# memory corruption in one region rather than a machine that does not
# boot, so the sweep has to be a sweep. The port size mutations matter
# just as much: answering 32-bit for an 8-bit CIA reads four registers
# at once and gets the value of one.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=fatgary
MUT_TB=tb/tb_fatgary.cpp
MUT_SRC="fatgary/fatgary.sv"
MUT_INC="fatgary"
trap mut_cleanup EXIT
mut_init

# ---- the decode ----------------------------------------------------------

mutate "chip RAM is one page too big" fatgary/fatgary.sv '
s = s.replace("    wire page_chip     = in_24bit & (a23_16 <= 8\x27h1F);",
              "    wire page_chip     = in_24bit & (a23_16 <= 8\x27h20);")
'

mutate "chip RAM is one page too small" fatgary/fatgary.sv '
s = s.replace("    wire page_chip     = in_24bit & (a23_16 <= 8\x27h1F);",
              "    wire page_chip     = in_24bit & (a23_16 <= 8\x27h1E);")
'

mutate "Zorro II space reaches into the CIAs" fatgary/fatgary.sv '
s = s.replace("(a23_16 >= 8\x27h20) & (a23_16 <= 8\x27h9F)",
              "(a23_16 >= 8\x27h20) & (a23_16 <= 8\x27hBF)")
'

mutate "slow RAM runs up to the clock" fatgary/fatgary.sv '
s = s.replace("(a23_16 >= 8\x27hC0) & (a23_16 <= 8\x27hD7)",
              "(a23_16 >= 8\x27hC0) & (a23_16 <= 8\x27hDB)")
'

mutate "the clock and the SCSI board swap" fatgary/fatgary.sv '
s = s.replace("""    wire page_rtc      = in_24bit & (a23_16 == 8\x27hDC);
    wire page_scsi     = in_24bit & (a23_16 == 8\x27hDD);""",
"""    wire page_rtc      = in_24bit & (a23_16 == 8\x27hDD);
    wire page_scsi     = in_24bit & (a23_16 == 8\x27hDC);""")
'

mutate "the custom chips and Gary swap" fatgary/fatgary.sv '
s = s.replace("""    wire page_gary     = in_24bit & (a23_16 == 8\x27hDE);
    wire page_rga      = in_24bit & (a23_16 == 8\x27hDF);""",
"""    wire page_gary     = in_24bit & (a23_16 == 8\x27hDF);
    wire page_rga      = in_24bit & (a23_16 == 8\x27hDE);""")
'

mutate "the ROM starts one page early, over the autoconfig space" fatgary/fatgary.sv '
s = s.replace("    wire page_rom      = in_24bit & (a23_16 >= 8\x27hF8);",
              "    wire page_rom      = in_24bit & (a23_16 >= 8\x27hF0);")
'

mutate "the extended ROM window reaches the Kickstart" fatgary/fatgary.sv '
# $FE rather than $FF: a "<= $FF" comparison is constant and
# Verilator refuses to build it, which would make the mutation BROKEN
# rather than a test of anything.
s = s.replace("(a23_16 >= 8\x27hF0) & (a23_16 <= 8\x27hF7)",
              "(a23_16 >= 8\x27hF0) & (a23_16 <= 8\x27hFE)")
'

mutate "the 24-bit map is decoded in every 16 MB bank" fatgary/fatgary.sv '
s = s.replace("    wire in_24bit = (a31_24 == 8\x27h00);", "    wire in_24bit = 1\x27b1;")
'

mutate "motherboard RAM runs past its window" fatgary/fatgary.sv '
s = s.replace("    wire page_mbram  = (a31_24 >= MB_RAM_BASE) & (a31_24 <= MB_RAM_TOP);",
              "    wire page_mbram  = (a31_24 >= MB_RAM_BASE);")
'

mutate "Zorro III space starts too low" fatgary/fatgary.sv '
s = s.replace("    parameter logic [31:24] ZORRO3_BASE = 8\x27h10,",
              "    parameter logic [31:24] ZORRO3_BASE = 8\x27h08,")
'

# ---- the CIAs ------------------------------------------------------------

mutate "the two CIAs are told apart by the wrong address lines" fatgary/fatgary.sv '
s = s.replace("""    assign ciaa_n = ~(cycle & page_cia & ~a[12]);
    assign ciab_n = ~(cycle & page_cia & ~a[13]);""",
"""    assign ciaa_n = ~(cycle & page_cia & ~a[13]);
    assign ciab_n = ~(cycle & page_cia & ~a[12]);""")
'

mutate "the whole CIA page selects CIA-A" fatgary/fatgary.sv '
s = s.replace("    assign ciaa_n = ~(cycle & page_cia & ~a[12]);",
              "    assign ciaa_n = ~(cycle & page_cia);")
'

# ---- the overlay ---------------------------------------------------------

mutate "the overlay does not take chip RAM away" fatgary/fatgary.sv '
s = s.replace("    assign chipram_n  = ~(cycle & page_chip & ~overlay);",
              "    assign chipram_n  = ~(cycle & page_chip);")
'

mutate "the overlay covers the whole of chip RAM" fatgary/fatgary.sv '
s = s.replace("    wire overlay = ovl & in_24bit & (a23_16 <= 8\x27h07);",
              "    wire overlay = ovl & in_24bit & (a23_16 <= 8\x27h1F);")
'

mutate "there is no overlay at all" fatgary/fatgary.sv '
s = s.replace("    wire overlay = ovl & in_24bit & (a23_16 <= 8\x27h07);",
              "    wire overlay = 1\x27b0;")
'

# ---- the port size -------------------------------------------------------

mutate "the custom chips are answered as a 32-bit port" fatgary/fatgary.sv '
s = s.replace("    wire answers_16 = (page_chip & ~overlay) | page_slow | page_rga;",
              "    wire answers_16 = (page_chip & ~overlay) | page_slow;")
'

mutate "the CIAs are answered as a 16-bit port" fatgary/fatgary.sv '
s = s.replace("    wire answers_8  = page_cia | page_rtc | page_scsi | page_gary;",
              "    wire answers_8  = page_rtc | page_scsi | page_gary;")
'

mutate "the 8-bit and 16-bit /DSACK encodings swap" fatgary/fatgary.sv '
s = s.replace("""    localparam logic [1:0] SZ_8  = 2\x27b10;   // {DSACK1, DSACK0}
    localparam logic [1:0] SZ_16 = 2\x27b01;""",
"""    localparam logic [1:0] SZ_8  = 2\x27b01;   // {DSACK1, DSACK0}
    localparam logic [1:0] SZ_16 = 2\x27b10;""")
'

mutate "Fat Gary answers for the Zorro bus as well" fatgary/fatgary.sv '
s = s.replace("    wire answers_16 = (page_chip & ~overlay) | page_slow | page_rga;",
              "    wire answers_16 = (page_chip & ~overlay) | page_slow | page_rga | page_zorro2 | page_zorro3;")
'

mutate "something is acknowledged between cycles" fatgary/fatgary.sv '
s = s.replace("        if (!cycle)        dsack_n = SZ_NONE;",
              "        if (1\x27b0)         dsack_n = SZ_NONE;")
'

# ---- the timeout and the registers ---------------------------------------

mutate "the timeout fires immediately" fatgary/fatgary.sv '
s = s.replace("            if (timer >= CW\x27(TIMEOUT))", "            if (1\x27b1)")
'

mutate "the timeout never fires" fatgary/fatgary.sv '
s = s.replace("            if (timer >= CW\x27(TIMEOUT))", "            if (1\x27b0)")
'

mutate "TOENB does not gate the timeout" fatgary/fatgary.sv '
s = s.replace("    assign berr_n = ~(timed_out & toenb);", "    assign berr_n = ~timed_out;")
'

mutate "TOENB comes up disabled" fatgary/fatgary.sv '
s = s.replace("            toenb       <= 1\x27b1;", "            toenb       <= 1\x27b0;")
'

mutate "/BERR is left asserted after the cycle" fatgary/fatgary.sv '
s = s.replace("""            timer     <= \x27 0;
            timed_out <= 1\x27b0;
        end else if (!timed_out) begin""".replace("\x27 0", "\x270"),
"""            timer     <= \x270;
        end else if (!timed_out) begin""")
'

mutate "the undriven bits of TOENB read as zero" fatgary/fatgary.sv '
s = s.replace("dout = {toenb, 7\x27b1111111};", "dout = {toenb, 7\x27b0000000};")
'

mutate "the undriven bits of the rekick flag read as zero" fatgary/fatgary.sv '
s = s.replace("dout = {coldstart_q, 7\x27b1111111};", "dout = {coldstart_q, 7\x27b0000000};")
'

mutate "TOENB and the rekick flag are the same register" fatgary/fatgary.sv '
s = s.replace("    wire sel_coldstart = cycle & page_gary & (a[15:0] == 16\x27h0002);",
              "    wire sel_coldstart = cycle & page_gary & (a[15:0] == 16\x27h0001);")
'

mutate "the registers answer anywhere in the page" fatgary/fatgary.sv '
s = s.replace("    wire sel_toenb     = cycle & page_gary & (a[15:0] == 16\x27h0001);",
              "    wire sel_toenb     = cycle & page_gary;")
'

mutate "a read writes the registers too" fatgary/fatgary.sv '
s = s.replace("            if (~rw && sel_toenb)     toenb       <= din[7];",
              "            if (sel_toenb)            toenb       <= din[7];")
'

# ---- DMA -----------------------------------------------------------------

mutate "the decode runs during DMA as well" fatgary/fatgary.sv '
s = s.replace("    wire cycle = ~as_n & bgack_n;", "    wire cycle = ~as_n;")
'

mutate "there is no address strobe test" fatgary/fatgary.sv '
s = s.replace("    wire cycle = ~as_n & bgack_n;", "    wire cycle = bgack_n;")
'

# ---- /RAMSLOT and /FPUCS -----------------------------------------------------
#
# Both from the A4000/A3000 Hardware Developer Notes. /RAMSLOT is the
# one select here that is deliberately NOT gated on /AS, so the
# mutations go in both directions: gating it costs a local bus card the
# time the signal exists to buy, and ungating /BGACK hands it somebody
# else's address.

mutate "/RAMSLOT is gated on the cycle like every other select" fatgary/fatgary.sv '
s = s.replace("    assign ramslot_n = ~(page_ramslot & bgack_n);",
              "    assign ramslot_n = ~(page_ramslot & cycle);")
'

mutate "/RAMSLOT answers during somebody else's DMA" fatgary/fatgary.sv '
s = s.replace("    assign ramslot_n = ~(page_ramslot & bgack_n);",
              "    assign ramslot_n = ~page_ramslot;")
'

mutate "the local bus window is a byte too big" fatgary/fatgary.sv '
s = s.replace("    wire page_ramslot = (a31_24 >= 8\x27h08) & (a31_24 <= 8\x27h0F);",
              "    wire page_ramslot = (a31_24 >= 8\x27h07) & (a31_24 <= 8\x27h0F);")
'

mutate "the local bus window runs to the top of memory" fatgary/fatgary.sv '
s = s.replace("    wire page_ramslot = (a31_24 >= 8\x27h08) & (a31_24 <= 8\x27h0F);",
              "    wire page_ramslot = (a31_24 >= 8\x27h08);")
'

mutate "/FPUCS ignores the CPU space type" fatgary/fatgary.sv '
s = s.replace("""    assign fpucs_n = ~(cycle & cpu_space
                       & (a[19:16] == CPU_SPACE_COPRO)
                       & (a[15:13] == CPID_FPU));""",
"""    assign fpucs_n = ~(cycle & cpu_space
                       & (a[15:13] == CPID_FPU));""")
'

mutate "/FPUCS ignores the coprocessor ID" fatgary/fatgary.sv '
s = s.replace("""    assign fpucs_n = ~(cycle & cpu_space
                       & (a[19:16] == CPU_SPACE_COPRO)
                       & (a[15:13] == CPID_FPU));""",
"""    assign fpucs_n = ~(cycle & cpu_space
                       & (a[19:16] == CPU_SPACE_COPRO));""")
'

mutate "/FPUCS answers outside CPU space" fatgary/fatgary.sv '
s = s.replace("    wire cpu_space = (fc == 3\x27b111);", "    wire cpu_space = 1\x27b1;")
'

mutate "the FPU is coprocessor 2" fatgary/fatgary.sv '
s = s.replace("    localparam logic [2:0] CPID_FPU        = 3\x27d1;",
              "    localparam logic [2:0] CPID_FPU        = 3\x27d2;")
'

# ---- the clocks ---------------------------------------------------------------
#
# The pin table says this chip distributes the machine's timing, so
# these are mutations of a dead machine rather than a wrong answer. The
# E clock is the one with a SHAPE: four 7M clocks high and six low, and
# a symmetrical divide by ten clocks the CIAs at the right rate while
# violating their timing.

mutate "E is a symmetrical divide by ten" fatgary/fatgary.sv '
s = s.replace("                eclk_q <= (ecount >= 4\x27d6);",
              "                eclk_q <= (ecount >= 4\x27d5);")
'

mutate "E is high for six and low for four" fatgary/fatgary.sv '
s = s.replace("                eclk_q <= (ecount >= 4\x27d6);",
              "                eclk_q <= (ecount < 4\x27d6);")
'

mutate "E counts crystal clocks, not 7M ones" fatgary/fatgary.sv '
s = s.replace("            if (c7m & ~c7m_q) begin      // a rising edge of 7M",
              "            if (1\x27b1) begin")
'

mutate "E never wraps" fatgary/fatgary.sv '
s = s.replace("                ecount <= (ecount == 4\x27d9) ? 4\x27d0 : ecount + 4\x27d1;",
              "                ecount <= ecount + 4\x27d1;")
'

mutate "7M and the colour clock are swapped" fatgary/fatgary.sv '
s = s.replace("    assign c7m  = clkdiv[0];\n    assign cck  = clkdiv[1];",
              "    assign c7m  = clkdiv[1];\n    assign cck  = clkdiv[0];")
'

mutate "CDAC is 7M itself, not shifted" fatgary/fatgary.sv '
s = s.replace("    assign cdac = ~clkdiv[0];            // 7M shifted by half its period",
              "    assign cdac = clkdiv[0];")
'

mutate "CCKQ runs at 7M rather than the colour clock" fatgary/fatgary.sv '
s = s.replace("    assign cckq = clkdiv[1] ^ clkdiv[0]; // the colour clock, quarter late",
              "    assign cckq = clkdiv[0];")
'

mutate "XCLKEN is read the wrong way round" fatgary/fatgary.sv '
s = s.replace("    assign xclk_sel = ~xclken_n;", "    assign xclk_sel = xclken_n;")
'

mutate "the byte strobe order is reversed" fatgary/fatgary.sv '
s = s.replace("        assign byte_ds_n[b] = ~(ds_active & lanes[3 - b]);",
              "        assign byte_ds_n[b] = ~(ds_active & lanes[b]);")
'

mutate "SIZ = 00 is read as nothing rather than four" fatgary/fatgary.sv '
s = s.replace("    wire [2:0] siz_bytes = (siz == 2'"'"'b00) ? 3'"'"'d4 : 3'"'"'(siz);",
              "    wire [2:0] siz_bytes = 3'"'"'(siz);")
'

mutate "the offset is ignored: strobes start at zero" fatgary/fatgary.sv '
s = s.replace("            if (3'"'"'(b) >= 3'"'"'({1'"'"'b0, a1a0}) && 3'"'"'(b) < 3'"'"'({1'"'"'b0, a1a0}) + siz_bytes)",
              "            if (3'"'"'(b) < siz_bytes)")
'

mutate "the size is ignored: one strobe a cycle" fatgary/fatgary.sv '
s = s.replace("            if (3'"'"'(b) >= 3'"'"'({1'"'"'b0, a1a0}) && 3'"'"'(b) < 3'"'"'({1'"'"'b0, a1a0}) + siz_bytes)",
              "            if (3'"'"'(b) == 3'"'"'({1'"'"'b0, a1a0}))")
'

mutate "the strobe sum wraps in two bits" fatgary/fatgary.sv '
s = s.replace("3'"'"'(b) < 3'"'"'({1'"'"'b0, a1a0}) + siz_bytes)",
              "2'"'"'(b) < a1a0 + 2'"'"'(siz_bytes))")
'

mutate "a byte strobe does not wait for the data phase" fatgary/fatgary.sv '
s = s.replace("    wire ds_active = cycle & ~ds_n;", "    wire ds_active = cycle;")
'

mutate "a byte strobe ignores the cycle entirely" fatgary/fatgary.sv '
s = s.replace("    wire ds_active = cycle & ~ds_n;", "    wire ds_active = ~ds_n;")
'

# NOT "the one data pin carries bit 0 rather than bit 7". The pin is
# in fatgary_pins.sv and this suite drives the CORE, so a change in
# the wrapper cannot reach the testbench -- which is the honest
# limit doc/pads.md already states: a pad layer is linted as a top
# module and is not simulated. The claim that the register bit sits
# on D31 rests on the schematic (the bus-index column against pin
# 71 reads 31), not on a test.

# THE OUTPUT ENABLE. The register byte cannot say "that is not mine":
# TOENB clear reads $00 and so does every address this chip does not
# own, and the $DE page is shared with Ramsey. Each of these is a chip
# driving the bus over somebody else's register, or not driving it over
# its own.
mutate "the chip answers for the whole page" fatgary/fatgary.sv '
s = s.replace("    assign dout_oe = rw & (sel_toenb | sel_coldstart);",
              "    assign dout_oe = rw & cycle & page_gary;")
'

mutate "the chip never says it is answering" fatgary/fatgary.sv '
s = s.replace("    assign dout_oe = rw & (sel_toenb | sel_coldstart);",
              "    assign dout_oe = 1\x27b0;")
'

mutate "a write drives the bus too" fatgary/fatgary.sv '
s = s.replace("    assign dout_oe = rw & (sel_toenb | sel_coldstart);",
              "    assign dout_oe = sel_toenb | sel_coldstart;")
'

mutate "only TOENB is answered for" fatgary/fatgary.sv '
s = s.replace("    assign dout_oe = rw & (sel_toenb | sel_coldstart);",
              "    assign dout_oe = rw & sel_toenb;")
'

mut_summary
