#!/usr/bin/env bash
# mutants-kbd6570.sh - the keyboard's microcontroller.
#
# The first two are the ones that matter: the data on the wire is the
# keycode rotated left one bit and inverted, and a missed handshake must
# make the keyboard resend. Get either wrong and the symptom appears
# somewhere else entirely -- a keymap that looks scrambled, or keys that
# go missing under load.
#
# See tb/mutate-lib.sh for why this exists.
# SPDX-License-Identifier: GPL-2.0-only
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutate-lib.sh
MUT_TOP=kbd6570
MUT_TB=tb/tb_kbd6570.cpp
MUT_SRC="kbd6570/kbd6570.sv"
MUT_INC="common kbd6570"
trap mut_cleanup EXIT
mut_init

mutate "the raw keycode is sent, not the encoded one" kbd6570/kbd6570.sv '
s = s.replace("        encode = ~{code[6:0], code[7]};", "        encode = code;")
'

mutate "encoded but not inverted" kbd6570/kbd6570.sv '
s = s.replace("        encode = ~{code[6:0], code[7]};", "        encode = {code[6:0], code[7]};")
'

mutate "inverted but not rotated" kbd6570/kbd6570.sv '
s = s.replace("        encode = ~{code[6:0], code[7]};", "        encode = ~code;")
'

mutate "rotated the other way" kbd6570/kbd6570.sv '
s = s.replace("        encode = ~{code[6:0], code[7]};", "        encode = ~{code[0], code[7:1]};")
'

mutate "shifted out LSB first" kbd6570/kbd6570.sv '
s = s.replace("                kdat_pull <= ~shifter[7];", "                kdat_pull <= ~shifter[0];")
s = s.replace("                    shifter   <= {shifter[6:0], 1\x27b0};",
              "                    shifter   <= {1\x27b0, shifter[7:1]};")
'

mutate "KDAT not inverted: the line is driven the wrong way" kbd6570/kbd6570.sv '
s = s.replace("                kdat_pull <= ~shifter[7];", "                kdat_pull <= shifter[7];")
'

mutate "seven bits sent, not eight" kbd6570/kbd6570.sv '
s = s.replace("                    xmit      <= encode({key_up, key_code});\n                    bits_left <= 4\x27d8;",
              "                    xmit      <= encode({key_up, key_code});\n                    bits_left <= 4\x27d7;")
'

mutate "no handshake wait: the next key goes straight out" kbd6570/kbd6570.sv '
s = s.replace("""                        state     <= ST_WAIT_ACK;
                        kclk_pull <= 1\x27b0;""",
"""                        state     <= ST_IDLE;
                        kclk_pull <= 1\x27b0;""")
'

mutate "a missed handshake does not resend" kbd6570/kbd6570.sv '
s = s.replace("""                    if (!syncing) begin
                        code_lost  <= 1\x27b1;
                        f9_pending <= 1\x27b1;""",
"""                    if (!syncing) begin
                        code_lost  <= 1\x27b1;
                        f9_pending <= 1\x27b0;""")
s = s.replace("""                            resend_pending <= 1\x27b1;
                            resend_byte    <= xmit;""",
"""                            resend_byte    <= xmit;""")
'

mutate "the code-lost flag is never set" kbd6570/kbd6570.sv '
s = s.replace("                    code_lost <= 1\x27b1;", "                    code_lost <= 1\x27b0;")
s = s.replace("                        code_lost  <= 1\x27b1;", "                        code_lost  <= 1\x27b0;")
'

mutate "the code-lost flag is never cleared" kbd6570/kbd6570.sv '
s = s.replace("""                    code_lost <= 1\x27b0;
                    syncing   <= 1\x27b0;
                    state     <= ST_ACK_END;""",
"""                    syncing   <= 1\x27b0;
                    state     <= ST_ACK_END;""")
'

# ---- the HRM's out-of-sync recovery --------------------------------------
#
# A missed handshake is answered with single 1 bits until the computer
# answers one, then $F9, then THE SAME CODE. The last step is the one
# qemu-amiga needed: without it a lost key RELEASE is a key AmigaOS
# believes is still down, and it repeats until another key is pressed.

mutate "a missed handshake sends F9 at once, without resyncing" kbd6570/kbd6570.sv '
s = s.replace("""                    syncing   <= 1\x27b1;
                    state     <= ST_IDLE;""",
"""                    syncing   <= 1\x27b0;
                    state     <= ST_IDLE;""")
'

mutate "the lost code is not retransmitted" kbd6570/kbd6570.sv '
s = s.replace("""                            resend_pending <= 1\x27b1;
                            resend_byte    <= xmit;""",
"""                            resend_byte    <= xmit;""")
'

mutate "the retransmission is the wrong byte" kbd6570/kbd6570.sv '
s = s.replace("                    shifter    <= resend_byte;", "                    shifter    <= encode(8\x27hF9);")
'

mutate "an unanswered F9 replaces the code it announces" kbd6570/kbd6570.sv '
s = s.replace("                        if (!resend_pending) begin", "                        if (1\x27b1) begin")
'

