#!/usr/bin/env bash
# mutants-agnus_blitter.sh - see tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=agnus_blitter
MUT_TB=tb/tb_agnus_blitter.cpp
MUT_SRC="agnus8367/agnus_blitter.sv"
MUT_INC="common agnus8367"
trap mut_cleanup EXIT
mut_init

mutate "minterm table indexed with the bits reversed" agnus8367/agnus_blitter.sv '
s = s.replace("                r[i] = f[{a[i], b[i], c[i]}];", "                r[i] = f[{c[i], b[i], a[i]}];")
'

mutate "minterm uses A and B only" agnus8367/agnus_blitter.sv '
s = s.replace("                r[i] = f[{a[i], b[i], c[i]}];", "                r[i] = f[{a[i], b[i], 1\x27b0}];")
'

mutate "BLTSIZE does not start the blit" agnus8367/agnus_blitter.sv '
s = s.replace("                    start  <= 1\x27b1;", "                    start  <= 1\x27b0;")
'

mutate "the modulo is added in bytes, not words" agnus8367/agnus_blitter.sv '
s = s.replace("        mod_words = {{5{m[15]}}, m[15:1]};", "        mod_words = {{4{m[15]}}, m[15:1], 1\x27b0};")
'

mutate "the destination pointer skips its last-word step" agnus8367/agnus_blitter.sv '
s = s.replace("? ptr[3] - 20\x27d1 - mod_words(modl[3])", "? ptr[3] - mod_words(modl[3])")
s = s.replace(": ptr[3] + 20\x27d1 + mod_words(modl[3]);", ": ptr[3] + mod_words(modl[3]);")
'

mutate "the first-word mask applies to every word" agnus8367/agnus_blitter.sv '
s = s.replace("                         & (first_word ? afwm : 16\x27hFFFF)",
              "                         & afwm")
'

mutate "the last-word mask applies to every word" agnus8367/agnus_blitter.sv '
s = s.replace("                         & (last_word  ? alwm : 16\x27hFFFF);",
              "                         & alwm;")
'

mutate "first and last word masks swapped" agnus8367/agnus_blitter.sv '
s = s.replace("""                         & (first_word ? afwm : 16\x27hFFFF)
                         & (last_word  ? alwm : 16\x27hFFFF);""",
"""                         & (first_word ? alwm : 16\x27hFFFF)
                         & (last_word  ? afwm : 16\x27hFFFF);""")
'

mutate "the A shift goes the wrong way" agnus8367/agnus_blitter.sv '
s = s.replace("                          : 16\x27( {prev, cur} >> sh);",
              "                          : 16\x27( {cur, prev} >> sh);")
'

mutate "no shift carry between words" agnus8367/agnus_blitter.sv '
s = s.replace("                    a_prev <= a_masked;", "                    a_prev <= 16\x27d0;")
'

mutate "the shift carry is cleared between lines" agnus8367/agnus_blitter.sv '
s = s.replace("""                        // minimig). Only the start of a blit clears them.
""", """                        // minimig). Only the start of a blit clears them.
                        a_prev <= 16\x27d0;
                        b_prev <= 16\x27d0;
""")
'

mutate "a new blit inherits the last one\x27s shift carry" agnus8367/agnus_blitter.sv '
s = s.replace("""                a_prev      <= 16\x27d0;
                b_prev      <= 16\x27d0;""", "")
'

mutate "BZERO is inverted" agnus8367/agnus_blitter.sv '
s = s.replace("    assign zero = ~any_nonzero;", "    assign zero = any_nonzero;")
'

mutate "no blit interrupt" agnus8367/agnus_blitter.sv '
s = s.replace("                        irq       <= 1\x27b1;", "                        irq       <= 1\x27b0;")
'

mutate "USEA ignored: an unused channel A does not take BLTADAT" agnus8367/agnus_blitter.sv '
s = s.replace("    wire [15:0] a_cur = usea ? a_in : adat;", "    wire [15:0] a_cur = a_in;")
'

mutate "USED ignored: nothing is ever written" agnus8367/agnus_blitter.sv '
s = s.replace("                    if (used && d_pend_v) begin", "                    if (1\x27b0 && d_pend_v) begin")
'
# ---- fill mode -----------------------------------------------------------

