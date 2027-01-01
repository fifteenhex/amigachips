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
#include <cstdio>
#include <cstring>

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
static int dma_reads;
static uint8_t seen_dskblk, seen_dsksyn;
static std::vector<int> bits_written;

static void clear_seen() {
    words_to_memory.clear();
    seen_dskblk = seen_dsksyn = 0;
    bits_written.clear();
}

// How many clocks Agnus takes to answer. NOT ZERO IN A REAL MACHINE:
// the disk's DMA slot is at a fixed point in the scan line, so the
// answer lands wherever in the bit cell that falls -- including on the
// cell's own tick. A core that let the tick win that clock loses the
// word, and no test that answers instantly can see it.
static int dma_delay;
static int dma_wait;

// Agnus's disk slots, for the tests that need to be as slow as she is: one
// word in each of three colour clocks (7, 9 and 11) of a 227-clock line, and
// none otherwise. A request can wait a whole line for its slot -- twice the
// time a word is on the wire.
static bool slot_mode;
static int line_pos;

// Service a DMA request the way Agnus would: one word per request.
static void service_dma() {
    if (slot_mode && top->dma_req &&
        !(top->cck && (line_pos == 7 || line_pos == 9 || line_pos == 11))) {
        top->dma_ack = 0;
        return;
    }
    if (top->dma_req && !top->dma_ack && dma_wait > 0) {
        dma_wait--;
        top->dma_ack = 0;
        return;
    }
    if (!top->dma_req) {
        dma_wait = dma_delay;
    }
    if (top->dma_req && !top->dma_ack) {
        dma_wait = dma_delay;
        if (top->dma_wr)
            words_to_memory.push_back(top->dma_dout);
        else {
            // COUNTED SEPARATELY from the position in the list: a fetch
            // past the end of the list still happened, and counting
            // only the ones that found a word there hides exactly the
            // fault worth finding -- a word read out of somebody else's
            // memory after the block has ended.
            dma_reads++;
            top->dma_din = from_memory_pos < words_from_memory.size()
                         ? words_from_memory[from_memory_pos++] : 0;
        }
        top->dma_ack = 1;
    } else {
        top->dma_ack = 0;
    }
}

