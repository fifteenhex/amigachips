// tb_a2065.cpp - testbench for the A2065 Ethernet card (rtl/a2065/: the
// board around retrochips' Am7990 core, and its SIA).
//
// Expectations: the Zorro III Bus Specification chapter 8 for a Zorro II
// board (nybbles at R and R+2, 48h configures), Linux's a2065.c and
// a2065.h for the board (IDs 0202h/70h, the Ethernet address from the
// serial number, RDP at +4000h, RAP at +4002h, 32K of RAM at +8000h that
// the LANCE sees at 8000h, CSR3 = BSWP, /INT2), and the LANCE technical
// manual's initialization block and descriptors as the driver lays them
// out. The far end of the wire is this testbench: it collects what the
// card sends and feeds it frames, FCS included (Ethernet's CRC-32,
// checked here against the card's own on the way out).
//
// SPDX-License-Identifier: GPL-2.0-or-later

#include "Va2065.h"
#include "verilated.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <vector>

static Va2065 *m;
static int checks, fails;
static std::vector<uint8_t> txf;                 // the frame being sent
static std::vector<std::vector<uint8_t>> sent;   // frames the card sent
static std::deque<uint8_t> rxq;                  // the frame being fed in
static int int2_seen;

static void ck(const char *what, uint64_t got, uint64_t want) {
    checks++;
    if (got == want) printf("  ok   %s\n", what);
    else { printf("  FAIL %s: got %llx want %llx\n", what, (unsigned long long)got, (unsigned long long)want); fails++; }
}

static void tick() {
    m->clk = 0;
    m->rx_have = !rxq.empty();
    m->rx_byte = rxq.empty() ? 0 : rxq.front();
    m->eval();
    m->clk = 1; m->eval();
    if (m->rx_take && !rxq.empty()) rxq.pop_front();
    if (m->tx_valid) txf.push_back(m->tx_byte);
    if (m->tx_end) { sent.push_back(txf); txf.clear(); }
    if (m->int2_pull) int2_seen = 1;
}
static void run(int n) { for (int i = 0; i < n; i++) tick(); }

// one access on the slot port: a word or a byte (a Zorro II piece)
static uint32_t acc(uint32_t a, int size, bool we, uint32_t v, bool *slave = nullptr) {
    uint32_t sh = a & 3;
    m->z_addr = a & ~3u;
    m->z_be = size == 2 ? (sh < 2 ? 0xC : 0x3) : (8 >> sh);
    m->z_we = we;
    m->z_wdata = size == 2 ? (v & 0xFFFF) << (16 - 8 * sh) : (v & 0xFF) << (24 - 8 * sh);
    m->z_req = 1;
    int n = 0;
    do { tick(); n++; } while (!m->z_ack && n < 100);
    uint32_t d = m->z_rdata;
    if (slave) *slave = m->z_slave;
    if (n >= 100) { printf("  FAIL no z_ack at %08x\n", a); fails++; }
    m->z_req = 0;
    tick();
    return size == 2 ? (d >> (16 - 8 * sh)) & 0xFFFF : (d >> (24 - 8 * sh)) & 0xFF;
}
static uint32_t rd16(uint32_t a) { return acc(a, 2, false, 0); }
static void wr16(uint32_t a, uint32_t v) { acc(a, 2, true, v); }
static uint32_t rd8(uint32_t a) { return acc(a, 1, false, 0); }
static void wr8(uint32_t a, uint32_t v) { acc(a, 1, true, v); }

// expansion.library's view of a Zorro II board's register: nybbles at
// R and R + 2, complemented but for 00
static uint8_t er(uint32_t r) {
    uint8_t hi = rd8(0xE80000u + r) >> 4, lo = rd8(0xE80002u + r) >> 4;
    uint8_t b = (uint8_t)(hi << 4 | lo);
    return r == 0 ? b : (uint8_t)~b;
}

static uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++)
        for (int k = 0; k < 8; k++)
            c = ((c ^ (p[i] >> k)) & 1) ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    return ~c;
}

static void reset() {
    m->rst = 1; m->z_req = 0; m->cfgin = 1;
    run(8);
    m->rst = 0; run(4);
}