mutate "the fill chain is not applied" agnus8367/agnus_blitter.sv '
s = s.replace("                    d_pend      <= filled;", "                    d_pend      <= result;")
'

mutate "inclusive and exclusive fill swap" agnus8367/agnus_blitter.sv '
s = s.replace("""    wire [15:0] filled  = efe ? fchain[15:0]
                        : ife ? (fchain[15:0] | fill_in)
                              : fill_in;""",
"""    wire [15:0] filled  = efe ? (fchain[15:0] | fill_in)
                        : ife ? fchain[15:0]
                              : fill_in;""")
'

mutate "an unfilled blit is filled anyway" agnus8367/agnus_blitter.sv '
s = s.replace("""                        : ife ? (fchain[15:0] | fill_in)
                              : fill_in;""",
"""                        : (fchain[15:0] | fill_in);""")
'

mutate "the fill chain runs the wrong way along the word" agnus8367/agnus_blitter.sv '
s = s.replace("""        c[0] = ci ^ in[0];
        for (int j = 1; j < 16; j++)
            c[j] = c[j-1] ^ in[j];
        fill_chain = {c[15], c};        // {carry out, the chain}""",
"""        c[15] = ci ^ in[15];
        for (int j = 14; j >= 0; j--)
            c[j] = c[j+1] ^ in[j];
        fill_chain = {c[0], c};""")
'

mutate "the fill chain does not carry into the next word" agnus8367/agnus_blitter.sv '
s = s.replace("    wire        fill_ci = first_word ? fci : fill_cy;",
              "    wire        fill_ci = fci;")
'

mutate "FCI is ignored" agnus8367/agnus_blitter.sv '
s = s.replace("    wire       fci  = bltcon1[2];           // fill carry in",
              "    wire       fci  = 1\x27b0;                 // fill carry in")
'

mutate "BZERO is taken before the fill" agnus8367/agnus_blitter.sv '
s = s.replace("                    if (filled != 16\x27d0)", "                    if (result != 16\x27d0)")
'

# A LINE IS NEVER FILLED, and two separate things say so: the fill
# enables are gated by ~line, and line mode\x27s write path uses the
# minterm output directly rather than the fill stage. Either alone is
# enough, so the mutation removes both -- most lines have SUD or SUL
# set, which are EFE and IFE in a block blit, and a core that filled
# them would draw a solid wedge instead of a line.
mutate "a line blit fills" agnus8367/agnus_blitter.sv '
s = s.replace("""    wire       efe  = bltcon1[4] & ~line;   // exclusive fill
    wire       ife  = bltcon1[3] & ~line;   // inclusive fill""",
"""    wire       efe  = bltcon1[4];           // exclusive fill
    wire       ife  = bltcon1[3];           // inclusive fill""")
s = s.replace("""                        dma_dout <= result;
                        dma_req  <= 1\x27b1;
                    end
                    if (!(usec && line_write) || dma_ack) begin""",
"""                        dma_dout <= filled;
                        dma_req  <= 1\x27b1;
                    end
                    if (!(usec && line_write) || dma_ack) begin""")
'

# ---- line mode -----------------------------------------------------------
#
# Every one of these draws a line that is still a line, just the wrong
# one -- which is why the testbench compares pixel sets against an
# independent model of the algorithm rather than counting pixels.

mutate "a LINE blit is run as a block blit" agnus8367/agnus_blitter.sv '
s = s.replace("state       <= line ? ST_L1 : rd_first;", "state       <= rd_first;")
'

mutate "the accumulator adds the wrong modulo" agnus8367/agnus_blitter.sv '
s = s.replace("                    ptr[2]   <= ptr[2] + mod_words(sign ? modl[1] : modl[2]);",
              "                    ptr[2]   <= ptr[2] + mod_words(sign ? modl[2] : modl[1]);")
'

mutate "the accumulator does not accumulate" agnus8367/agnus_blitter.sv '
s = s.replace("                    ptr[2]   <= ptr[2] + mod_words(sign ? modl[1] : modl[2]);",
              "                    ptr[2]   <= ptr[2];")
'

mutate "the sign is taken from the pointer's top bit" agnus8367/agnus_blitter.sv '
s = s.replace("    wire        acc_sign = acc_next[15];", "    wire        acc_sign = acc_next[20];")
'

