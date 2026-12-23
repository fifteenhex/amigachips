// tb_zvirtio.cpp - testbench for the virtio-mmio Zorro III card
// (rtl/zvirtio/zvirtio.sv, rtl/zorro/zorro_autoconfig.sv).
//
// Expectations: the Zorro III Bus Specification chapter 8 (the nybble
// layout, every register but 00 complemented, 48h then 44h or a word at
// 44h, 4Ch shuts up, /CFGOUT), the board's own map in doc/zvirtio.md,
// and virtio-mmio's byte order (the byte at board offset A is the
// transport's byte A). The transports are this testbench: a 4-Kbyte byte
// array behind the t_* port, answering a few clocks late.
//
// SPDX-License-Identifier: GPL-2.0-only

#include "Vzvirtio.h"
#include "verilated.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

static Vzvirtio *m;
static int checks, fails;
static uint8_t tmem[4096];
static int t_reqs;
static int t_delay;

static void ck(const char *what, uint64_t got, uint64_t want) {
    checks++;
    if (got == want) printf("  ok   %s\n", what);
    else { printf("  FAIL %s: got %llx want %llx\n", what, (unsigned long long)got, (unsigned long long)want); fails++; }
}

static void tick() {
    m->clk = 0; m->eval();
    m->t_ack = 0;
    if (m->t_req) {
        if (t_delay < 3) t_delay++;
        else {
            t_delay = 0;
            t_reqs++;
            uint32_t a = m->t_addr & 0xFFC;
            if (m->t_we) {
                for (int k = 0; k < 4; k++)
                    if (m->t_be & (8 >> k)) tmem[a + k] = (uint8_t)(m->t_wdata >> (24 - 8 * k));
            } else {
                m->t_rdata = ((uint32_t)tmem[a] << 24) | ((uint32_t)tmem[a + 1] << 16) |
                             ((uint32_t)tmem[a + 2] << 8) | tmem[a + 3];
            }
            m->t_ack = 1;
        }
    }
    m->eval();
    m->clk = 1; m->eval();
}

struct res { uint32_t d; bool slave; };

// one access: z_be from the address and size, the data on the lanes
static res acc(uint32_t a, int size, bool we, uint32_t v) {
    uint32_t sh = a & 3;
    uint8_t be = size == 4 ? 0xF : size == 2 ? (sh < 2 ? 0xC : 0x3) : (8 >> sh);
    m->z_addr = a & ~3u;
    m->z_be = be;
    m->z_we = we;
    uint32_t wd = 0;
    if (size == 4) wd = v;
    else if (size == 2) wd = (v & 0xFFFF) << (16 - 8 * sh);
    else wd = (v & 0xFF) << (24 - 8 * sh);
    m->z_wdata = wd;
    m->z_req = 1;
    int n = 0;
    do { tick(); n++; } while (!m->z_ack && n < 100);
    res r{m->z_rdata, (bool)m->z_slave};
    if (n >= 100) { printf("  FAIL no z_ack at %08x\n", a); fails++; }
    m->z_req = 0;
    tick();
    if (size == 2) r.d = (r.d >> (16 - 8 * sh)) & 0xFFFF;
    else if (size == 1) r.d = (r.d >> (24 - 8 * sh)) & 0xFF;
    return r;
}
static uint32_t rd(uint32_t a, int s) { return acc(a, s, false, 0).d; }
static void wr(uint32_t a, int s, uint32_t v) { acc(a, s, true, v); }

// expansion.library's ReadExpansionByte for a Zorro III board: two byte
// reads, the high nybble at R, the low at R + 100h, complemented but 00
static uint8_t er(uint32_t r) {
    uint8_t hi = rd(0xFF000000u + r, 1) >> 4, lo = rd(0xFF000100u + r, 1) >> 4;
    uint8_t b = (uint8_t)(hi << 4 | lo);
    return r == 0 ? b : (uint8_t)~b;
}