static const uint32_t B = 0x00E90000u;      // where the board is configured
static const uint32_t RDP = B + 0x4000, RAP = B + 0x4002, RAM = B + 0x8000;
static void csr(int n, uint16_t v) { wr16(RAP, n); wr16(RDP, v); }
static uint16_t csr_rd(int n) { wr16(RAP, n); return (uint16_t)rd16(RDP); }

// the driver's layout, at RAM offset 0 = LANCE address 8000h:
//   +0   the initialization block (12 words)
//   +32  two receive descriptors, +48 one transmit descriptor
//   +64  the transmit buffer, +2112 and +4160 the receive buffers
static const uint32_t IB = 0, RD = 32, TD = 48, TXB = 64, RXB0 = 2112, RXB1 = 4160;
static const uint8_t MAC[6] = { 0x00, 0x80, 0x10, 0x12, 0x34, 0x56 };
static void rw(uint32_t off, uint16_t v) { wr16(RAM + off, v); }
static uint16_t rr(uint32_t off) { return (uint16_t)rd16(RAM + off); }
static void give_rx(int i) {
    uint32_t a = 0x8000 + (i ? RXB1 : RXB0);
    rw(RD + 8 * i + 0, a & 0xFFFF);
    rw(RD + 8 * i + 4, (uint16_t)(0xF000 | (-1536 & 0x0FFF)));
    rw(RD + 8 * i + 6, 0);
    rw(RD + 8 * i + 2, 0x8000 | (a >> 16));     // OWN last
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    m = new Va2065;
    m->serial_in = 0x00123456;      // SERIAL_DYN builds take the serial number from here
    reset();

    printf("a2065: the configuration space (Zorro II)\n");
    ck("er_Type C1h (Zorro II, 64K, I/O)", er(0x00), 0xC1);
    ck("er_Product 70h", er(0x04), 0x70);
    ck("er_Flags 00h", er(0x08), 0x00);
    ck("er_Manufacturer 0202h", (er(0x10) << 8) | er(0x14), 0x0202);
    ck("er_SerialNumber = the address's low 24 bits",
       ((uint32_t)er(0x18) << 24) | (er(0x1C) << 16) | (er(0x20) << 8) | er(0x24), 0x00123456);
    ck("er_Type's high nybble raw at E80000h", rd8(0xE80000u), 0xC0);
    ck("er_Product's low nybble raw at E80006h (R + 2, complemented)", rd8(0xE80006u), 0xFF);
    ck("not at the Zorro III space", (acc(0xFF000000u, 1, false, 0), 0), 0);
    { bool sl; acc(0xFF000000u, 1, false, 0, &sl); ck("no /SLAVE at FF000000h", sl, 0); }
    ck("no interrupt before configuration", m->int2_pull, 0);

    printf("a2065: configured by a byte at 48h\n");
    wr8(0xE8004Au, 0x90);                    // A19-A16 nybble first, as the OS does
    ck("4Ah does not configure", m->configured, 0);
    wr8(0xE80048u, 0xE9);
    ck("48h configures", m->configured, 1);
    ck("base A23-A16 = E9h", m->base, 0xE9);
    ck("/CFGOUT", m->cfgout, 1);
    { bool sl; acc(0xE80000u, 1, false, 0, &sl); ck("the configuration space gone", sl, 0); }
    { bool sl; acc(B + 0x0000, 2, false, 0, &sl); ck("+0000h is not decoded", sl, 0); }
    { bool sl; acc(B - 0x10000, 2, false, 0, &sl); ck("not 64K below", sl, 0); }
    { bool sl; acc(B + 0x18000, 2, false, 0, &sl); ck("not 64K above", sl, 0); }
    { bool sl; acc(B + 0x8000, 2, false, 0, &sl); ck("the RAM answers", sl, 1); }

    printf("a2065: the RAM, as the 68k has it\n");
    wr16(RAM + 0x100, 0x1234);
    ck("a word reads back", rd16(RAM + 0x100), 0x1234);
    ck("its even byte is D15-D8", rd8(RAM + 0x100), 0x12);
    ck("its odd byte is D7-D0", rd8(RAM + 0x101), 0x34);
    wr16(RAM + 0x102, 0x5A5A);
    wr8(RAM + 0x103, 0xA5);
    wr16(RAM + 0x3FFE, 0x1111);
    wr16(RAM + 0x7FFE, 0xBEEF);
    ck("a byte write lands on its byte alone", rd16(RAM + 0x102), 0x5AA5);
    ck("the last word of the 32K", rd16(RAM + 0x7FFE), 0xBEEF);
    ck("is not the last of the first 16K", rd16(RAM + 0x3FFE), 0x1111);
    ck("nor the first", rd16(RAM + 0x0000) != 0xBEEF, 1);

    printf("a2065: the LANCE's registers\n");
    ck("CSR0 after reset: STOP", csr_rd(0), 0x0004);
    csr(1, 0x8000);
    csr(2, 0x0000);
    ck("RAP reads back 2", rd16(RAP), 2);
    ck("CSR1 (IADR 15..0) reads back", csr_rd(1), 0x8000);
    csr(3, 0x0004);
    ck("CSR3 BSWP", csr_rd(3), 0x0004);

    printf("a2065: initialization\n");
    rw(IB + 0, 0x0000);                                 // MODE
    rw(IB + 2, MAC[1] << 8 | MAC[0]);                   // PADR as a2065.c swaps it
    rw(IB + 4, MAC[3] << 8 | MAC[2]);
    rw(IB + 6, MAC[5] << 8 | MAC[4]);
    for (int i = 0; i < 4; i++) rw(IB + 8 + 2 * i, 0);  // LADRF
    rw(IB + 16, 0x8000 + RD);                           // RDRA, RLEN 1 (two)
    rw(IB + 18, 0x2000);
    rw(IB + 20, 0x8000 + TD);                           // TDRA, TLEN 0 (one)
    rw(IB + 22, 0x0000);
    give_rx(0); give_rx(1);
    rw(TD + 2, 0x0000);                                 // the host's
    csr(0, 0x0001);                                     // INIT
    int n = 0;
    while (!(csr_rd(0) & 0x0100) && n++ < 2000) run(10);
    ck("IDON", (csr_rd(0) >> 8) & 1, 1);
    ck("no ERR", csr_rd(0) >> 15, 0);
    int2_seen = 0;
    csr(0, 0x0100);                                     // IDON off
    csr(0, 0x0042);                                     // INEA | STRT
    ck("RXON and TXON", (csr_rd(0) >> 4) & 3, 3);

    printf("a2065: transmit\n");
    uint8_t f[60];
    for (int i = 0; i < 6; i++) f[i] = 0xFF;
    memcpy(f + 6, MAC, 6);
    f[12] = 0x08; f[13] = 0x06;
    for (int i = 14; i < 60; i++) f[i] = (uint8_t)(i * 3 + 1);
    for (int i = 0; i < 60; i += 2) rw(TXB + i, f[i] << 8 | f[i + 1]);   // the 68k's order
    rw(TD + 0, 0x8000 + TXB);
    rw(TD + 4, (uint16_t)(0xF000 | (-60 & 0x0FFF)));
    rw(TD + 6, 0);
    rw(TD + 2, 0x8300);                                 // OWN STP ENP
    sent.clear();
    csr(0, 0x0048);                                     // TDMD (INEA kept)
    n = 0;
    while (sent.empty() && n++ < 3000) run(10);
    ck("one frame on the wire", sent.size(), 1);
    if (!sent.empty()) {
        const std::vector<uint8_t> &o = sent[0];
        ck("60 bytes and the FCS", o.size(), 64);
        ck("the bytes as the 68k wrote them (BSWP)", o.size() >= 60 && !memcmp(o.data(), f, 60), 1);
        uint32_t c = crc32(f, 60);
        uint32_t got = o.size() >= 64 ? (uint32_t)o[60] | o[61] << 8 | o[62] << 16 | (uint32_t)o[63] << 24 : 0;
        ck("the FCS is Ethernet's CRC-32", got, c);
    }
    run(400);
    uint16_t c0 = csr_rd(0);
    ck("TINT", (c0 >> 9) & 1, 1);
    ck("no CERR (the heartbeat came)", (c0 >> 13) & 1, 0);
    ck("TMD1: OWN back, no ERR", rr(TD + 2) & 0xC000, 0);
    ck("TMD3: no LCAR (the echo came), no RTRY", rr(TD + 6) & 0x0C00, 0);
    ck("/INT2 with INEA", int2_seen, 1);
    csr(0, 0x0240);                                     // TINT off
    ck("/INT2 released", (run(4), m->int2_pull), 0);

    printf("a2065: receive\n");
    std::vector<uint8_t> in(64);
    memcpy(in.data(), MAC, 6);
    for (int i = 6; i < 12; i++) in[i] = (uint8_t)(0x20 + i);
    in[12] = 0x08; in[13] = 0x00;
    for (int i = 14; i < 64; i++) in[i] = (uint8_t)(255 - i);
    uint32_t c = crc32(in.data(), 64);
    std::vector<uint8_t> w = in;
    for (int i = 0; i < 4; i++) w.push_back((uint8_t)(c >> (8 * i)));
    int2_seen = 0;
    for (uint8_t b : w) rxq.push_back(b);
    n = 0;
    while ((rr(RD + 2) & 0x8000) && n++ < 3000) run(10);
    ck("RMD1 0: OWN back", rr(RD + 2) >> 15, 0);
    ck("RMD1 0: STP ENP, no ERR", rr(RD + 2) & 0x7F00, 0x0300);
    ck("RMD3 0: MCNT 68 (the FCS counted)", rr(RD + 6) & 0x0FFF, 68);
    bool same = true;
    for (int i = 0; i < 64; i += 2) if (rr(RXB0 + i) != (in[i] << 8 | in[i + 1])) same = false;
    ck("the frame in the buffer, the 68k's order", same, 1);
    run(100);
    ck("RINT", (csr_rd(0) >> 10) & 1, 1);
    ck("/INT2", int2_seen, 1);
    csr(0, 0x0440);

    printf("a2065: a frame for somebody else\n");
    w[0] = 0x00; w[5] = 0x99;
    { uint32_t c2 = crc32(w.data(), 64); for (int i = 0; i < 4; i++) w[64 + i] = (uint8_t)(c2 >> (8 * i)); }
    run(2000);                                          // the gap
    for (uint8_t b : w) rxq.push_back(b);
    run(8000);
    ck("not taken: RMD1 1 still the LANCE's", rr(RD + 8 + 2) >> 15, 1);
    ck("no RINT", (csr_rd(0) >> 10) & 1, 0);

    printf("a2065: shut up\n");
    reset();
    wr8(0xE8004Cu, 0);
    ck("4Ch: /CFGOUT", m->cfgout, 1);
    ck("not configured", m->configured, 0);
    { bool sl; acc(0xE80000u, 1, false, 0, &sl); ck("the configuration space gone", sl, 0); }

#ifdef A2065_DYN
    // SERIAL_DYN (tb_a2065_dyn.cpp): the serial number is the host's input and nothing else.
    // It is read when the configuration space is, so a new one after a reset is the new address.
    printf("a2065: the serial number is serial_in (SERIAL_DYN)\n");
    m->serial_in = 0x00ABCDEF;
    reset();
    ck("er_SerialNumber follows serial_in",
       ((uint32_t)er(0x18) << 24) | (er(0x1C) << 16) | (er(0x20) << 8) | er(0x24), 0x00ABCDEF);
    m->serial_in = 0x0068F065;
    reset();
    ck("...and again",
       ((uint32_t)er(0x18) << 24) | (er(0x1C) << 16) | (er(0x20) << 8) | er(0x24), 0x0068F065);
    ck("er_Manufacturer still 0202h", (er(0x10) << 8) | er(0x14), 0x0202);
#else
    // a fixed build: serial_in is not wired to anything
    printf("a2065: serial_in is ignored without SERIAL_DYN\n");
    m->serial_in = 0x00ABCDEF;
    reset();
    ck("er_SerialNumber is SERIAL",
       ((uint32_t)er(0x18) << 24) | (er(0x1C) << 16) | (er(0x20) << 8) | er(0x24), 0x00123456);
#endif

    printf("a2065: %d checks, %d failed\n", checks, fails);
    delete m;
    return fails ? 1 : 0;
}
