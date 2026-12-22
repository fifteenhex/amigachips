#!/usr/bin/env bash
# mutants-budgie.sh - the A1200's bus controller.
#
# The ones that matter are the /DBR mutations: holding every cycle off
# makes a machine with fast RAM no faster than one without, and holding
# none off puts the custom chips' addresses on a bus Alice is using.
# Neither stops the machine booting.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=budgie
MUT_TB=tb/tb_budgie.cpp
MUT_SRC="budgie/budgie.sv"
MUT_INC="budgie"
trap mut_cleanup EXIT
mut_init

# ---- /DBR ----------------------------------------------------------------

mutate "nothing waits for Alice" budgie/budgie.sv '
s = s.replace("    wire held = cycle & on_chip_bus & ~dbr_n;", "    wire held = 1\x27b0;")
'

mutate "everything waits for Alice, fast RAM included" budgie/budgie.sv '
s = s.replace("    wire held = cycle & on_chip_bus & ~dbr_n;",
              "    wire held = cycle & ~dbr_n;")
'

mutate "/DBR is read the wrong way round" budgie/budgie.sv '
s = s.replace("    wire held = cycle & on_chip_bus & ~dbr_n;",
              "    wire held = cycle & on_chip_bus & dbr_n;")
'

mutate "the CIAs are not on the chip bus" budgie/budgie.sv '
s = s.replace("    wire on_chip_bus = page_chip | page_rga | page_cia;",
              "    wire on_chip_bus = page_chip | page_rga;")
'

mutate "the custom chips are not on the chip bus" budgie/budgie.sv '
s = s.replace("    wire on_chip_bus = page_chip | page_rga | page_cia;",
              "    wire on_chip_bus = page_chip | page_cia;")
'

mutate "a held cycle is acknowledged anyway" budgie/budgie.sv '
s = s.replace("        if (!cycle || held)      dsack_n = SZ_NONE;",
              "        if (!cycle)              dsack_n = SZ_NONE;")
'

mutate "a held cycle still asserts its select" budgie/budgie.sv '
s = s.replace("    wire go = cycle & ~held;", "    wire go = cycle;")
'

mutate "nothing is told it is waiting" budgie/budgie.sv '
s = s.replace("    assign waiting = held;", "    assign waiting = 1\x27b0;")
'

# ---- the decode ----------------------------------------------------------

mutate "chip RAM is one page too big" budgie/budgie.sv '
s = s.replace("    wire page_chip   = in_24bit & (a23_16 <= 8\x27h1F);",
              "    wire page_chip   = in_24bit & (a23_16 <= 8\x27h20);")
'

mutate "PCMCIA memory space starts too low" budgie/budgie.sv '
s = s.replace("(a23_16 >= 8\x27h60) & (a23_16 <= 8\x27h9F)",
              "(a23_16 >= 8\x27h20) & (a23_16 <= 8\x27h9F)")
'

mutate "PCMCIA memory and I/O space overlap" budgie/budgie.sv '
s = s.replace("(a23_16 >= 8\x27h60) & (a23_16 <= 8\x27h9F)",
              "(a23_16 >= 8\x27h60) & (a23_16 <= 8\x27hA7)")
'

mutate "the clock port and Gayle swap" budgie/budgie.sv '
s = s.replace("""    wire page_clock  = in_24bit & (a23_16 == 8\x27hD8);
    wire page_gayle  = in_24bit & (a23_16 == 8\x27hDA);""",
"""    wire page_clock  = in_24bit & (a23_16 == 8\x27hDA);
    wire page_gayle  = in_24bit & (a23_16 == 8\x27hD8);""")
'

mutate "Gayle\x27s ID register answers across the whole page" budgie/budgie.sv '
s = s.replace("    wire page_gid    = in_24bit & (a23_16 == 8\x27hDE) & (a[15:12] == 4\x27h1);",
              "    wire page_gid    = in_24bit & (a23_16 == 8\x27hDE);")
'

mutate "the custom chips are decoded one page low" budgie/budgie.sv '
s = s.replace("    wire page_rga    = in_24bit & (a23_16 == 8\x27hDF);",
              "    wire page_rga    = in_24bit & (a23_16 == 8\x27hDE);")
'

mutate "the ROM reaches down over the autoconfig space" budgie/budgie.sv '
s = s.replace("    wire page_rom    = in_24bit & (a23_16 >= 8\x27hF8);",
              "    wire page_rom    = in_24bit & (a23_16 >= 8\x27hE8);")
'

mutate "the trapdoor window has no upper bound" budgie/budgie.sv '
s = s.replace("    wire page_fast = (a31_24 >= FAST_RAM_BASE) & (a31_24 <= FAST_RAM_TOP);",
              "    wire page_fast = (a31_24 >= FAST_RAM_BASE);")
