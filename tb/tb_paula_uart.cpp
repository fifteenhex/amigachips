#include <cstring>
// tb_paula_uart.cpp - Paula's serial port.
//
//     make check-paula-uart
//
// WHY THIS EXISTS
//
// The transmitter's stop bit is SOFTWARE'S JOB, and that is the thing
// most likely to be got wrong by someone implementing this from the
// register names alone. SERDAT is not "the byte to send": the shift
// register shifts RIGHT and transmission ends when it reads zero, so
// the stop bit is whatever highest set bit software put there. To send
// 8-bit data you write $100 | byte.
//
// A core that counted bits instead would accept a bare byte and work --
// and would then disagree with the real chip for every program that
// appends the stop bit properly, because the frame would be one bit
// long in the wrong place. So this testbench sends both ways and
// requires them to differ.
#include "Vpaula_uart.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vpaula_uart *top;
static int fails;

enum { A_SERDATR = 0x018 >> 1, A_SERDAT = 0x030 >> 1, A_SERPER = 0x032 >> 1 };

// SERPER 3 means 4 colour clocks per bit: short, and still enough for
// the receiver's half-bit alignment to be a real offset.
static const int PER = 3;
static const int BITCLK = PER + 1;

static int fails_at_start;
static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ck16(const char *w, uint16_t got, uint16_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

static uint8_t seen_tx, seen_rx;
static void clear_seen() { seen_tx = 0; seen_rx = 0; }

static void clk1(bool cck) {
    top->cck = cck; top->eval();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    seen_tx |= top->txint; seen_rx |= top->rxint;
    top->cck = 0; top->eval();
}

static void colour(int n = 1) {
    for (int i = 0; i < n; i++) { clk1(true); clk1(false); }
}

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1(false);
    top->we = 0; top->eval();
}
static uint16_t rd(int a) {
    top->addr = a; top->we = 0; top->eval(); return top->dout;
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->uartbrk = 0; top->rbf_mirror = 0; top->rxd = 1; top->cck = 0;
    colour(2);
    top->rst = 0; colour(1);
    wr(A_SERPER, PER);
}

// Sample TXD once per bit period, starting from the middle of the first
// bit, and return the sequence as a string of '0'/'1'.
static void capture_tx(char *out, int nbits) {
    // Find the start bit: TXD leaving idle.
    int guard = 0;
    while (top->txd && guard++ < 200) colour(1);
    // Line up on the middle of the start bit.
    colour(BITCLK / 2);
    for (int i = 0; i < nbits; i++) {
        out[i] = top->txd ? '1' : '0';
        colour(BITCLK);
    }
    out[nbits] = 0;
}