mutate "the resync bit is a 0, not a 1" kbd6570/kbd6570.sv '
s = s.replace("""                    // One 1 bit: KDAT low across one KCLK pulse.
                    shifter   <= 8\x27h00;""",
"""                    shifter   <= 8\x27hFF;""")
'

mutate "a resync bit is a whole byte" kbd6570/kbd6570.sv '
s = s.replace("""                    shifter   <= 8\x27h00;
                    bits_left <= 4\x27d1;""",
"""                    shifter   <= 8\x27h00;
                    bits_left <= 4\x27d8;""")
'

mutate "a handshake does not end the resync" kbd6570/kbd6570.sv '
s = s.replace("""                    code_lost <= 1\x27b0;
                    syncing   <= 1\x27b0;""",
"""                    code_lost <= 1\x27b0;""")
'

mutate "power-up sends at once, without waiting to be answered" kbd6570/kbd6570.sv '
s = s.replace("            syncing    <= 1\x27b1;", "            syncing    <= 1\x27b0;")
'

mutate "a power-up resync cries wolf with F9" kbd6570/kbd6570.sv '
s = s.replace("                    if (!syncing) begin", "                    if (1\x27b1) begin")
'

mutate "the handshake is read the wrong way round" kbd6570/kbd6570.sv '
s = s.replace("                if (!kdat_in && !kdat_pull) begin", "                if (kdat_in && !kdat_pull) begin")
'

mutate "no power-up key stream" kbd6570/kbd6570.sv '
s = s.replace("            powerup    <= PU_START;", "            powerup    <= PU_DONE;")
'

mutate "the power-up stream is not terminated" kbd6570/kbd6570.sv '
s = s.replace("                end else if (powerup == PU_END) begin",
              "                end else if (powerup == PU_END && 1\x27b0) begin")
'

mutate "the reset warning does not pull KCLK" kbd6570/kbd6570.sv '
s = s.replace("""            ST_RESET_WARN: begin
                // KCLK held low for 500 ms. Software gets this long to
                // save itself.
                kclk_pull <= 1\x27b1;""",
"""            ST_RESET_WARN: begin
                kclk_pull <= 1\x27b0;""")
'

mutate "the reset warning is released at once" kbd6570/kbd6570.sv '
s = s.replace("                if (us_cnt >= us(RESET_HOLD_US)) begin\n                    state  <= ST_IDLE;",
              "                if (1\x27b1) begin\n                    state  <= ST_IDLE;")
'

mutate "a key is not acknowledged, so it is sent forever" kbd6570/kbd6570.sv '
s = s.replace("                    key_ack   <= 1\x27b1;", "                    key_ack   <= 1\x27b0;")
'

# ---- the next byte waits for the acknowledge to END ----------------------
#
# Both ends of KDAT are open collector, so a keyboard that began
# clocking the next byte while the computer was still pulling the line
# down would have every one bit of it eaten -- and the acknowledge for
# that byte would be over before the keyboard asked for one, so it would
# wait the full timeout and resend. With a real Kickstart at the other
# end that showed up as the third keycode of every burst coming back as
# $F9, and a key that repeats until another is pressed.

mutate "the next byte starts before the acknowledge ends" kbd6570/kbd6570.sv '
s = s.replace("""                    syncing   <= 1\x27b0;
                    state     <= ST_ACK_END;""",
"""                    syncing   <= 1\x27b0;
                    state     <= ST_IDLE;""")
'

mutate "the wait for the line is on the wrong level" kbd6570/kbd6570.sv '
s = s.replace("""                kclk_pull <= 1\x27b0;
                kdat_pull <= 1\x27b0;
                if (kdat_in) begin
                    state  <= ST_IDLE;
                    us_cnt <= \x270;
                end else if (us_cnt >= us(HANDSHAKE_US)) begin
                    code_lost <= 1\x27b1;""",
"""                kclk_pull <= 1\x27b0;
                kdat_pull <= 1\x27b0;
                if (!kdat_in) begin
                    state  <= ST_IDLE;
                    us_cnt <= \x270;
                end else if (us_cnt >= us(HANDSHAKE_US)) begin
                    code_lost <= 1\x27b1;""")
'

mutate "the bit changes on the rising edge the CIA samples" kbd6570/kbd6570.sv '
s = s.replace("                if (us_cnt >= us(CLK_HIGH_US / 2))\n                    kdat_pull <= ~shifter[7];",
              "                kdat_pull <= ~shifter[7];")
'

mutate "the last bit is released with the clock" kbd6570/kbd6570.sv '
s = s.replace("                        state     <= ST_WAIT_ACK;\n                        kclk_pull <= 1\x27b0;",
              "                        state     <= ST_WAIT_ACK;\n                        kclk_pull <= 1\x27b0;\n                        kdat_pull <= 1\x27b0;")
'

mutate "the keyboard takes its own last bit for the handshake" kbd6570/kbd6570.sv '
s = s.replace("                if (!kdat_in && !kdat_pull) begin", "                if (!kdat_in) begin")
'

mut_summary