'

mutate "the 24-bit map repeats in every bank" budgie/budgie.sv '
s = s.replace("    wire in_24bit = (a31_24 == 8\x27h00);", "    wire in_24bit = 1\x27b1;")
'

mutate "the two CIAs are told apart by the wrong lines" budgie/budgie.sv '
s = s.replace("""    assign ciaa_n = ~(go & page_cia & ~a[12]);
    assign ciab_n = ~(go & page_cia & ~a[13]);""",
"""    assign ciaa_n = ~(go & page_cia & ~a[13]);
    assign ciab_n = ~(go & page_cia & ~a[12]);""")
'

# ---- the overlay and the port sizes --------------------------------------

mutate "the overlay does not take chip RAM away" budgie/budgie.sv '
s = s.replace("    assign chipram_n    = ~(go & page_chip & ~overlay);",
              "    assign chipram_n    = ~(go & page_chip);")
'

mutate "there is no overlay" budgie/budgie.sv '
s = s.replace("    wire overlay = ovl & in_24bit & (a23_16 <= 8\x27h07);",
              "    wire overlay = 1\x27b0;")
'

mutate "the ROM is built as a 16-bit one" budgie/budgie.sv '
s = s.replace("    parameter int ROM_32BIT = 1", "    parameter int ROM_32BIT = 0")
'

mutate "PCMCIA I/O space is answered as 16 bits" budgie/budgie.sv '
s = s.replace("    wire answers_8  = page_cia | page_clock | page_pcm_io | page_gid;",
              "    wire answers_8  = page_cia | page_clock | page_gid;")
'

mutate "Gayle\x27s IDE window is answered as 32 bits" budgie/budgie.sv '
s = s.replace("""    wire answers_16 = page_rga | page_gayle
                    | page_pcm_m""",
"""    wire answers_16 = page_rga
                    | page_pcm_m""")
'

mutate "chip RAM answered as 16 bits, as Alice\x27s bus is" budgie/budgie.sv '
s = s.replace("""    wire answers_16 = page_rga | page_gayle""",
"""    wire answers_16 = (page_chip & ~overlay) | page_rga | page_gayle""")
s = s.replace("""    wire answers_32 = (page_chip & ~overlay)
                    | ((ROM_32BIT != 0)""",
"""    wire answers_32 = 1\x27b0
                    | ((ROM_32BIT != 0)""")
'

mutate "the 8-bit and 16-bit encodings swap" budgie/budgie.sv '
s = s.replace("""    localparam logic [1:0] SZ_8    = 2\x27b10;   // {DSACK1, DSACK0}
    localparam logic [1:0] SZ_16   = 2\x27b01;""",
"""    localparam logic [1:0] SZ_8    = 2\x27b01;   // {DSACK1, DSACK0}
    localparam logic [1:0] SZ_16   = 2\x27b10;""")
'

mutate "Budgie answers for a trapdoor card" budgie/budgie.sv '
s = s.replace("                    | ((ROM_32BIT != 0) & (page_rom | page_extrom | overlay));",
              "                    | ((ROM_32BIT != 0) & (page_rom | page_extrom | overlay)) | page_fast;")
'

mutate "the decode runs during DMA" budgie/budgie.sv '
s = s.replace("    wire cycle = ~as_n & bgack_n;", "    wire cycle = ~as_n;")
'

mutate "there is no address strobe test" budgie/budgie.sv '
s = s.replace("    wire cycle = ~as_n & bgack_n;", "    wire cycle = bgack_n;")
'

# ---- Alice's strobes, fanned out ----------------------------------------------
#
# From the A1200 Rev 2 pin table: _CAS, _RAS and _DWE come IN from
# Alice and the four byte lanes and two banks go out. The first
# mutation is the one that matters -- applying the CPU's size decode to
# Alice's own cycles fetches a quarter of every bitplane word.

mutate "Alice\x27s cycles take the CPU\x27s lane decode" budgie/budgie.sv '
s = s.replace("    wire [3:0] active = alice ? alice_lanes : lanes;",
              "    wire [3:0] active = lanes;")
'

mutate "every cycle takes all four lanes" budgie/budgie.sv '
s = s.replace("    wire [3:0] active = alice ? alice_lanes : lanes;",
              "    wire [3:0] active = 4\x27b1111;")
'

# ---- DRA(0): WHICH HALF of the 32-bit word Alice is talking to ----------
#
# Her own data bus is sixteen bits against the array\x27s thirty-two, so
# every access of hers is half a long word. The first two of these are
# a machine where every blit, every disk sector and every copper MOVE
# into chip RAM destroys the word next to the one it wrote; the rest
# read or write the wrong half.