mutate "this pixel moves by the sign AFTER its own update" agnus8367/agnus_blitter.sv '
s = s.replace("                    sign_del <= sign;", "                    sign_del <= acc_sign;")
'

mutate "the always axis and the sometimes axis swap" agnus8367/agnus_blitter.sv '
s = s.replace("""    wire x_fwd = (sud & ~aul) | (~sud & ~sul & ~sign_del);
    wire x_rev = (sud &  aul) | (~sud &  sul & ~sign_del);""",
"""    wire x_fwd = (~sud & ~aul) | (sud & ~sul & ~sign_del);
    wire x_rev = (~sud &  aul) | (sud &  sul & ~sign_del);""")
'

mutate "AUL and SUL swap" agnus8367/agnus_blitter.sv '
s = s.replace("""    wire x_fwd = (sud & ~aul) | (~sud & ~sul & ~sign_del);
    wire x_rev = (sud &  aul) | (~sud &  sul & ~sign_del);""",
"""    wire x_fwd = (sud & ~sul) | (~sud & ~aul & ~sign_del);
    wire x_rev = (sud &  sul) | (~sud &  aul & ~sign_del);""")
'

mutate "the sometimes axis moves on every pixel" agnus8367/agnus_blitter.sv '
s = s.replace("""    wire y_fwd = (~sud & ~aul) | (sud & ~sul & ~sign_del);
    wire y_rev = (~sud &  aul) | (sud &  sul & ~sign_del);""",
"""    wire y_fwd = (~sud & ~aul) | (sud & ~sul);
    wire y_rev = (~sud &  aul) | (sud &  sul);""")
'

mutate "the word pointer steps whatever ASH is doing" agnus8367/agnus_blitter.sv '
s = s.replace("""    wire w_fwd = x_fwd & (ash == 4\x27hF);
    wire w_rev = x_rev & (ash == 4\x27h0);""",
"""    wire w_fwd = x_fwd;
    wire w_rev = x_rev;""")
'

mutate "the word pointer never steps, so a line stays in one word" agnus8367/agnus_blitter.sv '
s = s.replace("""    wire w_fwd = x_fwd & (ash == 4\x27hF);
    wire w_rev = x_rev & (ash == 4\x27h0);""",
"""    wire w_fwd = 1\x27b0;
    wire w_rev = 1\x27b0;""")
'

mutate "ASH does not move, so every pixel is in the same column" agnus8367/agnus_blitter.sv '
s = s.replace("""                        ash <= x_fwd ? ash + 4\x27d1
                             : x_rev ? ash - 4\x27d1
                                     : ash;""",
"""                        ash <= ash;""")
'

mutate "ASH moves the wrong way" agnus8367/agnus_blitter.sv '
s = s.replace("""                        ash <= x_fwd ? ash + 4\x27d1
                             : x_rev ? ash - 4\x27d1
                                     : ash;""",
"""                        ash <= x_fwd ? ash - 4\x27d1
                             : x_rev ? ash + 4\x27d1
                                     : ash;""")
'

mutate "the row step is the wrong modulo" agnus8367/agnus_blitter.sv '
s = s.replace("""                          + (y_fwd ? mod_words(modl[0]) : 20\x27d0)
                          - (y_rev ? mod_words(modl[0]) : 20\x27d0);""",
"""                          + (y_fwd ? mod_words(modl[3]) : 20\x27d0)
                          - (y_rev ? mod_words(modl[3]) : 20\x27d0);""")
'

mutate "the first pixel is written through the running pointer" agnus8367/agnus_blitter.sv '
s = s.replace("""                        ptr[0] <= first_lpix
                                ? ptr[3] + line_step
                                : ptr[0] + line_step;""",
"""                        ptr[0] <= ptr[0] + line_step;""")
'

mutate "the texture does not rotate" agnus8367/agnus_blitter.sv '
s = s.replace("                        bsh <= bsh - 4\x27d1;", "                        bsh <= bsh;")
'

mutate "the texture is not applied at all" agnus8367/agnus_blitter.sv '
s = s.replace("    wire [15:0] line_b     = {16{line_b_rot[0]}};",
              "    wire [15:0] line_b     = 16\x27hFFFF;")
'

