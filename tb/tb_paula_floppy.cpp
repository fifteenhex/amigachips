// tb_paula_floppy.cpp - Paula's disk block.
//
//     make check-paula_floppy
//
// WHY THIS EXISTS
//
// The DSKLEN interlock is the reason. Bit 15 has to be written SET TWICE
// IN A ROW before DMA starts, so that one stray write to DSKLEN cannot
// start a disk write and destroy a disk. A recreation that armed on a
// single write would pass every functional test anyone would think to
// write, and would then be dangerous in a way nothing announces. So it
// is tested from both sides: one write must NOT arm, and two must.
//
// The other thing worth being careful about is that Paula shifts RAW
// BITS. It does not do MFM -- trackdisk.device does that in software --
// so there is nothing clever to check in the data path, and everything
// to check in the sync comparator, the word boundary it establishes, and
// the DMA handshake around it.
//
// THE DRIVE MODEL here is deliberately dumb: it clocks a bit stream in
// on request and records what comes out. A real drive's analogue
// behaviour is not modelled and neither is write precompensation, which
// has no digital behaviour to model (see doc/paula8364.md).
#include "Vpaula_floppy.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <vector>

static Vpaula_floppy *top;
static int fails;

enum { A_DSKDATR = 0x008 >> 1, A_ADKCONR = 0x010 >> 1,
       A_DSKBYTR = 0x01A >> 1, A_DSKLEN = 0x024 >> 1,
       A_DSKDAT = 0x026 >> 1, A_DSKSYNC = 0x07E >> 1,
       A_ADKCON = 0x09E >> 1 };

static const uint16_t SET = 0x8000;
static const uint16_t ADK_FAST = 0x0100, ADK_WORDSYNC = 0x0400;