mutate "Alice\x27s cycles take all four lanes, whatever DRA(0) says" budgie/budgie.sv '
s = s.replace("""    wire [3:0] alice_lanes = dra0 ? 4\x27b1100   // D15-D0:  offsets 2, 3
                                  : 4\x27b0011;  // D31-D16: offsets 0, 1""",
"""    wire [3:0] alice_lanes = 4\x27b1111;""")
'

mutate "the halves are the other way round" budgie/budgie.sv '
s = s.replace("""    wire [3:0] alice_lanes = dra0 ? 4\x27b1100   // D15-D0:  offsets 2, 3
                                  : 4\x27b0011;  // D31-D16: offsets 0, 1""",
"""    wire [3:0] alice_lanes = dra0 ? 4\x27b0011 : 4\x27b1100;""")
'

mutate "DRA(0) is ignored and one half is always used" budgie/budgie.sv '
s = s.replace("""    wire [3:0] alice_lanes = dra0 ? 4\x27b1100   // D15-D0:  offsets 2, 3
                                  : 4\x27b0011;  // D31-D16: offsets 0, 1""",
"""    wire [3:0] alice_lanes = 4\x27b0011;""")
'

mutate "the odd word is not moved to the half Alice can see" budgie/budgie.sv '
s = s.replace("    wire alice_odd       = alice & dra0;",
              "    wire alice_odd       = 1\x27b0;")
'

mutate "the move happens for the even word instead" budgie/budgie.sv '
s = s.replace("    wire alice_odd       = alice & dra0;",
              "    wire alice_odd       = alice & ~dra0;")
'

mutate "the direction of the move follows nothing" budgie/budgie.sv '
s = s.replace("""    wire alice_odd_read  = alice_odd &  we_in_n;   // memory -> Alice
    wire alice_odd_write = alice_odd & ~we_in_n;   // Alice  -> memory""",
"""    wire alice_odd_read  = alice_odd;
    wire alice_odd_write = alice_odd;""")
'

mutate "the direction of the move is backwards" budgie/budgie.sv '
s = s.replace("""    wire alice_odd_read  = alice_odd &  we_in_n;   // memory -> Alice
    wire alice_odd_write = alice_odd & ~we_in_n;   // Alice  -> memory""",
"""    wire alice_odd_read  = alice_odd & ~we_in_n;
    wire alice_odd_write = alice_odd &  we_in_n;""")
'

mutate "a read of the odd word moves the half Alice is already on" budgie/budgie.sv '
s = s.replace("""    assign ram_dout = alice_odd_read  ? {ram_din[15:0], 16\x27h0000}
                    : alice_odd_write ? {16\x27h0000, ram_din[31:16]}
                                      : cpu_din;""",
"""    assign ram_dout = alice_odd_read  ? {ram_din[31:16], 16\x27h0000}
                    : alice_odd_write ? {16\x27h0000, ram_din[31:16]}
                                      : cpu_din;""")
'

mutate "a write of the odd word sends the wrong half down" budgie/budgie.sv '
s = s.replace("""    assign ram_dout = alice_odd_read  ? {ram_din[15:0], 16\x27h0000}
                    : alice_odd_write ? {16\x27h0000, ram_din[31:16]}
                                      : cpu_din;""",
"""    assign ram_dout = alice_odd_read  ? {ram_din[15:0], 16\x27h0000}
                    : alice_odd_write ? {16\x27h0000, ram_din[15:0]}
                                      : cpu_din;""")
'

mutate "both halves are driven on a cycle of Alice\x27s" budgie/budgie.sv '
s = s.replace("""    assign ram_doe[1] = (ram_cycle & ~rw) | alice_odd_read;
    assign ram_doe[0] = (ram_cycle & ~rw) | alice_odd_write;""",
"""    assign ram_doe[1] = (ram_cycle & ~rw) | alice_odd;
    assign ram_doe[0] = (ram_cycle & ~rw) | alice_odd;""")
'

mutate "a CPU write drives only one half" budgie/budgie.sv '
s = s.replace("    assign ram_doe[1] = (ram_cycle & ~rw) | alice_odd_read;",
              "    assign ram_doe[1] = alice_odd_read;")
'

mutate "the lanes are numbered the other way up" budgie/budgie.sv '
s = s.replace("        assign cas_lane_n[b] = cas_in_n | ~active[3 - b];",
              "        assign cas_lane_n[b] = cas_in_n | ~active[b];")
'

mutate "SIZ = 00 is read as no bytes rather than four" budgie/budgie.sv '
s = s.replace("    wire [2:0] bytes = (siz == 2\x27b00) ? 3\x27d4 : 3\x27(siz);",
              "    wire [2:0] bytes = 3\x27(siz);")
'

mutate "the transfer always starts at offset 0" budgie/budgie.sv '
s = s.replace("            if (3\x27(b) >= 3\x27({1\x27b0, a1a0}) && 3\x27(b) < 3\x27({1\x27b0, a1a0}) + bytes)",
              "            if (3\x27(b) < bytes)")