mutate "the pixel bit is not shifted to ASH" agnus8367/agnus_blitter.sv '
s = s.replace("    wire [15:0] line_a = bshift(adat, 16\x27d0, ash, 1\x27b0);",
              "    wire [15:0] line_a = adat;")
'

mutate "one dot mode draws every pixel" agnus8367/agnus_blitter.sv '
s = s.replace("    wire line_write = ~sing | first_pixel;", "    wire line_write = 1\x27b1;")
'

mutate "one dot mode draws only the first pixel of the line" agnus8367/agnus_blitter.sv '
s = s.replace("                        first_pixel <= y_fwd | y_rev;",
              "                        first_pixel <= 1\x27b0;")
'

mutate "the line is one pixel short" agnus8367/agnus_blitter.sv '
s = s.replace("                        if (line_left <= 16\x27d1) begin\n                            state <= ST_IDLE;\n                            busy  <= 1\x27b0;\n                            irq   <= 1\x27b1;",
              "                        if (line_left <= 16\x27d2) begin\n                            state <= ST_IDLE;\n                            busy  <= 1\x27b0;\n                            irq   <= 1\x27b1;")
'

mutate "the free cycle is skipped" agnus8367/agnus_blitter.sv '
s = s.replace("""                ST_L3: begin""", """                ST_L3: begin
                    ptr[2] <= ptr[2] + 20\x27d1;""")
'

# THE DATA REGISTERS RUN C, B, A -- $070, $072, $074 -- which is what
# struct CUSTOM says and what this core had permuted. Every blit that
# takes a channel from its register rather than from memory, which
# includes the commonest one of all (a rectangle filled from BLTADAT),
# fills with somebody else's value.
mutate "the data registers run B, A, C" agnus8367/agnus_blitter.sv '
s = s.replace("""                if (addr == A_BLTCDAT[8:1])        cdat <= din;
                if (addr == A_BLTCDAT[8:1] + 8\x27d1) bdat <= din;
                if (addr == A_BLTCDAT[8:1] + 8\x27d2) adat <= din;""",
"""                if (addr == A_BLTCDAT[8:1])        bdat <= din;
                if (addr == A_BLTCDAT[8:1] + 8\x27d1) adat <= din;
                if (addr == A_BLTCDAT[8:1] + 8\x27d2) cdat <= din;""")
'

mutate "A and C swap" agnus8367/agnus_blitter.sv '
s = s.replace("""                if (addr == A_BLTCDAT[8:1])        cdat <= din;
                if (addr == A_BLTCDAT[8:1] + 8\x27d1) bdat <= din;
                if (addr == A_BLTCDAT[8:1] + 8\x27d2) adat <= din;""",
"""                if (addr == A_BLTCDAT[8:1])        adat <= din;
                if (addr == A_BLTCDAT[8:1] + 8\x27d1) bdat <= din;
                if (addr == A_BLTCDAT[8:1] + 8\x27d2) cdat <= din;""")
'


mutate "BLTSIZH does not start the blit" agnus8367/agnus_blitter.sv '
s = s.replace("""                        width  <= (din[10:0] == 11\x27d0)   ? 12\x27d2048  : {1\x27b0, din[10:0]};
                        start  <= 1\x27b1;""",
"""                        width  <= (din[10:0] == 11\x27d0)   ? 12\x27d2048  : {1\x27b0, din[10:0]};""")
'

mutate "BLTSIZV is ignored" agnus8367/agnus_blitter.sv '
s = s.replace("                        sizv <= din[14:0];", "                        sizv <= 15\x27d1;")
'

mutate "BLTCON0L writes the whole of BLTCON0" agnus8367/agnus_blitter.sv '
s = s.replace("                        bltcon0[7:0] <= din[7:0];", "                        bltcon0 <= din;")
'

mutate "BLTCON0L is ignored" agnus8367/agnus_blitter.sv '
s = s.replace("                        bltcon0[7:0] <= din[7:0];", "                        ;")
'

mutate "BLTSIZE width 0 is no words, not 64" agnus8367/agnus_blitter.sv '
s = s.replace("? 12\x27d64   :", "? 12\x27d1    :")
'

mutate "BLTSIZE height 0 is one line, not 1024" agnus8367/agnus_blitter.sv '
s = s.replace("? 16\x27d1024 :", "? 16\x27d1    :")
'