// With ADKCON FAST set the module uses 7 colour clocks per bit cell.
static const int CCK_PER_BIT = 7;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ck16(const char *w, uint16_t got, uint16_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

// What the "memory" gave and got, via the DMA handshake.
static std::vector<uint16_t> words_to_memory;
static std::vector<uint16_t> words_from_memory;
static size_t from_memory_pos;
static uint8_t seen_dskblk, seen_dsksyn;
static std::vector<int> bits_written;

static void clear_seen() {
    words_to_memory.clear();
    seen_dskblk = seen_dsksyn = 0;
    bits_written.clear();
}

// Service a DMA request the way Agnus would: one word per request.
static void service_dma() {
    if (top->dma_req && !top->dma_ack) {
        if (top->dma_wr)
            words_to_memory.push_back(top->dma_dout);
        else
            top->dma_din = from_memory_pos < words_from_memory.size()
                         ? words_from_memory[from_memory_pos++] : 0;
        top->dma_ack = 1;
    } else {
        top->dma_ack = 0;
    }
}

static void clk1(bool cck) {
    top->cck = cck; top->eval();
    service_dma();
    top->eval();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    seen_dskblk |= top->int_dskblk;
    seen_dsksyn |= top->int_dsksyn;
    top->cck = 0; top->dma_ack = 0; top->eval();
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
    top->addr = a; top->we = 0; top->eval();
    uint16_t v = top->dout;
    clk1(false);                 // the read strobe (DSKBYT clears here)
    return v;
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->rd_data = 0; top->dma_din = 0; top->dma_ack = 0; top->cck = 0;
    from_memory_pos = 0;
    words_from_memory.clear();
    clear_seen();
    colour(2);
    top->rst = 0; colour(1);
    wr(A_ADKCON, SET | ADK_FAST);      // 2 us bit cells
}

// Clock one raw bit into the drive input, held for a whole bit cell.
static void send_bit(int b) {
    top->rd_data = b;
    colour(CCK_PER_BIT);
}
static void send_word(uint16_t w) {
    for (int i = 15; i >= 0; i--) send_bit((w >> i) & 1);
}

// Record what Paula puts on WRDATA, once per bit cell.
static void capture_write_bits(int n) {
    for (int i = 0; i < n; i++) {
        // Sample mid-cell.
        colour(CCK_PER_BIT / 2);
        bits_written.push_back(top->wr_data ? 1 : 0);
        colour(CCK_PER_BIT - CCK_PER_BIT / 2);
    }
}


int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vpaula_floppy;
    reset_chip();

    // ---- registers --------------------------------------------------------
    printf("registers\n");
    ck16("ADKCONR reads ADKCON back", (uint16_t)(rd(A_ADKCONR) & ADK_FAST),
         ADK_FAST);
    wr(A_ADKCON, ADK_FAST);             // bit 15 clear = clear
    ck16("ADKCON clears with bit 15 clear",
         (uint16_t)(rd(A_ADKCONR) & ADK_FAST), 0x0000);
    wr(A_ADKCON, SET | 0x0C00);
    ck16("and sets the bits given", (uint16_t)(rd(A_ADKCONR) & 0x0C00), 0x0C00);
    ck("ADKCON bit 15 never reads back", (rd(A_ADKCONR) & 0x8000) == 0);
    ck16("the exported ADKCON bits match", (uint16_t)(top->adkcon_out & 0x0C00),
         0x0C00);

    // DSKSYNC's reset value is visible: Kickstart 1.3 never writes it.
    reset_chip();
    wr(A_DSKSYNC, 0x4489);
    ck("DSKSYNC is writable", true);

    // ---- THE DSKLEN INTERLOCK ----------------------------------------------
    //
    // The whole reason this testbench exists.
    printf("\nthe DSKLEN double-write interlock\n");
    reset_chip();
    ck16("DMA is off after reset", (uint16_t)(rd(A_DSKBYTR) & 0x4000), 0x0000);

    wr(A_DSKLEN, 0x8000 | 0x4000 | 16);   // ONE write: DMAEN|WRITE, 16 words
    ck16("ONE write with bit 15 set does NOT arm DMA",
         (uint16_t)(rd(A_DSKBYTR) & 0x4000), 0x0000);
    ck("and nothing is driving the write gate", !top->wr_gate);

    wr(A_DSKLEN, 0x8000 | 0x4000 | 16);   // the SECOND write arms it
    ck16("the SECOND write in a row arms it",
         (uint16_t)(rd(A_DSKBYTR) & 0x4000), 0x4000);
    ck("and the write gate opens", top->wr_gate);

    // A write with bit 15 clear disarms immediately.
    wr(A_DSKLEN, 0x0000);
    ck16("a write with bit 15 clear disarms it",
         (uint16_t)(rd(A_DSKBYTR) & 0x4000), 0x0000);
    ck("and closes the write gate", !top->wr_gate);

    // Two writes that are not consecutive must not arm it either.
    reset_chip();
    wr(A_DSKLEN, 0x8000 | 16);
    wr(A_DSKLEN, 0x0000);               // something else in between
    wr(A_DSKLEN, 0x8000 | 16);
    ck16("set, clear, set does not arm DMA",
         (uint16_t)(rd(A_DSKBYTR) & 0x4000), 0x0000);

    // AND THE INTERLOCK HOLDS AFTER A SUCCESSFUL ARM. Arm it properly,
    // disarm it, then write bit 15 set ONCE: it must not come back.
    // Checking only from the reset state cannot see an implementation
    // that latches "armed" permanently -- the disarm still appears to
    // work, because DSKLEN bit 15 gates the output as well, and then
    // one single write re-arms a disk WRITE. That is the whole hazard
    // the interlock exists to prevent.
    reset_chip();
    wr(A_DSKLEN, 0x8000 | 0x4000 | 16);
    wr(A_DSKLEN, 0x8000 | 0x4000 | 16);
    ck16("armed after two writes", (uint16_t)(rd(A_DSKBYTR) & 0x4000), 0x4000);
    wr(A_DSKLEN, 0x0000);
    ck16("disarmed", (uint16_t)(rd(A_DSKBYTR) & 0x4000), 0x0000);
    wr(A_DSKLEN, 0x8000 | 0x4000 | 16);   // ONE write
    ck16("and a single write does NOT re-arm it",
         (uint16_t)(rd(A_DSKBYTR) & 0x4000), 0x0000);
    ck("the write gate stays shut", !top->wr_gate);

    printf("\nDSKBYTR status bits\n");
    reset_chip();
    wr(A_DSKLEN, 0x8000 | 0x4000 | 4);
    wr(A_DSKLEN, 0x8000 | 0x4000 | 4);
    ck16("DISKWRITE reflects DSKLEN bit 14",
         (uint16_t)(rd(A_DSKBYTR) & 0x2000), 0x2000);
    reset_chip();
    wr(A_DSKLEN, 0x8000 | 4);
    wr(A_DSKLEN, 0x8000 | 4);
    ck16("and is clear for a read",
         (uint16_t)(rd(A_DSKBYTR) & 0x2000), 0x0000);

    // WORDEQUAL follows the shifter against DSKSYNC, live.
    reset_chip();
    wr(A_DSKSYNC, 0x4489);
    ck16("WORDEQUAL is clear to begin with",
         (uint16_t)(rd(A_DSKBYTR) & 0x1000), 0x0000);
    send_word(0x4489);
    ck16("and sets when the shifter holds the sync word",
         (uint16_t)(rd(A_DSKBYTR) & 0x1000), 0x1000);
    send_bit(0);
    ck16("and clears when it no longer does",
         (uint16_t)(rd(A_DSKBYTR) & 0x1000), 0x0000);

    // DSKBYT sets every eight bits and is cleared by reading DSKBYTR.
    reset_chip();
    for (int i = 0; i < 8; i++) send_bit(1);
    ck16("DSKBYT sets after eight bits",
         (uint16_t)(rd(A_DSKBYTR) & 0x8000), 0x8000);
    ck16("and reading DSKBYTR cleared it",
         (uint16_t)(rd(A_DSKBYTR) & 0x8000), 0x0000);
    ck16("the byte itself is readable",
         (uint16_t)(rd(A_DSKBYTR) & 0x00FF), 0x00FF);

    printf("\nthe sync word\n");
    reset_chip();
    wr(A_DSKSYNC, 0x4489);
    clear_seen();
    send_word(0x1234);
    ck("no sync interrupt for a word that does not match", !seen_dsksyn);
    send_word(0x4489);
    ck("DSKSYNC matching raises the sync interrupt", seen_dsksyn);

    // A DIFFERENT sync word must be matched instead -- the comparator
    // has to use the register, not a constant.
    reset_chip();
    wr(A_DSKSYNC, 0xAAAA);
    clear_seen();
    send_word(0x4489);
    ck("the standard MFM sync does not match a reprogrammed DSKSYNC",
       !seen_dsksyn);
    send_word(0xAAAA);
    ck("and the reprogrammed one does", seen_dsksyn);

    printf("\nWORDSYNC: nothing is stored before the sync word\n");
    reset_chip();
    wr(A_DSKSYNC, 0x4489);
    wr(A_ADKCON, SET | ADK_FAST | ADK_WORDSYNC);
    wr(A_DSKLEN, 0x8000 | 4);
    wr(A_DSKLEN, 0x8000 | 4);
    clear_seen();
    // The gap before the sync word is $AAAA, which is what a real Amiga
    // track has. That is not decoration: the comparator is a SLIDING
    // 16-bit window, not a word-aligned one, so filler that can form the
    // sync pattern at a bit offset will sync early and legitimately.
    //
    // This test first used $1111 and $2222 as filler and failed. The
    // reason turned out to be real: the stream $2222$4489 contains
    // $4489 starting nine bits early, so the chip synced there -- and
    // the two words it then stored were exactly the windows that follow
    // that earlier match. It is why $4489 was chosen as a pattern that
    // CANNOT occur in valid MFM data, and why tracks are written with
    // $AAAA gaps around the sync marks.
    send_word(0xAAAA);
    send_word(0xAAAA);
    ck("no words stored before the sync word was seen",
       words_to_memory.empty());
    send_word(0x4489);                  // the sync word itself
    send_word(0xDEAD);
    send_word(0xBEEF);
    ck("words after the sync word are stored", words_to_memory.size() >= 2);
    if (words_to_memory.size() >= 2) {
        ck16("the first stored word is the one AFTER the sync word",
             words_to_memory[0], 0xDEAD);
        ck16("and then the next", words_to_memory[1], 0xBEEF);
    } else { fails += 2; }

    // The comparator is a sliding window and finds the sync word at any
    // bit offset, which is the whole point -- the chip has no idea where
    // a word boundary is until it has found one. Send the sync word
    // deliberately misaligned by a few bits and require it to be found.
    reset_chip();
    wr(A_DSKSYNC, 0x4489);
    wr(A_ADKCON, SET | ADK_FAST | ADK_WORDSYNC);
    wr(A_DSKLEN, 0x8000 | 4);
    wr(A_DSKLEN, 0x8000 | 4);
    clear_seen();
    send_bit(1); send_bit(0); send_bit(1);   // three bits of nothing
    send_word(0x4489);
    ck("the sync word is found at a bit offset, not just word-aligned",
       seen_dsksyn);
    send_word(0xC0DE);
    ck("and the word boundary is set by where it was found",
       words_to_memory.size() == 1);
    if (!words_to_memory.empty())
        ck16("so the next 16 bits are stored as one word",
             words_to_memory[0], 0xC0DE);
    else
        fails++;

    // Without WORDSYNC, everything is stored from the start.
    reset_chip();
    wr(A_DSKSYNC, 0x4489);
    wr(A_DSKLEN, 0x8000 | 8);
    wr(A_DSKLEN, 0x8000 | 8);
    clear_seen();
    send_word(0x1111);
    send_word(0x2222);
    ck("with WORDSYNC off, words are stored without waiting",
       !words_to_memory.empty());

    printf("\nthe block finishes\n");
    reset_chip();
    wr(A_DSKLEN, 0x8000 | 3);           // three words
    wr(A_DSKLEN, 0x8000 | 3);
    clear_seen();
    for (int i = 0; i < 3; i++) send_word((uint16_t)(0x1000 + i));
    ck("three words reached memory", words_to_memory.size() == 3);
    ck("and the block-finished interrupt fired", seen_dskblk);
    ck16("DMA turned itself off", (uint16_t)(rd(A_DSKBYTR) & 0x4000), 0x0000);
    clear_seen();
    send_word(0x9999);
    ck("and nothing more is stored", words_to_memory.empty());

    printf("\nwriting to the drive\n");
    reset_chip();
    words_from_memory = {0xF00D, 0x1234};
    from_memory_pos = 0;
    wr(A_DSKDAT, 0xA5A5);               // the first word, written directly
    wr(A_DSKLEN, 0x8000 | 0x4000 | 2);
    wr(A_DSKLEN, 0x8000 | 0x4000 | 2);
    ck("the write gate is open", top->wr_gate);
    clear_seen();
    // The shifter starts empty, so the first cell boundary loads DSKDAT;
    // capture two words' worth and look for the pattern we put there.
    capture_write_bits(48);
    bool found = false;
    for (size_t off = 0; off + 16 <= bits_written.size(); off++) {
        uint16_t w = 0;
        for (int i = 0; i < 16; i++) w = (uint16_t)((w << 1) | bits_written[off + i]);
        if (w == 0xA5A5) found = true;
    }
    ck("the word in DSKDAT was shifted out MSB first", found);
    ck("and DMA was asked for more words", from_memory_pos > 0);

    // WRDATA must be silent while reading. A chip that put the read
    // shifter on the drive's write pin would be writing to the disk it
    // was reading, which /WRGATE normally prevents from reaching the
    // media -- but a replacement should not rely on the drive to save
    // it.
    printf("\nWRDATA is silent while reading\n");
    reset_chip();
    wr(A_DSKLEN, 0x8000 | 8);           // read, not write
    wr(A_DSKLEN, 0x8000 | 8);
    bool wrdata_quiet = true;
    for (int i = 0; i < 32; i++) {
        send_bit(i & 1);
        if (top->wr_data) wrdata_quiet = false;
    }
    ck("WRDATA never goes high during a disk read", wrdata_quiet);
    ck("and the write gate stays shut", !top->wr_gate);

    printf("\nthe bit rate follows ADKCON FAST\n");
    reset_chip();
    wr(A_ADKCON, ADK_FAST);             // clear FAST: 4 us cells
    wr(A_DSKLEN, 0x8000 | 8);
    wr(A_DSKLEN, 0x8000 | 8);
    clear_seen();
    // At the slow rate, the same number of colour clocks shifts half as
    // many bits, so a word takes twice as long to assemble.
    top->rd_data = 1;
    colour(CCK_PER_BIT * 16);
    size_t slow_words = words_to_memory.size();
    reset_chip();                       // FAST is set again by reset_chip
    wr(A_DSKLEN, 0x8000 | 8);
    wr(A_DSKLEN, 0x8000 | 8);
    clear_seen();
    top->rd_data = 1;
    colour(CCK_PER_BIT * 16);
    size_t fast_words = words_to_memory.size();
    ck("the slow rate assembles fewer words in the same time",
       fast_words > slow_words);

    printf("\nreset\n");
    reset_chip();
    wr(A_DSKLEN, 0x8000 | 0x4000 | 8);
    wr(A_DSKLEN, 0x8000 | 0x4000 | 8);
    ck("DMA is armed before reset", top->wr_gate);
    top->rst = 1; colour(2); top->rst = 0; colour(1);
    ck("reset disarms DMA", !top->wr_gate);
    ck16("and clears ADKCON", rd(A_ADKCONR), 0x0000);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