'

mutate "a lane is strobed without Alice's /CAS" budgie/budgie.sv '
s = s.replace("        assign cas_lane_n[b] = cas_in_n | ~active[3 - b];",
              "        assign cas_lane_n[b] = ~active[3 - b];")
'

mutate "both banks are strobed at once" budgie/budgie.sv '
s = s.replace("    assign ras_bank_n[0] = ras_in_n | bank;\n    assign ras_bank_n[1] = ras_in_n | ~bank;",
              "    assign ras_bank_n[0] = ras_in_n;\n    assign ras_bank_n[1] = ras_in_n;")
'

mutate "the banks are swapped" budgie/budgie.sv '
s = s.replace("    assign ras_bank_n[0] = ras_in_n | bank;\n    assign ras_bank_n[1] = ras_in_n | ~bank;",
              "    assign ras_bank_n[0] = ras_in_n | ~bank;\n    assign ras_bank_n[1] = ras_in_n | bank;")
'

mutate "the data buffers stay on while Alice has the bus" budgie/budgie.sv '
s = s.replace("    assign oeb_n = ~(bgack_n & dbr_n & ~as_n);",
              "    assign oeb_n = ~(bgack_n & ~as_n);")
'

mutate "the data buffers are on with no cycle" budgie/budgie.sv '
s = s.replace("    assign oeb_n = ~(bgack_n & dbr_n & ~as_n);",
              "    assign oeb_n = ~(bgack_n & dbr_n);")
'

# ---- the data path ------------------------------------------------------------
#
# One buffer with a direction, between the CPU's 32-bit bus and the
# chip RAM's. The mutations are all the same shape: a buffer driving
# when it should not, which on a board is two output stages pushing
# against each other.

mutate "both sides are driven at once" budgie/budgie.sv '
s = s.replace("""    assign ram_doe[1] = (ram_cycle & ~rw) | alice_odd_read;
    assign ram_doe[0] = (ram_cycle & ~rw) | alice_odd_write;""",
"""    assign ram_doe[1] = ram_cycle | alice_odd_read;
    assign ram_doe[0] = ram_cycle | alice_odd_write;""")
'

mutate "the direction is inverted" budgie/budgie.sv '
s = s.replace("    assign cpu_doe  = ram_cycle &  rw;      // a read: memory to CPU",
              "    assign cpu_doe  = ram_cycle & ~rw;")
s = s.replace("""    assign ram_doe[1] = (ram_cycle & ~rw) | alice_odd_read;
    assign ram_doe[0] = (ram_cycle & ~rw) | alice_odd_write;""",
"""    assign ram_doe[1] = (ram_cycle & rw) | alice_odd_read;
    assign ram_doe[0] = (ram_cycle & rw) | alice_odd_write;""")
'

mutate "the data buffers stay on while Alice has the bus" budgie/budgie.sv '
s = s.replace("    assign oeb_n = ~(bgack_n & dbr_n & ~as_n);",
              "    assign oeb_n = ~(bgack_n & ~as_n);")
'

mutate "every cycle goes through the data path" budgie/budgie.sv '
s = s.replace("    wire ram_cycle = ~chipram_n;",
              "    wire ram_cycle = ~as_n & bgack_n;")
'

mutate "the two buses are crossed" budgie/budgie.sv '
s = s.replace("    assign cpu_dout = ram_din;", "    assign cpu_dout = cpu_din;")
s = s.replace("""                                       : cpu_din;""",
"""                                       : ram_din;""")
'

# NOT "CAS_XX_ is gated on the whole lane decode", because that cannot
# change anything: every size sets at least one lane -- SIZ=00 is four
# bytes and the others are one to three, so `|active` is always true.
# A mutation that cannot alter the behaviour is not a test. What CAN go
# wrong is gating it on who has the bus:
mutate "CAS_XX_ is strobed only while Alice has the bus" budgie/budgie.sv '
s = s.replace("    assign cas_xx_n = cas_in_n;", "    assign cas_xx_n = cas_in_n | dbr_n;")
'

mutate "CAS_XX_ is a lane rather than the don't-care" budgie/budgie.sv '
s = s.replace("    assign cas_xx_n = cas_in_n;", "    assign cas_xx_n = cas_in_n | ~active[0];")
'

mutate "CAS_XX_ is tied inactive" budgie/budgie.sv '
s = s.replace("    assign cas_xx_n = cas_in_n;", "    assign cas_xx_n = 1'"'"'b1;")
'

mutate "CAS_XX_ is inverted" budgie/budgie.sv '
s = s.replace("    assign cas_xx_n = cas_in_n;", "    assign cas_xx_n = ~cas_in_n;")
'

mut_summary