mutate "BLTSIZH width 0 is one word, not 2048" agnus8367/agnus_blitter.sv '
s = s.replace("? 12\x27d2048  :", "? 12\x27d1     :")
'

mutate "no idle cycles: one cycle a channel" agnus8367/agnus_blitter.sv '
s = s.replace("        pad_cycles = 2\x27(w_cycles - n_bus);", "        pad_cycles = 2\x27d0;")
'

mutate "a D-only blit takes three cycles a word" agnus8367/agnus_blitter.sv '
s = s.replace("            4\x27b0000, 4\x27b0001, 4\x27b0010, 4\x27b1000,", "            4\x27b0000, 4\x27b0010, 4\x27b1000,")
'

mutate "no pipeline: the D cycle writes this word, before the next is read" agnus8367/agnus_blitter.sv '
s = s.replace("""                    if (used && d_pend_v) begin
                        dma_wr   <= 1\x27b1;
                        dma_addr <= d_pend_addr;
                        dma_dout <= d_pend;""", """                    if (used) begin
                        dma_wr   <= 1\x27b1;
                        dma_addr <= ptr[3];
                        dma_dout <= filled;""")
'

mutate "LATCH does not ask for the next word's first cycle ahead (every word goes through PAD)" agnus8367/agnus_blitter.sv '
old = "if (pad_cycles == 2\x27d0 && !(word_left <= 12\x27d1 && line_left <= 16\x27d1)) begin"
assert old in s
s = s.replace(old, "if (1\x27b0) begin")
'

mutate "want is never set" agnus8367/agnus_blitter.sv '
old = "        if (busy && !line) begin\n            unique case (state)"
assert old in s
s = s.replace(old, "        if (1\x27b0) begin\n            unique case (state)")
'

mutate "want claims the HRM idle cycles (PAD)" agnus8367/agnus_blitter.sv '
old = "                ST_PAD:    want = (pad_left == 2\x27d0);"
assert old in s
s = s.replace(old, "                ST_PAD:    want = 1\x27b1;")
'

mutate "want is not set in LATCH" agnus8367/agnus_blitter.sv '
old = "                ST_LATCH:  want = (pad_cycles == 2\x27d0);"
assert old in s
s = s.replace(old, "                ST_LATCH:  want = 1\x27b0;")
'

mutate "want is not set in the D slot" agnus8367/agnus_blitter.sv '
old = "                ST_DSLOT:  want = used ? d_pend_v : 1\x27b1;"
assert old in s
s = s.replace(old, "                ST_DSLOT:  want = 1\x27b0;")
'

mutate "want is set in the first word's idle D slot" agnus8367/agnus_blitter.sv '
old = "                ST_DSLOT:  want = used ? d_pend_v : 1\x27b1;"
assert old in s
s = s.replace(old, "                ST_DSLOT:  want = 1\x27b1;")
'

mutate "fill mode adds no idle cycle" agnus8367/agnus_blitter.sv '
old = "wire fill_idle = (efe | ife) & used & ~usec;"
assert old in s
s = s.replace(old, "wire fill_idle = 1\x27b0;")
'

mutate "the fill idle cycle is added with C in use too" agnus8367/agnus_blitter.sv '
old = "wire fill_idle = (efe | ife) & used & ~usec;"
assert old in s
s = s.replace(old, "wire fill_idle = (efe | ife) & used;")
'

mutate "the fill idle cycle is added without D" agnus8367/agnus_blitter.sv '
old = "wire fill_idle = (efe | ife) & used & ~usec;"
assert old in s
s = s.replace(old, "wire fill_idle = (efe | ife) & ~usec;")
'

mutate "only inclusive fill adds the idle cycle" agnus8367/agnus_blitter.sv '
old = "wire fill_idle = (efe | ife) & used & ~usec;"
assert old in s
s = s.replace(old, "wire fill_idle = ife & used & ~usec;")
'

mutate "only exclusive fill adds the idle cycle" agnus8367/agnus_blitter.sv '
old = "wire fill_idle = (efe | ife) & used & ~usec;"
assert old in s
s = s.replace(old, "wire fill_idle = efe & used & ~usec;")
'

mut_summary