static void reset() {
    m->rst = 1; m->z_req = 0; m->cfgin = 1; m->irq = 0;
    for (int i = 0; i < 4; i++) tick();
    m->rst = 0; tick();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    m = new Vzvirtio;
    for (int i = 0; i < 4096; i++) tmem[i] = (uint8_t)(i * 7 + 3);
    reset();

    printf("zvirtio: the configuration space\n");
    ck("er_Type 81h (Zorro III, 64K, I/O)", er(0x00), 0x81);
    ck("er_Product 56h", er(0x04), 0x56);
    ck("er_Flags 10h", er(0x08), 0x10);
    ck("er_Manufacturer high 07h", er(0x10), 0x07);
    ck("er_Manufacturer low DBh", er(0x14), 0xDB);
    ck("er_SerialNumber 0", (er(0x18) << 24) | (er(0x1C) << 16) | (er(0x20) << 8) | er(0x24), 0);
    ck("er_InitDiagVec 0", (er(0x28) << 8) | er(0x2C), 0);
    ck("reserved 3Ch reads 0 (logically)", er(0x3C), 0);
    ck("er_Type's high nybble raw at FF000000h", rd(0xFF000000u, 1), 0x80);
    ck("er_Product's low nybble raw (complemented) at FF000104h", rd(0xFF000104u, 1), 0x9F);
    ck("a long read: the register's nybble on D31-D28", rd(0xFF000004u, 4) >> 28, 0xA);
    ck("the configuration space answers (/SLAVE)", acc(0xFF000000u, 1, false, 0).slave, 1);
    ck("/CFGOUT negated while unconfigured", m->cfgout, 0);
    ck("the body does not answer before configuration", acc(0x40000000u, 4, false, 0).slave, 0);
    ck("nor at 00000000h, where an unset base points", acc(0x00000000u, 4, false, 0).slave, 0);
    ck("no interrupt while unconfigured", (m->irq = 1, tick(), m->int2_pull), 0);
    m->irq = 0;

    printf("zvirtio: not its turn\n");
    m->cfgin = 0;
    ck("without /CFGIN: no answer", acc(0xFF000000u, 1, false, 0).slave, 0);
    ck("without /CFGIN: the undriven bus", rd(0xFF000000u, 1), 0xFF);
    wr(0xFF000044u, 2, 0x4000);
    ck("without /CFGIN: a base write does not configure", m->configured, 0);
    m->cfgin = 1;

    printf("zvirtio: configured by bytes, 48h then 44h\n");
    wr(0xFF000048u, 1, 0x23);
    ck("48h alone does not configure", m->configured, 0);
    wr(0xFF000044u, 1, 0x41);
    ck("44h configures", m->configured, 1);
    ck("base A31-A16 = 4123h", m->base, 0x4123);
    ck("/CFGOUT asserted", m->cfgout, 1);
    ck("the configuration space no longer answers", acc(0xFF000000u, 1, false, 0).slave, 0);

    printf("zvirtio: configured by a word at 44h\n");
    reset();
    wr(0xFF000048u, 1, 0x77);
    wr(0xFF000044u, 2, 0x4001);
    ck("base 4001h (the word, not 48h's latch)", m->base, 0x4001);
    const uint32_t B = 0x40010000u;

    printf("zvirtio: the body\n");
    ck("answers at the base", acc(B, 4, false, 0).slave, 1);
    ck("not 64K above", acc(B + 0x10000, 4, false, 0).slave, 0);
    ck("not 64K below", acc(B - 0x10000, 4, false, 0).slave, 0);
    ck("not at the base with A24 flipped", acc(B ^ 0x01000000u, 4, false, 0).slave, 0);
    ck("ID 'ZVIO' at +1000h", rd(B + 0x1000, 4), 0x5A56494Fu);
    ck("4 transports at +1004h", rd(B + 0x1004, 4), 4);
    ck("+100Ch reads 0", rd(B + 0x100C, 4), 0);
    ck("+8000h reads 0", rd(B + 0x8000, 4), 0);

    printf("zvirtio: the transports, byte for byte\n");
    t_reqs = 0;
    for (int n = 0; n < 4; n++) {
        uint32_t o = 0x200u * n + 0x70;
        uint32_t want = ((uint32_t)tmem[o] << 24) | ((uint32_t)tmem[o + 1] << 16) |
                        ((uint32_t)tmem[o + 2] << 8) | tmem[o + 3];
        char what[80];
        snprintf(what, sizeof what, "transport %d +70h long", n);
        ck(what, rd(B + o, 4), want);
    }
    ck("a byte at +205h is transport byte 205h", rd(B + 0x205, 1), tmem[0x205]);
    ck("a word at +40Ah is bytes 40Ah, 40Bh", rd(B + 0x40A, 2), (tmem[0x40A] << 8) | tmem[0x40B]);
    ck("six reads reached the transports", t_reqs, 6);
    wr(B + 0x600 + 0x50, 4, 0x01020304u);
    ck("a long write lands byte for byte", (tmem[0x650] << 24) | (tmem[0x651] << 16) | (tmem[0x652] << 8) | tmem[0x653], 0x01020304u);
    wr(B + 0x231, 1, 0xA5);
    ck("a byte write lands on its byte", tmem[0x231], 0xA5);
    ck("and leaves its neighbours", tmem[0x230] == (uint8_t)(0x230 * 7 + 3) && tmem[0x232] == (uint8_t)(0x232 * 7 + 3), 1);
    wr(B + 0x40E, 2, 0xBEEF);
    ck("a word write lands on its two bytes", (tmem[0x40E] << 8) | tmem[0x40F], 0xBEEF);
    t_reqs = 0;
    ck("transport 4 (not fitted) reads 0", rd(B + 0x800, 4), 0);
    ck("transport 7 (not fitted) reads 0", rd(B + 0xE00, 4), 0);
    ck("and never reaches the transports", t_reqs, 0);
    ck("transport 3's last long reaches them", (rd(B + 0x7FC, 4), t_reqs), 1);

    printf("zvirtio: the interrupt\n");
    m->irq = 1; tick();
    ck("/INT2 pulled with the transports' interrupt", m->int2_pull, 1);
    ck("/INT6 not", m->int6_pull, 0);
    ck("+1008h bit 0 shows it", rd(B + 0x1008, 4), 1);
    m->irq = 0; tick();
    ck("/INT2 released", m->int2_pull, 0);
    ck("+1008h clear", rd(B + 0x1008, 4), 0);

    printf("zvirtio: shut up\n");
    reset();
    wr(0xFF00004Cu, 1, 0);
    ck("4Ch: /CFGOUT asserted", m->cfgout, 1);
    ck("not configured", m->configured, 0);
    ck("the configuration space gone", acc(0xFF000000u, 1, false, 0).slave, 0);
    wr(0xFF000044u, 2, 0x4001);
    ck("a base write after shut up does nothing", m->configured, 0);
    m->irq = 1; tick();
    ck("no interrupt from a shut-up board", m->int2_pull, 0);

    printf("zvirtio: %d checks, %d failed\n", checks, fails);
    delete m;
    return fails ? 1 : 0;
}