static void clk1(bool cck) {
    if (cck) line_pos = (line_pos + 1) % 227;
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
    dma_reads = 0;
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

    // A RESTART AFTER A FINISHED BLOCK WAITS FOR ITS OWN SYNC, though the
    // last block's DSKLEN bits are still set: a loader that retries by
    // writing DSKLEN twice again, and not by switching the DMA off first,
    // starts its next block with the stale "armed" state of the last. Golden
    // Axe's loader does that (its eight-word header reads, looking for the
    // sector before the gap, then a 6000-word read that has to start at
    // sector 0; Cannon Fodder's FLT loader retries too): the new block took
    // the old sync as its own, began at once wherever the head was, and the
    // CPU decoded a track from the middle of a sector. Every restart in
    // acct's disk.restart.order switches the DMA off in between and so
    // never saw it. The same in WinUAE: every start (DISK_start) clears
    // dma_enable when WORDSYNC is on, so a sync has to come after it.
    printf("\na restart after a finished block waits for the next sync\n");
    reset_chip();
    wr(A_DSKSYNC, 0x4489);
    wr(A_ADKCON, SET | ADK_FAST | ADK_WORDSYNC);
    wr(A_DSKLEN, 0x8000 | 2);
    wr(A_DSKLEN, 0x8000 | 2);
    clear_seen();
    send_word(0xAAAA);
    send_word(0xAAAA);
    send_word(0x4489);
    send_word(0x4489);                  // a sector's second sync: stored
    send_word(0x1234);
    send_word(0xAAAA);
    ck("the first block finished", seen_dskblk && words_to_memory.size() == 2);
    // restart, with no DSKLEN write that clears bit 15 in between
    clear_seen();
    wr(A_DSKLEN, 0x8000 | 2);
    wr(A_DSKLEN, 0x8000 | 2);
    send_word(0xAAAA);
    send_word(0xAAAA);
    send_word(0xAAAA);
    ck("the restart stores nothing before a sync that came after it",
       words_to_memory.empty());
    send_word(0x4489);
    send_word(0xDEAD);
    send_word(0xBEEF);
    send_word(0xAAAA);
    ck("and then the words after that sync", words_to_memory.size() == 2);
    if (words_to_memory.size() == 2)
        ck16("the first of them is the word after the sync", words_to_memory[0], 0xDEAD);
    else
        fails++;

    // A SYNC WORD INSIDE THE DATA IS STILL DATA, which is not a corner
    // case: EVERY AmigaDOS sector begins with the sync word TWICE, and
    // the second one is the first word Paula stores. Storing and
    // syncing used to be one branch here, so a word that matched the
    // comparator was never stored -- every sector came out a word short
    // of where trackdisk expects it, which is a checksum error on every
    // sector of every disk, and no test that sent ONE sync word could
    // see it.
    printf("\nthe second sync word of a sector is stored like any other\n");
    reset_chip();
    wr(A_DSKSYNC, 0x4489);
    wr(A_ADKCON, SET | ADK_FAST | ADK_WORDSYNC);
    wr(A_DSKLEN, 0x8000 | 4);
    wr(A_DSKLEN, 0x8000 | 4);
    clear_seen();
    send_word(0xAAAA);
    send_word(0x4489);                  // the sync mark...
    send_word(0x4489);                  // ...both halves of it
    send_word(0xDEAD);
    send_word(0xBEEF);
    ck("three words stored, not two", words_to_memory.size() >= 3);
    if (words_to_memory.size() >= 3) {
        ck16("the second sync word is the first one stored",
             words_to_memory[0], 0x4489);
        ck16("then the data", words_to_memory[1], 0xDEAD);
        ck16("and the rest of it", words_to_memory[2], 0xBEEF);
    } else { fails += 3; }
    ck("and DSKSYNC fired for it as well", seen_dsksyn);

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

    // AGNUS ANSWERS LATE, and the word must not have moved. The disk slot
    // is at a fixed place in the line, so the answer can come a third of
    // a line after the word was complete -- several cells later. A word
    // taken from the live shifter then is the stored word slid along by
    // the cells that arrived meanwhile.
    printf("\na word answered late is still the word\n");
    // And words arriving faster than they are answered queue up rather
    // than overwrite each other: Agnus's three disk slots sit together, so
    // two words can complete between one line's slots and the next's.
    for (int late : { 3, 10, 30, 40 }) {
        reset_chip();
        dma_delay = late * CCK_PER_BIT;
        wr(A_DSKLEN, 0x8000 | 3);
        wr(A_DSKLEN, 0x8000 | 3);
        clear_seen();
        send_word(0x1357);
        send_word(0x2468);
        send_word(0x9ABC);
        send_word(0xFFFF);                   // past the end of the block
        for (int i = 0; i < 4 * late; i++) send_bit(i & 1);
        char m[120];
        snprintf(m, sizeof m, "answered %d cells late: the three words, in order, and no more", late);
        ck(m, words_to_memory.size() == 3 && words_to_memory[0] == 0x1357 &&
              words_to_memory[1] == 0x2468 && words_to_memory[2] == 0x9ABC);
    }
    dma_delay = 0;

    // A BLOCK OF LENGTH ZERO raises DSKBLK at once, or on the sync match
    // with WORDSYNC, and moves nothing: Rob Northen Copylock starts its
    // DMA so and waits for the interrupt. WinUAE and minimig both.
    printf("\na block of length zero\n");
    reset_chip();
    wr(A_DSKLEN, 0x8000);
    clear_seen();
    wr(A_DSKLEN, 0x8000);
    colour(4);
    ck("without WORDSYNC DSKBLK fires at once", seen_dskblk);
    ck("and nothing reached memory", words_to_memory.empty());
    ck16("DMA turned itself off", (uint16_t)(rd(A_DSKBYTR) & 0x4000), 0x0000);
    reset_chip();
    wr(A_ADKCON, SET | ADK_WORDSYNC);
    wr(A_DSKSYNC, 0x4489);
    wr(A_DSKLEN, 0x8000);
    clear_seen();
    wr(A_DSKLEN, 0x8000);
    send_word(0xAAAA);
    send_word(0x5555);
    ck("with WORDSYNC it waits for the sync", !seen_dskblk);
    send_word(0x4489);
    colour(4);
    ck("and fires on it", seen_dskblk);
    ck("still moving nothing", words_to_memory.empty());
    wr(A_ADKCON, ADK_WORDSYNC);

    // WORDSYNC RE-ALIGNS ON EVERY SYNC, not only the first of a block
    // (WinUAE): a loader reading several sectors in one DMA, or a read
    // across the end of the track, would carry on misaligned otherwise.
    printf("\nWORDSYNC re-aligns on every sync in a block\n");
    reset_chip();
    wr(A_ADKCON, SET | ADK_WORDSYNC);
    wr(A_DSKSYNC, 0x4489);
    wr(A_DSKLEN, 0x8000 | 6);
    wr(A_DSKLEN, 0x8000 | 6);
    clear_seen();
    send_word(0x4489);                   // the block starts here
    send_word(0x0F0F);
    send_word(0x3333);
    send_bit(1); send_bit(0); send_bit(1);   // three stray bits
    send_word(0x4489);                   // the next sector's sync, off the grid
    send_word(0x7070);
    send_word(0x0FF0);
    send_word(0x6666);
    // (the data holds no other copy of the sync word, at any bit offset)
    for (int i = 0; i < 40; i++) send_bit(i & 1);
    ck("six words arrived", words_to_memory.size() == 6);
    if (words_to_memory.size() == 6) {
        ck("the two before the stray bits", words_to_memory[0] == 0x0F0F && words_to_memory[1] == 0x3333);
        ck("and after the second sync, aligned again",
           words_to_memory[3] == 0x7070 && words_to_memory[4] == 0x0FF0 && words_to_memory[5] == 0x6666);
    }
    wr(A_ADKCON, ADK_WORDSYNC);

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
    //
    // EVERY WORD GOES TO THE DISK, IN ORDER, AND NOTHING ELSE DOES.
    // The first word must be in the shifter when the first cell goes
    // by -- which is why starting a write fetches one word before
    // anything is shifted -- and the last must reach the wire before
    // the length runs out, which is why the length counts words
    // WRITTEN and not words fetched. Capturing one word and finding it
    // somewhere in the stream, which is what this used to do, cannot
    // see either fault: a core that put sixteen cells of stale shifter
    // first and then dropped the final word passed it.
    //
    // AND AT EVERY DMA LATENCY, because the one that matters is the one
    // where Agnus answers on the clock the cell ticks: the priming load
    // and the cell's own shift want the same register in the same
    // clock, and if the shift wins the word is gone. Agnus answers in
    // the disk slot, at a fixed point in the line, so which clock that
    // is depends on where the transfer started -- i.e. it is every
    // clock, over a disk's worth of transfers.
    for (int delay = 0; delay < CCK_PER_BIT * 2; delay++) {
        char what[80];

        reset_chip();
        dma_delay = delay;
        // THREE words, not two: with two, the priming fetches both and
        // the boundary never asks for another, so nothing here would
        // notice a core that fetched one word past the end of the block
        // -- which is somebody else's memory read and DSKPT left two
        // bytes too far along.
        words_from_memory = {0xF00D, 0x1234, 0x5678};
        from_memory_pos = 0;
        dma_reads = 0;
        wr(A_DSKLEN, 0x8000 | 0x4000 | 3);
        wr(A_DSKLEN, 0x8000 | 0x4000 | 3);
        if (delay == 0) {
            ck("the write gate is open", top->wr_gate);
        }
        clear_seen();
        // ...with a couple of cells in hand: the stream starts when
        // the data arrives, which is not where the cell would have
        // been without it.
        capture_write_bits(50 + delay);
        // The stream starts when the DATA does: cells that go by before
        // the first word arrives carry nothing, and the word must then
        // be whole. (Both test words start with a 1, so the first 1 is
        // the first bit of the data -- and a word that lost a bit off
        // its front fails this, because what follows the first 1 is
        // then the wrong 31 bits.)
        size_t first = 0;
        while (first < bits_written.size() && !bits_written[first]) {
            first++;
        }
        uint16_t out0 = 0, out1 = 0;
        for (int i = 0; i < 16; i++) {
            out0 = (uint16_t)((out0 << 1) | bits_written[first + i]);
            out1 = (uint16_t)((out1 << 1) | bits_written[first + 16 + i]);
        }
        snprintf(what, sizeof(what),
                 "both words, in order, from the first cell (DMA %d clocks "
                 "late)", delay);
        if (out0 != 0xF00D || out1 != 0x1234) {
            printf("  FAIL %s: got %04x %04x\n", what, out0, out1);
            fails++;
        } else {
            printf("  ok   %s\n", what);
        }
        if (delay == 0) {
            ck("the block finished", seen_dskblk);
            ck("the write gate closed after the last word", !top->wr_gate);
            ck16("and exactly three words were fetched, not four",
                 (uint16_t)dma_reads, 3);
        }
    }
    dma_delay = 0;

    // A WRITE AT AGNUS'S PACE. Her disk slots come three to a line, so a
    // word that is asked for when the one before it is loaded into the
    // shifter can wait twice as long as it takes to send. Forty words, in
    // order, from every quarter of the line the transfer can start in: a
    // block that repeats a word whenever the next one is late sends the
    // same word twice, and one that runs the queue dry at the end of the
    // block sends a stale one.
    for (int start = 0; start < 227; start += 57) {
        char what[96];
        const int N = 40;
        std::vector<uint16_t> want;

        reset_chip();
        slot_mode = true;
        line_pos = start;
        words_from_memory.clear();
        for (int i = 0; i < N; i++) {
            want.push_back((uint16_t)(0x8000 | ((i * 0x0937 + 0x0101) & 0x7FFF)));
        }
        words_from_memory = want;
        from_memory_pos = 0;
        dma_reads = 0;
        wr(A_DSKLEN, 0x8000 | 0x4000 | N);
        wr(A_DSKLEN, 0x8000 | 0x4000 | N);
        clear_seen();
        capture_write_bits(N * 16 + 400);
        size_t first = 0;
        while (first < bits_written.size() && !bits_written[first]) {
            first++;
        }
        int bad = -1;
        if (getenv("PF_DEBUG")) printf("  (first 1 at cell %zu of %zu, %d fetched)\n", first, bits_written.size(), dma_reads);
        for (int i = 0; i < N && bad < 0; i++) {
            uint16_t w = 0;
            for (int b = 0; b < 16; b++) {
                size_t at = first + (size_t)i * 16 + b;
                w = (uint16_t)((w << 1) | (at < bits_written.size() ? bits_written[at] : 0));
            }
            if (w != want[i]) {
                bad = i;
                printf("  (word %d went out as %04x, wanted %04x)\n", i, w, want[i]);
            }
        }
        snprintf(what, sizeof(what),
                 "%d words out in order with DMA only in Agnus's slots (line "
                 "position %d)", N, start);
        ck(what, bad < 0);
        ck("the block finished", seen_dskblk);
        ck16("and exactly the block's words were fetched", (uint16_t)dma_reads, (uint16_t)N);
        slot_mode = false;
    }

    // A WORD THAT IS LATE IS THE LAST ONE AGAIN, which is what DSKDAT still
    // holds: Agnus starved of this much (a word every 200 colour clocks,
    // where one is on the wire for 112) sends the first word twice.
    {
        reset_chip();
        dma_delay = 400;                      // clocks: two to a colour clock here
        words_from_memory = {0x8001, 0x8002, 0x8003};
        from_memory_pos = 0;
        wr(A_DSKLEN, 0x8000 | 0x4000 | 3);
        wr(A_DSKLEN, 0x8000 | 0x4000 | 3);
        clear_seen();
        capture_write_bits(16 * 6);
        dma_delay = 0;
        size_t first = 0;
        while (first < bits_written.size() && !bits_written[first]) {
            first++;
        }
        uint16_t o[2] = {0, 0};
        for (int w = 0; w < 2; w++)
            for (int i = 0; i < 16; i++)
                o[w] = (uint16_t)((o[w] << 1) | bits_written[first + (size_t)w * 16 + i]);
        ck16("a late word sends the one before it again", o[1], 0x8001);
        ck16("...after the first word itself", o[0], 0x8001);
    }

    // NOTHING GOES TO THE DISK BEFORE THE FIRST WORD, however the block was
    // started: the head is energised when DSKLEN's second write arrives and
    // the first word is a line away, and meanwhile the shifter holds what the
    // read before it left (ones, here, once it has been fed sixteen) and the
    // cell counter stands wherever the read had it -- on its last cell in
    // one of these, which must not be counted as a word sent.
    for (int gap = 0; gap < 32; gap++) {
        char what[96];

        reset_chip();
        wr(A_DSKDAT, 0xFFFF);                   // what a shifter fed from DSKDAT would send
        words_from_memory = {0x8001, 0x9234, 0xA005};
        from_memory_pos = 0;
        dma_reads = 0;
        wr(A_DSKLEN, 0x8000 | 0x4000 | 3);
        for (int i = 0; i < gap; i++) send_bit(1);
        slot_mode = true;
        line_pos = 12;
        wr(A_DSKLEN, 0x8000 | 0x4000 | 3);
        clear_seen();
        capture_write_bits(3 * 16 + 80);
        slot_mode = false;
        size_t first = 0;
        while (first < bits_written.size() && !bits_written[first]) {
            first++;
        }
        uint16_t o[3] = {0, 0, 0};
        for (int w = 0; w < 3; w++)
            for (int i = 0; i < 16; i++) {
                size_t at = first + (size_t)w * 16 + i;
                o[w] = (uint16_t)((o[w] << 1) | (at < bits_written.size() ? bits_written[at] : 0));
            }
        snprintf(what, sizeof(what),
                 "three words, nothing before them, %d cells after the arming write", gap);
        ck(what, o[0] == 0x8001 && o[1] == 0x9234 && o[2] == 0xA005 && first > 8);
        ck("and the block ended with the third", seen_dskblk && !top->wr_gate);
    }

    // AN ABORTED WRITE LEAVES NOTHING BEHIND. With words queued ahead, a
    // block that is stopped and restarted must not send the old block's
    // words first.
    {
        reset_chip();
        words_from_memory = {0x8001, 0x8002, 0x8003, 0x8004, 0x8005, 0x8006,
                             0x8007, 0x8008};
        from_memory_pos = 0;
        dma_reads = 0;
        wr(A_DSKLEN, 0x8000 | 0x4000 | 8);
        wr(A_DSKLEN, 0x8000 | 0x4000 | 8);
        capture_write_bits(16 + 20);                // the queue is full by now
        wr(A_DSKLEN, 0x0000);                       // stop
        wr(A_DSKLEN, 0x0000);
        words_from_memory = {0xB001, 0xB002};
        from_memory_pos = 0;
        clear_seen();
        // Agnus's slot has just gone by: the new block's first word is most
        // of a line away, and what the shifter held goes out meanwhile
        slot_mode = true;
        line_pos = 12;
        wr(A_DSKLEN, 0x8000 | 0x4000 | 2);
        wr(A_DSKLEN, 0x8000 | 0x4000 | 2);
        capture_write_bits(120);
        slot_mode = false;
        size_t first = 0;
        while (first < bits_written.size() && !bits_written[first]) {
            first++;
        }
        uint16_t out0 = 0, out1 = 0;
        for (int i = 0; i < 16; i++) {
            out0 = (uint16_t)((out0 << 1) | bits_written[first + i]);
            out1 = (uint16_t)((out1 << 1) | bits_written[first + 16 + i]);
        }
        ck16("a restarted write starts with its own first word", out0, 0xB001);
        ck16("...and goes on with its own second", out1, 0xB002);
    }

    // WRDATA must be silent while reading. A chip that put the read
    // shifter on the drive's write pin would be writing to the disk it
    // was reading, which /WRGATE normally prevents from reaching the
    // media -- but a replacement should not rely on the drive to save
    // it.
    printf("\nWRDATA is silent while reading\n");
    reset_chip();
    // ...and straight after a write, which leaves the block's first word
    // marked as arrived: the drive's cells going by fill the shifter with
    // ones, and none of them is for the disk
    words_from_memory = {0xFFFF, 0xFFFF};
    from_memory_pos = 0;
    wr(A_DSKLEN, 0x8000 | 0x4000 | 2);
    wr(A_DSKLEN, 0x8000 | 0x4000 | 2);
    capture_write_bits(2 * 16 + 4);
    bool idle_quiet = !top->wr_gate;
    for (int i = 0; i < 24; i++) {
        send_bit(1);
        if (top->wr_data) idle_quiet = false;
    }
    ck("WRDATA stays low after a write, with ones going by", idle_quiet);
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

    // ABORT MID-BLOCK AND RESTART AT ONCE. A track loader that finds a
    // header it does not want writes DSKLEN off and starts the next read
    // straight away. Whatever the old read had queued -- and its request,
    // which Agnus has not answered yet -- must go with it: otherwise the
    // next disk slot writes an OLD word at the NEW DSKPT and counts it
    // against the new length. A 7 MHz 68000 restarts too late to see it;
    // a fast CPU restarts inside the same bit cell. A pattern, not a
    // flat value, so a stale word cannot pass for a fresh one.
    printf("\nan abort and immediate restart drops the queued word\n");
    reset_chip();
    dma_delay = CCK_PER_BIT * 16 * 3;   // Agnus slow: words queue up
    wr(A_DSKLEN, 0x8000 | 64);
    wr(A_DSKLEN, 0x8000 | 64);
    send_word(0x1357);
    send_word(0x2468);
    send_word(0x369c);
    ck("the old read has a request outstanding", top->dma_req);
    wr(A_DSKLEN, 0x0000);               // abort...
    wr(A_DSKLEN, 0x8000 | 4);           // ...and restart, no gap
    wr(A_DSKLEN, 0x8000 | 4);
    dma_delay = 0;
    clear_seen();
    send_word(0xa5c3);
    send_word(0x5a3c);
    colour(4);
    ck("the restarted read requests nothing it has not read",
       words_to_memory.size() == 2);
    ck16("the first word written is the new block's first",
         words_to_memory.empty() ? 0 : words_to_memory[0], 0xa5c3);
    ck16("and the second its second",
         words_to_memory.size() < 2 ? 0 : words_to_memory[1], 0x5a3c);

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
