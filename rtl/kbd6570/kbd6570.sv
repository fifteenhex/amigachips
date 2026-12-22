// kbd6570.sv - the Amiga keyboard's own microcontroller.
//
// Inside every Amiga keyboard is a 6500/1 (A1000, A2000) or 6570-036
// (A500) running mask-programmed firmware. It scans the key matrix and
// clocks keycodes into CIA-A over two wires, and it is the ONLY part of
// an Amiga that talks to the CIA as a master.
//
// THE PROTOCOL, which is the interesting half and the half worth
// recreating. The keyboard drives both lines; the computer only ever
// acknowledges.
//
//   1. The keyboard puts a bit on KDAT and pulses KCLK low. Eight bits,
//      MSB FIRST.
//   2. It then releases KDAT and waits for the computer to pull KDAT
//      low for at least 1 us -- the handshake. CIA-A does that by
//      switching its serial port to output mode for about 85 us, which
//      works because the SP pad is open collector.
//   3. If no handshake arrives within 143 ms the keyboard assumes the
//      computer is out of step and RESYNCHRONISES: it clocks out a
//      single 1 bit (KDAT low) and waits up to 143 ms for a handshake,
//      and again, until one arrives. Then it sends $F9, "the last code
//      was lost", and RETRANSMITS THE CODE (HRM, Keyboard Interface,
//      "Out-of-Sync Condition"). The resync bits put a garbage byte into
//      the computer, which is why the up/down flag goes last: a byte of
//      ones decodes as a key RELEASE, the harmless direction.
//   4. Power-up is the same resync without the $F9: the keyboard sends
//      nothing until a handshake answers one of its 1 bits, and only
//      then the power-up stream ("Power-Up Sequence"). On an Amiga the
//      answer is the pulse Kickstart gives when it sets the keyboard up.
//
// THE RETRANSMISSION IS NOT A NICETY. Without it a missed handshake
// costs the key outright -- and a lost key RELEASE is a key that AmigaOS
// believes is still down, so it repeats until another key is pressed.
//
// THE DATA IS NOT THE KEYCODE. It is the keycode rotated left one bit
// and then inverted:
//
//      sent = ~{code[6:0], code[7]}
//
// so bit 7 of the keycode -- the up/down flag -- arrives LAST, in bit 0.
// A recreation that sent the raw code produces a keyboard where every
// key is the wrong key, which is the kind of bug that looks like a
// mapping table problem.
//
// THE SPECIAL CODES, sent as data in the same format:
//
//   $FD  "initiate power-up key stream"  -- here come the keys that
//        were already held down at power-on
//   $FE  "terminate power-up key stream"
//   $F9  the last code was lost (sent after a failed handshake)
//   $FA  keyboard output buffer overflow
//
// RESET WARNING. Ctrl + both Amiga keys makes the keyboard pull KCLK
// LOW and hold it for 500 ms before resetting the machine, which is the
// signal that gives software its chance to save state. Implemented here
// as the hold; what the machine does about it is Gary's business.
//
// UNVERIFIED: the exact firmware timings. 143 ms for the handshake
// timeout and 500 ms for the reset warning are the documented figures;
// the clock pulse widths and the inter-bit gaps are parameters with
// plausible defaults, because the firmware was never published and the
// only hard requirement is that CIA-A's shift register can follow.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module kbd6570 #(
    // Everything is timed from a microsecond tick so the figures below
    // read as the datasheet's microseconds rather than clock counts.
    parameter int CLK_LOW_US     = 20,      // KCLK low time per bit
    parameter int CLK_HIGH_US    = 20,      // and high time
    parameter int HANDSHAKE_US   = 143000,  // 143 ms, then resend
    parameter int RESET_HOLD_US  = 500000   // 500 ms of KCLK low
) (
    input  var logic        clk,
    input  var logic        rst,
    input  var logic        tick_us,     // one pulse per microsecond

    // ---- a key happened ----
    input  var logic        key_valid,
    input  var logic [6:0]  key_code,
    input  var logic        key_up,      // 1 = released
    output var logic        key_ack,     // this key has been taken

    // ---- the reset warning combination is held down ----
    input  var logic        reset_combo,

    // ---- the two wires to CIA-A. Both open collector: the keyboard
    //      pulls low or lets the pull-up take over ----
    output var logic        kclk_pull,
    output var logic        kdat_pull,
    input  var logic        kdat_in,     // the computer's handshake

    output var logic        code_lost    // a handshake was missed
);

    // ---- timing counter ----------------------------------------------------
    localparam int TW = 20;              // enough for 500000 us

    logic [TW-1:0] us_cnt;

    function automatic logic [TW-1:0] us(int n);
        us = TW'(n);
    endfunction

    // ---- what to send --------------------------------------------------------
    //
    // The keycode rotated left one and inverted. The special codes go
    // through the same transformation, which is why $FD arrives as
    // something that looks nothing like $FD on the wire.
    logic [7:0] shifter;      // the ENCODED byte, shifted out MSB first
    logic [3:0] bits_left;

    // ---- resynchronisation -----------------------------------------------
    logic       syncing;      // sending single 1 bits until a handshake
    logic       f9_pending;   // ...after which "last code lost" goes out
    logic       resend_pending; // ...and then the code that was lost
    logic [7:0] xmit;         // the byte being sent, encoded
    logic [7:0] resend_byte;  // the byte to retransmit, encoded

    function automatic logic [7:0] encode(logic [7:0] code);
        encode = ~{code[6:0], code[7]};
    endfunction

    typedef enum logic [2:0] {
        ST_IDLE,
        ST_CLK_HIGH,      // data presented, KCLK released
        ST_CLK_LOW,       // KCLK pulled low: the computer samples here
        ST_WAIT_ACK,      // all eight bits sent, waiting for KDAT low
        ST_ACK_END,       // ...and then for the computer to let go
        ST_RESET_WARN     // holding KCLK low for the reset warning
    } state_t;

    state_t state;

    // ---- the power-up stream ---------------------------------------------------
    //
    // After reset the keyboard sends $FD, then any keys already held,
    // then $FE. Software uses it to notice a key stuck down at boot.
    typedef enum logic [1:0] {
        PU_START,   // send $FD
        PU_KEYS,    // send whatever is held
        PU_END,     // send $FE
        PU_DONE
    } powerup_t;

    powerup_t powerup;

    always_ff @(posedge clk) begin
        if (rst) begin
            state      <= ST_IDLE;
            us_cnt     <= '0;
            shifter    <= 8'h00;
            bits_left  <= 4'd0;
            kclk_pull  <= 1'b0;
            kdat_pull  <= 1'b0;
            code_lost  <= 1'b0;
            key_ack    <= 1'b0;
            powerup    <= PU_START;
            // Power-up starts out of sync: nothing is sent until a
            // handshake answers a 1 bit, and no $F9 follows that one.
            syncing    <= 1'b1;
            f9_pending <= 1'b0;
            resend_pending <= 1'b0;
            xmit       <= 8'h00;
            resend_byte <= 8'h00;
        end else begin
            key_ack <= 1'b0;

            if (tick_us)
                us_cnt <= us_cnt + 1'b1;

            unique case (state)

            ST_IDLE: begin
                kclk_pull <= 1'b0;
                kdat_pull <= 1'b0;

                if (reset_combo) begin
                    // The reset warning takes priority over everything.
                    state  <= ST_RESET_WARN;
                    us_cnt <= '0;
                end else if (syncing) begin
                    // One 1 bit: KDAT low across one KCLK pulse.
                    shifter   <= 8'h00;
                    bits_left <= 4'd1;
                    state     <= ST_CLK_HIGH;
                    us_cnt    <= '0;
                end else if (f9_pending) begin
                    f9_pending <= 1'b0;
                    shifter    <= encode(8'hF9);
                    xmit       <= encode(8'hF9);
                    bits_left  <= 4'd8;
                    state      <= ST_CLK_HIGH;
                    us_cnt     <= '0;
                end else if (resend_pending) begin
                    resend_pending <= 1'b0;
                    shifter    <= resend_byte;
                    xmit       <= resend_byte;
                    bits_left  <= 4'd8;
                    state      <= ST_CLK_HIGH;
                    us_cnt     <= '0;
                end else if (powerup == PU_START) begin
                    powerup <= PU_KEYS;
                    state   <= ST_CLK_HIGH;
                    shifter <= encode(8'hFD);
                    xmit    <= encode(8'hFD);
                    bits_left <= 4'd8;
                    us_cnt  <= '0;
                end else if (powerup == PU_KEYS && !key_valid) begin
                    // No keys were held down, so the stream ends.
                    powerup <= PU_END;
                end else if (powerup == PU_END) begin
                    powerup <= PU_DONE;
                    state   <= ST_CLK_HIGH;
                    shifter <= encode(8'hFE);
                    xmit    <= encode(8'hFE);
                    bits_left <= 4'd8;
                    us_cnt  <= '0;
                end else if (key_valid) begin
                    // An ordinary key. Bit 7 is the up/down flag.
                    shifter   <= encode({key_up, key_code});
                    xmit      <= encode({key_up, key_code});
                    bits_left <= 4'd8;
                    key_ack   <= 1'b1;
                    state     <= ST_CLK_HIGH;
                    us_cnt    <= '0;
                end
            end

            ST_CLK_HIGH: begin
                // Clock released; the bit goes out HALFWAY through the
                // high time, not on the rising edge. CIA-A shifts SP in
                // on CNT's RISING edge (cia8520_sp.sv), so a bit changed
                // on that edge is a race the receiver loses: it took the
                // NEXT bit every time, and with both lines crossing into
                // its clock through the same flops it lost it in an
                // emulated A4000 on every key. MSB first.
                kclk_pull <= 1'b0;
                if (us_cnt >= us(CLK_HIGH_US / 2))
                    kdat_pull <= ~shifter[7];
                if (us_cnt >= us(CLK_HIGH_US)) begin
                    state  <= ST_CLK_LOW;
                    us_cnt <= '0;
                end
            end

            ST_CLK_LOW: begin
                // Clock low: this is the edge CIA-A's shift register
                // counts.
                kclk_pull <= 1'b1;
                if (us_cnt >= us(CLK_LOW_US)) begin
                    us_cnt    <= '0;
                    shifter   <= {shifter[6:0], 1'b0};
                    bits_left <= bits_left - 4'd1;
                    if (bits_left <= 4'd1) begin
                        // KDAT is held past this rising edge too, or the
                        // last bit -- the up/down flag -- is the race.
                        state     <= ST_WAIT_ACK;
                        kclk_pull <= 1'b0;
                    end else begin
                        state <= ST_CLK_HIGH;
                    end
                end
            end

            ST_WAIT_ACK: begin
                // KDAT released (once the last bit has been held past
                // the clock edge); the computer pulls it low to say it
                // got the byte. Only a low the keyboard is not making
                // itself counts.
                kclk_pull <= 1'b0;
                if (us_cnt >= us(CLK_HIGH_US / 2))
                    kdat_pull <= 1'b0;
                if (!kdat_in && !kdat_pull) begin
                    // Handshake seen -- and if this was a resync bit, the
                    // two ends are in step again. Wait for it to END
                    // before going anywhere: see ST_ACK_END.
                    code_lost <= 1'b0;
                    syncing   <= 1'b0;
                    state     <= ST_ACK_END;
                    us_cnt    <= '0;
                end else if (us_cnt >= us(HANDSHAKE_US)) begin
                    // Nobody answered. Resynchronise -- another 1 bit,
                    // from ST_IDLE -- and once that is answered, say so
                    // with $F9 and send the code again. A byte timed
                    // out is the one to resend, unless it was the $F9
                    // of an earlier loss, whose code is still waiting.
                    if (!syncing) begin
                        code_lost  <= 1'b1;
                        f9_pending <= 1'b1;
                        if (!resend_pending) begin
                            resend_pending <= 1'b1;
                            resend_byte    <= xmit;
                        end
                    end
                    syncing   <= 1'b1;
                    state     <= ST_IDLE;
                    us_cnt    <= '0;
                end
            end

            ST_ACK_END: begin
                // THE NEXT BYTE CANNOT START WHILE THE COMPUTER IS
                // STILL PULLING KDAT DOWN, and that is physics rather
                // than protocol: both ends are open collector, so a
                // keyboard that began clocking data out during the
                // handshake pulse would have every one bit of it held
                // low by the machine. The byte would arrive corrupt and
                // -- worse -- the machine's acknowledge for it would
                // already be over before the keyboard asked for one, so
                // the keyboard would wait the full timeout and resend.
                //
                // That is exactly what happened when this chip was put
                // in an emulator with a real Kickstart at the other
                // end: the first two keycodes of a burst arrived and
                // the third came back as $F9, once per burst, which
                // showed up as a key that repeats until another is
                // pressed.
                //
                // The timeout is the same one: a machine that holds
                // KDAT down for ever is a machine that has stopped, and
                // the keyboard says so rather than waiting silently.
                kclk_pull <= 1'b0;
                kdat_pull <= 1'b0;
                if (kdat_in) begin
                    state  <= ST_IDLE;
                    us_cnt <= '0;
                end else if (us_cnt >= us(HANDSHAKE_US)) begin
                    code_lost <= 1'b1;
                    state     <= ST_IDLE;
                    us_cnt    <= '0;
                end
            end

            ST_RESET_WARN: begin
                // KCLK held low for 500 ms. Software gets this long to
                // save itself.
                kclk_pull <= 1'b1;
                kdat_pull <= 1'b0;
                if (us_cnt >= us(RESET_HOLD_US)) begin
                    state  <= ST_IDLE;
                    us_cnt <= '0;
                end
            end

            endcase
        end
    end

endmodule

`default_nettype wire
