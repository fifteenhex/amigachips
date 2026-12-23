// a2065_sia.sv - the A2065's serial interface and its cable, at the level
// of whole bytes: what the Am7992 SIA and the transceiver do for the
// LANCE, with the far end of the wire as two byte streams.
//
// The LANCE's serial side is NRZ data with its clocks (retrochips
// doc/am7990.md); the Manchester code, the coax and the other stations
// are the SIA's, the transceiver's and the network's. A card with no
// cable is a LANCE that never hears a carrier, so the board model has
// to say what the line does. This module says it the way retrochips'
// C bridge (rtlbridge/am7990_shim.cpp, "the SIA's part") does, which is
// what its testbench and the LANCE's own suite were written against:
//
//   * ECHO. While TENA is high the SIA hears its own transmission: RENA
//     high, RX = TX, one RCLK a bit. (Without it the LANCE reports LCAR,
//     loss of carrier, on every frame.)
//   * THE HEARTBEAT (SQE test). 0.6 us after TENA falls, CLSN for 1.0 us,
//     inside the window the LANCE watches; without it, CERR.
//   * OUT: the bits sent while TENA is high, less the first 64 (62 of
//     preamble and the two of the sync), are bytes, LSB first; each is
//     tx_valid with tx_byte, and the end of the frame is tx_end. The last
//     four bytes are the FCS the LANCE computed.
//   * IN: a frame waiting on the rx_* stream (rx_have) is sent once the
//     line has been quiet for 9.6 us: RENA, 62 bits of 1010..., the sync
//     11, then the bytes LSB first, each taken with rx_take, until a byte
//     boundary finds rx_have low; RENA falls a bit time later. The stream
//     must carry the FCS: this end checks nothing and adds nothing. The
//     far end shows the next frame only once rx_busy has fallen, or the
//     two would run together.
//
// `tick` is TCLK, 10 MHz, one bit time; everything here moves on it.
//
// SPDX-License-Identifier: GPL-2.0-or-later

`default_nettype none

module a2065_sia #(
    parameter int unsigned GAP = 96,    // bit times of quiet before a frame is sent in
    parameter int unsigned HB_WAIT = 6, // heartbeat: bit times after TENA falls
    parameter int unsigned HB_LEN = 10  // ...and its length
) (
    input  var logic       clk,
    input  var logic       rst,
    input  var logic       tick,

    // the LANCE's serial pins
    input  var logic       tx,
    input  var logic       tena,
    output var logic       rx,
    output var logic       rclk_en,
    output var logic       rena,
    output var logic       clsn,

    // the far end: frames out...
    output var logic       tx_valid,    // one clock: tx_byte is the next byte of the frame
    output var logic [7:0] tx_byte,
    output var logic       tx_end,      // one clock: the frame is over
    // ...and in
    input  var logic       rx_have,     // a byte is waiting (rx_byte)
    input  var logic [7:0] rx_byte,
    output var logic       rx_take,     // one clock: it has been taken
    output var logic       rx_busy      // a frame is on the line: hold the next one back
);
    // ---- out ---------------------------------------------------------------
    logic [6:0] t_skip;         // preamble and sync bits still to skip
    logic [2:0] t_bit;
    logic [7:0] t_sr;
    logic       tena_q;
    logic [3:0] hb_wait;
    logic [3:0] hb_on;

    // ---- in ----------------------------------------------------------------
    typedef enum logic [1:0] { R_IDLE, R_PRE, R_DATA, R_TAIL } rst_e;
    rst_e        rs;
    logic [6:0]  r_pre;         // preamble and sync bits sent
    logic [2:0]  r_bit;
    logic [7:0]  r_sr;
    logic [7:0]  quiet;

    always_ff @(posedge clk) begin
        tx_valid <= 1'b0;
        tx_end   <= 1'b0;
        rx_take  <= 1'b0;
        rclk_en  <= 1'b0;
        if (rst) begin
            t_skip <= 7'd64; t_bit <= 3'd0; t_sr <= 8'd0; tena_q <= 1'b0;
            hb_wait <= 4'd0; hb_on <= 4'd0; clsn <= 1'b0;
            rs <= R_IDLE; r_pre <= 7'd0; r_bit <= 3'd0; r_sr <= 8'd0;
            quiet <= 8'(GAP); rx <= 1'b0; rena <= 1'b0;
            tx_byte <= 8'd0;
        end else if (tick) begin
            // the line for the coming bit time
            clsn <= hb_on != 4'd0;
            if (tena) begin
                rena    <= 1'b1;        // the echo
                rx      <= tx;
                rclk_en <= 1'b1;
            end else begin
                unique case (rs)
                R_IDLE: begin
                    rena <= 1'b0;
                    if (rx_have && quiet >= 8'(GAP)) begin
                        rs    <= R_PRE;
                        r_pre <= 7'd0;
                    end
                end
                R_PRE: begin
                    rena    <= 1'b1;
                    rclk_en <= 1'b1;
                    rx      <= (r_pre >= 7'd62) ? 1'b1 : !r_pre[0];
                    r_pre   <= r_pre + 7'd1;
                    if (r_pre == 7'd63) begin
                        r_sr    <= rx_byte;
                        rx_take <= 1'b1;
                        r_bit   <= 3'd0;
                        rs      <= R_DATA;
                    end
                end
                R_DATA: begin
                    rena    <= 1'b1;
                    rclk_en <= 1'b1;
                    rx      <= r_sr[r_bit];
                    r_bit   <= r_bit + 3'd1;
                    if (r_bit == 3'd7) begin
                        if (rx_have) begin
                            r_sr    <= rx_byte;
                            rx_take <= 1'b1;
                        end else begin
                            rs <= R_TAIL;
                        end
                    end
                end
                R_TAIL: begin
                    rena <= 1'b1;       // a bit time after the last bit
                    rs   <= R_IDLE;
                end
                default: rs <= R_IDLE;
                endcase
            end

            // what was sent in the bit time that ends now
            if (tena) begin
                if (t_skip != 7'd0) t_skip <= t_skip - 7'd1;
                else begin
                    t_sr  <= {tx, t_sr[7:1]};
                    t_bit <= t_bit + 3'd1;
                    if (t_bit == 3'd7) begin
                        tx_valid <= 1'b1;
                        tx_byte  <= {tx, t_sr[7:1]};
                    end
                end
            end else if (tena_q) begin
                tx_end  <= 1'b1;
                t_skip  <= 7'd64;
                t_bit   <= 3'd0;
                hb_wait <= 4'(HB_WAIT);
            end
            tena_q <= tena;
            if (hb_wait != 4'd0) begin
                hb_wait <= hb_wait - 4'd1;
                if (hb_wait == 4'd1) hb_on <= 4'(HB_LEN);
            end else if (hb_on != 4'd0) hb_on <= hb_on - 4'd1;
            if (tena || rs != R_IDLE) quiet <= 8'd0;
            else if (quiet != 8'hFF) quiet <= quiet + 8'd1;
        end
    end
    assign rx_busy = rs != R_IDLE;
    wire _unused = &{1'b0, t_sr[0]};
endmodule

`default_nettype wire