// Shift one frame into RXD: start bit, data LSB first, stop bit.
static void send_to_rx(uint16_t data, int nbits) {
    top->rxd = 0; colour(BITCLK);                 // start
    for (int i = 0; i < nbits; i++) {
        top->rxd = (data >> i) & 1;
        colour(BITCLK);
    }
    top->rxd = 1; colour(BITCLK * 2);             // stop, then idle
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vpaula_uart;
    reset_chip();

    printf("registers\n");
    ck("TXD idles high", top->txd);
    ck16("SERDATR reports the transmitter empty",
         (uint16_t)(rd(A_SERDATR) & 0x3000), 0x3000);  // TBE | TSRE
    ck("and RXD's live state", (rd(A_SERDATR) & 0x0800) != 0);
    top->rxd = 0; colour(2);
    ck("which follows the pin", (rd(A_SERDATR) & 0x0800) == 0);
    top->rxd = 1; colour(2);

    // TBE IS THE BUFFER, NOT THE LINE: a SERDAT write clears it and the
    // shifter taking the word sets it again. It used to stay set, so a
    // writer polling it (exec's RawPutChar, Linux's amiserial console)
    // overwrote a word that was still waiting.
    printf("\nTBE: a written word that has not reached the shifter\n");
    reset_chip();
    wr(A_SERDAT, 0x100 | 0x41);
    colour(2);                          // the shifter takes the first word
    ck("the first word went straight to the shifter: TBE",
       (rd(A_SERDATR) & 0x2000) != 0);
    ck("and the line is busy: no TSRE", (rd(A_SERDATR) & 0x1000) == 0);
    wr(A_SERDAT, 0x100 | 0x42);
    ck("a second word waits in the buffer: TBE clear",
       (rd(A_SERDATR) & 0x2000) == 0);
    colour(BITCLK * 6);
    ck("still waiting half way through the first",
       (rd(A_SERDATR) & 0x2000) == 0);
    colour(BITCLK * 8);
    ck("taken when the first word ends: TBE set again",
       (rd(A_SERDATR) & 0x2000) != 0);

    printf("\ntransmitting, with the stop bit software appends\n");
    reset_chip();
    clear_seen();
    wr(A_SERDAT, 0x100 | 0x53);         // 'S' with a stop bit above it
    char bits[40];
    capture_tx(bits, 11);
    // start, then 0x53 = 0101_0011 LSB first = 1,1,0,0,1,0,1,0, then the
    // stop bit 1, then idle.
    ck("the start bit is low", bits[0] == '0');
    printf("       captured: %s\n", bits);
    bool data_ok = true;
    for (int i = 0; i < 8; i++)
        if (bits[1 + i] != (((0x53 >> i) & 1) ? '1' : '0')) data_ok = false;
    ck("the eight data bits go out LSB first", data_ok);
    ck("then the line returns high", bits[9] == '1' && bits[10] == '1');
    ck("TBE interrupted to ask for the next word", (seen_tx & 1) != 0);

    // The same byte WITHOUT a stop bit appended stops early: the shift
    // register reads zero as soon as the last 1 has gone. This is the
    // real chip's behaviour, and a bit-counting implementation would
    // produce the same frame for both.
    reset_chip();
    wr(A_SERDAT, 0x53);                 // no stop bit
    char bits2[40];
    capture_tx(bits2, 11);
    printf("       captured: %s\n", bits2);
    ck("a word with no stop bit produces a DIFFERENT frame",
       bits[0] != 0 && strcmp(bits, bits2) != 0);

    // TSRE and TBE while busy.
    reset_chip();
    wr(A_SERDAT, 0x100 | 0xFF);
    colour(2);
    ck16("TSRE clears while the shift register is busy",
         (uint16_t)(rd(A_SERDATR) & 0x1000), 0x0000);
    colour(BITCLK * 14);
    ck16("and sets again when the frame is done",
         (uint16_t)(rd(A_SERDATR) & 0x1000), 0x1000);

    // THE FRAME IS TEN BIT TIMES, not eleven: a start bit and the nine
    // bits of SERDAT, the ninth being the stop bit software appended.
    // TSRE sets when that last bit ends (a real A4000, acct uart.frame:
    // 10.1 bit times; the shifter used to spend one more on an empty
    // register).
    reset_chip();
    wr(A_SERDAT, 0x100 | 0x55);
    colour(2);
    colour(BITCLK * 9);
    ck16("TSRE is still clear nine and a bit bit times in",
         (uint16_t)(rd(A_SERDATR) & 0x1000), 0x0000);
    colour(BITCLK);
    ck16("and set ten and a bit bit times in",
         (uint16_t)(rd(A_SERDATR) & 0x1000), 0x1000);
    ck("the line is idle high then", top->txd);

    printf("\nthe break condition\n");
    reset_chip();
    ck("TXD is high at rest", top->txd);
    top->uartbrk = 1; top->eval();
    ck("ADKCON's UARTBRK forces it low", !top->txd);
    top->uartbrk = 0; top->eval();
    ck("and releases it", top->txd);

    printf("\nreceiving\n");
    reset_chip();
    clear_seen();
    send_to_rx(0xA5, 8);
    ck("the receiver interrupted", (seen_rx & 1) != 0);
    ck16("and the byte arrived in SERDATR bits 7..0",
         (uint16_t)(rd(A_SERDATR) & 0x00FF), 0xA5);

    // Every byte value would be too slow; a spread is enough to catch a
    // shift in the wrong direction or a lost bit.
    bool rx_ok = true;
    for (uint16_t v : {0x00, 0x01, 0x80, 0x7F, 0xFF, 0x3C, 0xC3}) {
        reset_chip();
        send_to_rx(v, 8);
        uint16_t got = rd(A_SERDATR) & 0x00FF;
        if (got != v) {
            printf("  FAIL received %02x, sent %02x\n", got, v);
            fails++; rx_ok = false;
        }
    }
    if (rx_ok) printf("  ok   seven different bytes all received intact\n");

    // A REALISTIC BAUD RATE. The first-sample offset has a bit-period
    // term in it, so a fix that works at 4 colour clocks per bit can
    // still be wrong at 369, which is what SERPER holds for 9600 baud on
    // a PAL machine. Run the whole receive path at a long period too.
    {
        const int long_per = 40;        // 41 colour clocks per bit
        reset_chip();
        wr(A_SERPER, long_per);
        const int bc = long_per + 1;
        // Send a byte by hand at this period.
        uint16_t v = 0x96;
        top->rxd = 0; colour(bc);
        for (int i = 0; i < 8; i++) { top->rxd = (v >> i) & 1; colour(bc); }
        top->rxd = 1; colour(bc * 2);
        ck16("a long bit period receives correctly too",
             (uint16_t)(rd(A_SERDATR) & 0x00FF), v);
    }

    // BAUD MISMATCH. Two machines never agree exactly, and a receiver
    // that samples at the START of each bit rather than its middle has
    // no margin at all: a sender a few per cent fast walks off the end
    // of the frame. Mid-bit sampling has half a bit period of slack
    // either way. Send at +-5% and require the byte to survive.
    //
    // A mutation run showed that with a perfectly matched sender,
    // sampling at the bit boundary works fine -- so without this test
    // the sampling point is not actually pinned down by anything.
    for (int skew = -2; skew <= 2; skew += 4) {
        const int rx_per = 40;          // receiver: 41 colour clocks/bit
        reset_chip();
        wr(A_SERPER, rx_per);
        const int send_bc = rx_per + 1 + skew;   // sender: ~5% off
        uint16_t v = 0x5A;
        top->rxd = 0; colour(send_bc);
        for (int i = 0; i < 8; i++) { top->rxd = (v >> i) & 1; colour(send_bc); }
        top->rxd = 1; colour(send_bc * 2);
        uint16_t got = rd(A_SERDATR) & 0x00FF;
        if (got != v) {
            printf("  FAIL sender %+d%% off: received %02x, sent %02x\n",
                   skew * 100 / (rx_per + 1), got, v);
            fails++;
        } else {
            printf("  ok   a sender %+d%% off is still received correctly\n",
                   skew * 100 / (rx_per + 1));
        }
    }

    // LONG mode: nine data bits.
    reset_chip();
    wr(A_SERPER, 0x8000 | PER);
    send_to_rx(0x155, 9);
    ck16("LONG mode receives nine bits",
         (uint16_t)(rd(A_SERDATR) & 0x01FF), 0x155);
    // And in 8-bit mode the same stream is not read as nine bits.
    reset_chip();
    send_to_rx(0x155, 9);
    ck("8-bit mode does not read a 9-bit word the same way",
       (rd(A_SERDATR) & 0x01FF) != 0x155);

    printf("\noverrun\n");
    reset_chip();
    ck16("OVRUN is clear", (uint16_t)(rd(A_SERDATR) & 0x8000), 0x0000);
    send_to_rx(0x11, 8);
    // A word received while RBF is CLEAR -- software kept up -- is not
    // an overrun. Only checking OVRUN after reset cannot tell the
    // difference from an OVRUN that sets on every word.
    ck16("a word received with RBF clear is not an overrun",
         (uint16_t)(rd(A_SERDATR) & 0x8000), 0x0000);
    top->rbf_mirror = 1;                // software has not read it yet
    colour(2);
    send_to_rx(0x22, 8);
    ck16("a second word while RBF is still set sets OVRUN",
         (uint16_t)(rd(A_SERDATR) & 0x8000), 0x8000);
    ck16("RBF is mirrored from the interrupt controller",
         (uint16_t)(rd(A_SERDATR) & 0x4000), 0x4000);
    top->rbf_mirror = 0; colour(2);
    ck16("clearing RBF clears OVRUN", (uint16_t)(rd(A_SERDATR) & 0x8000),
         0x0000);

    printf("\nreset\n");
    reset_chip();
    wr(A_SERDAT, 0x1FF);
    colour(2);
    top->rst = 1; colour(2); top->rst = 0; colour(1);
    ck("reset leaves TXD idle high", top->txd);
    ck16("and the transmitter empty",
         (uint16_t)(rd(A_SERDATR) & 0x3000), 0x3000);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
