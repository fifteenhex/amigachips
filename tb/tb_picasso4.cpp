// tb_picasso4.cpp - testbench for the Picasso IV board glue
// (rtl/picasso4/picasso4.sv around retrochips' CL-GD5446).
//
// Expectations: the Zorro III Bus Specification's configuration space
// (nybbles, inverted but er_Type; the 44h commit, the 4Ch shut up), the
// board IDs from Linux zorro_ids.h (manufacturer 0877h, product 18h),
// cirrusfb's offsets (registers at +600000h, frame buffer at +1000000h),
// the lane rules in doc/picasso4.md, and for the rest of the windows
// WinUAE's board model, marked unverified in the doc. The chip inside is
// retrochips' business (its tb_gd5446); here one blit and one frame prove
// it is wired, and the picture is written as a PPM.
//
// Built with HAS_FLASH = 1 (GFLAGS_picasso4), the board with its flash
// fitted; the flash is this testbench's array, loaded (diag_valid) but
// for the checks of an empty one.
//
// SPDX-License-Identifier: GPL-2.0-only

#include "Vpicasso4.h"
#include "verilated.h"

#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <vector>

static Vpicasso4 *m;
static int checks, fails;
static uint8_t vram[4 * 1024 * 1024];
static uint8_t flash[128 * 1024];
static uint64_t cycles;
static const uint32_t BASE = 0x40000000u;

static void ck(const char *what, uint64_t got, uint64_t want) {
    checks++;
    if (got == want) printf("  ok   %s\n", what);
    else { printf("  FAIL %s: got %llx want %llx\n", what, (unsigned long long)got, (unsigned long long)want); fails++; }
}

// frame grabbing
static std::vector<uint32_t> frame, frame_cur;
static int cap_x, cap_y, cap_w, cap_w_cur;
static bool last_de;
static int frames_seen;
static int frame_w = 64, frame_h = 16;

static void tick() {
    m->clk = 0; m->eval();
    m->m_ack = m->m_req;
    if (m->m_req) {
        uint32_t a = (uint32_t)m->m_addr * 8;
        if (m->m_we) {
            for (int i = 0; i < 8; i++) if (m->m_be & (1 << i)) vram[a + i] = (uint8_t)(m->m_wdata >> (8 * i));
        } else {
            uint64_t q = 0;
            for (int i = 0; i < 8; i++) q |= (uint64_t)vram[a + i] << (8 * i);
            m->m_rdata = q;
        }
    }
    // the flash answers FL_LAT clocks after the request (the board top's flash is
    // host DRAM: many clocks; one clock hid a re-pulsing request)
    static const int FL_LAT = getenv("FL_LAT") ? atoi(getenv("FL_LAT")) : 6;
    static int fl_cnt; static bool fl_pending; static uint32_t fl_a; static bool fl_w; static uint8_t fl_d;
    m->fl_ack = 0;
    if (fl_pending && --fl_cnt <= 0) {
        if (fl_w) flash[fl_a] = fl_d; else m->fl_rdata = flash[fl_a];
        m->fl_ack = 1;
        fl_pending = false;
    }
    if (m->fl_req) { fl_pending = true; fl_cnt = FL_LAT; fl_a = m->fl_addr; fl_w = m->fl_we; fl_d = m->fl_wdata; }
    m->eval();
    m->clk = 1; m->eval();
    cycles++;
    if (m->frame) {
        frame = frame_cur; cap_w = cap_w_cur; frames_seen++;
        cap_x = cap_y = 0; cap_w_cur = 0;
        frame_cur.assign(frame_cur.size(), 0xff000000u);
    }
    if (m->pix_de) {
        size_t idx = (size_t)cap_y * frame_w + cap_x;
        if (idx < frame_cur.size()) frame_cur[idx] = m->pix_rgb;
        cap_x++;
    } else if (last_de) {
        if (!cap_w_cur) cap_w_cur = cap_x;
        cap_x = 0; cap_y++;
    }
    last_de = m->pix_de;
}

// one Zorro access: 68k lanes, z_be[3] = byte at the lowest address
static int last_slave;
static uint32_t zacc(uint32_t addr, bool we, unsigned be, uint32_t wdata, bool cfg = false) {
    m->z_addr = addr; m->z_we = we; m->z_be = be; m->z_wdata = wdata; m->z_cfg = cfg;
    m->z_req = 1;
    int n = 0;
    do { tick(); if (++n > 100000) { printf("  access timed out at %x\n", addr); fails++; break; } } while (!m->z_ack);
    uint32_t v = m->z_rdata;
    last_slave = m->z_slave;
    m->z_req = 0;
    tick();
    return v;
}
static uint8_t rb(uint32_t a) { int l = 3 - (a & 3); return (uint8_t)(zacc(a & ~3u, false, 1u << l, 0) >> (8 * l)); }
static uint8_t rbc(uint32_t a) { int l = 3 - (a & 3); return (uint8_t)(zacc(a & ~3u, false, 1u << l, 0, true) >> (8 * l)); }  // configuration space
static void wb(uint32_t a, uint8_t v) { int l = 3 - (a & 3); zacc(a & ~3u, true, 1u << l, (uint32_t)v << (8 * l)); }
static uint16_t rw(uint32_t a) { int l = 2 - (a & 2); return (uint16_t)(zacc(a & ~3u, false, 3u << l, 0) >> (8 * l)); }
static void ww(uint32_t a, uint16_t v) { int l = 2 - (a & 2); zacc(a & ~3u, true, 3u << l, (uint32_t)v << (8 * l)); }
static uint32_t rl(uint32_t a) { return zacc(a, false, 0xf, 0); }
static void wl(uint32_t a, uint32_t v) { zacc(a, true, 0xf, v); }

static const uint32_t IO = BASE + 0x600000, VRAM1 = BASE + 0x1000000;
static void wsr(uint8_t i, uint8_t v) { ww(IO + 0x3c4, (uint16_t)(i << 8 | v)); }
static uint8_t rsr(uint8_t i) { wb(IO + 0x3c4, i); return rb(IO + 0x3c5); }
static void wcr(uint8_t i, uint8_t v) { ww(IO + 0x3d4, (uint16_t)(i << 8 | v)); }
static uint8_t rcr(uint8_t i) { wb(IO + 0x3d4, i); return rb(IO + 0x3d5); }
static void wgr(uint8_t i, uint8_t v) { ww(IO + 0x3ce, (uint16_t)(i << 8 | v)); }
static uint8_t rgr(uint8_t i) { wb(IO + 0x3ce, i); return rb(IO + 0x3cf); }

static void reset() {
    m->rst = 1; m->z_req = 0; m->cfgin = 1; m->diag_valid = 1;
    for (int i = 0; i < 4; i++) tick();
    m->rst = 0;
    tick(); tick();
}

static void configure(uint32_t base) {
    zacc(0x44, true, 0xc, (base >> 16) << 16, true);     // the word at 44h: bits 31:16
}

static void test_autoconfig() {
    printf("-- AutoConfig\n");
    reset();
    ck("unconfigured: /CFGOUT not asserted", m->cfgout, 0);
    // nybbles, Zorro III layout: high at N*4, low at N*4+100h; inverted but er_Type
    ck("er_Type 91h: Zorro III, 32 Mbytes, diag ROM (high nybble)", rbc(0x000) & 0xf0, 0x90);
    ck("er_Type low nybble at +100h", rbc(0x100) & 0xf0, 0x10);
    ck("er_Product 18h, inverted, high nybble", rbc(0x004), 0xef);
    ck("er_Product low nybble", rbc(0x104), 0x7f);
    ck("er_Flags 30h: Zorro III, extended size table", rbc(0x008), 0xcf);
    ck("er_Manufacturer high byte 08h", rbc(0x010) & 0xf0, 0xf0);
    ck("er_Manufacturer high byte low nybble", rbc(0x110), 0x7f);
    ck("er_Manufacturer low byte 77h", rbc(0x014), 0x8f);
    ck("er_Manufacturer low byte low nybble", rbc(0x114), 0x8f);
    ck("er_Serial 0, inverted", rbc(0x018), 0xff);
    ck("er_InitDiagVec 0200h: byte 0Ah = 02h", rbc(0x128), 0xdf);
    // an empty flash (diag_valid clear): no diag ROM claimed, vector 0
    m->diag_valid = 0;
    ck("flash not loaded: er_Type 81h (high nybble)", rbc(0x000) & 0xf0, 0x80);
    ck("flash not loaded: er_Type low nybble 1", rbc(0x100) & 0xf0, 0x10);
    ck("flash not loaded: er_InitDiagVec byte 0Ah = 00h", rbc(0x128), 0xff);
    m->diag_valid = 1;
    ck("the board answers the configuration space (/SLAVE)", (zacc(0x000, false, 0x8, 0, true), last_slave), 1);
    m->cfgin = 0;
    ck("without /CFGIN it is silent", (zacc(0x000, false, 0x8, 0, true), last_slave), 0);
    m->cfgin = 1;
    zacc(0x4c, true, 0x8, 0, true);
    ck("a write to 4Ch shuts the board up", (m->shutup << 1) | m->configured, 2);
    ck("...and /CFGOUT passes the chain on", m->cfgout, 1);
    ck("...and the configuration space is no longer answered", (zacc(0x000, false, 0x8, 0, true), last_slave), 0);
    reset();
    configure(BASE);
    ck("a word to 44h configures the board at bits 31:16", (m->configured << 8) | m->base_hi, 0x100 | (BASE >> 25));
    ck("/CFGOUT after configuration", m->cfgout, 1);
    reset();
    zacc(0x48, true, 0x8, 0x12000000u, true);          // Zorro II style: bits 23:16 first
    zacc(0x44, true, 0x8, 0x80000000u, true);          // then bits 31:24
    ck("the two-byte configure: base from the 44h byte", m->base_hi, 0x80000000u >> 25);
    reset();
    configure(BASE);
}

static void test_windows() {
    printf("-- the windows\n");
    ck("an address below the board is not answered", (zacc(BASE - 4, false, 0xf, 0), last_slave), 0);
    ck("an address above the board is not answered", (zacc(BASE + 0x2000000, false, 0xf, 0), last_slave), 0);
    ck("the bank byte reads 0 after reset", rb(BASE + 0), 0x00);
    ck("...and the board answered it", last_slave, 1);
    // the flash below 400000h, a byte per word address (bank[1] = 0)
    for (int i = 0; i < 0x20000; i++) flash[i] = (uint8_t)(i * 7 + (i >> 8));
    ck("flash: byte at +200h is flash[100h]", rb(BASE + 0x200), flash[0x100]);
    ck("flash: the odd byte is the same byte", rb(BASE + 0x201), flash[0x100]);
    ck("flash: a word reads the byte twice", rw(BASE + 0x202), (uint16_t)(flash[0x101] << 8 | flash[0x101]));
    ck("flash: byte at +8000h is flash[4000h]", rb(BASE + 0x8000), flash[0x4000]);
    wb(BASE + 0, 0x80);
    ck("bank[7]: the upper 64 Kbytes", rb(BASE + 0x200), flash[0x10100]);
    wb(BASE + 0x300, 0x5a);
    ck("a flash write lands (as a plain byte; the command sequence is a gap)", flash[0x10180], 0x5a);
    wb(BASE + 0, 0x00);
    // bank[1]: the registers instead of the flash
    wb(BASE + 0, 0x02);
    ck("bank byte reads back", rb(BASE + 0), 0x02);
    ck("+404h: flicker fixer revision/type 7Ch", rb(BASE + 0x404), 0x7c);
    ck("+406h: I2C loops back, both lines released after reset", rb(BASE + 0x406) & 0x87, 0x87);
    wb(BASE + 0x406, 0x01);
    ck("+406h: data out 0 reads in bit 7 as 0, clock out 1 in bit 2", rb(BASE + 0x406) & 0x87, 0x05);
    ck("+408h: no interrupt pending", rb(BASE + 0x408) & 0x80, 0);
    // the monitor switch: +404h bit 0 (1 = the Amiga passes through) and CR51[3] (video capture)
    ck("monitor switch: +404h resets to 01h", m->mon_flifi, 0x01);
    ck("monitor switch: CR51 resets 0, so the card is selected", m->mon_rtg, 1);
    wb(IO + 0x3c2, 0x01);                                   // colour: the CRTC is at 3D4h
    wcr(0x51, 0x09);
    ck("monitor switch: +404h 01h and CR51 09h: pass-through", m->mon_rtg, 0);
    wb(BASE + 0x404, 0x00);
    ck("monitor switch: a write at +404h shows on mon_flifi", m->mon_flifi, 0x00);
    ck("monitor switch: +404h bit 0 clear selects the card", m->mon_rtg, 1);
    wb(BASE + 0x404, 0x03);
    ck("monitor switch: +404h 03h", m->mon_flifi, 0x03);
    ck("monitor switch: ...passes through again", m->mon_rtg, 0);
    wb(BASE + 0x405, 0x00);
    ck("monitor switch: +405h is not the switch", m->mon_flifi, 0x03);
    wcr(0x51, 0x01);
    ck("monitor switch: CR51[3] clear selects the card whatever +404h says", m->mon_rtg, 1);
    wcr(0x51, 0x00);
    wb(BASE + 0x404, 0x01);
    memset(&vram[0x18000], 0xaa, 8);                       // what the MMIO window would show if it were open
    ck("+200000h without bank[2] is a register area reading 0", rl(BASE + 0x200000), 0);
    // the PCI configuration windows at 400000h
    ck("+401000h: the chip's PCI00 as a natural long", rl(BASE + 0x401000), 0x00b81013u);
    ck("+401000h: byte 0 is the dword's MSB", rb(BASE + 0x401000), 0x00);
    ck("+401003h: byte 3 is the dword's LSB", rb(BASE + 0x401003), 0x13);
    ck("+401008h: class code 030000h", rl(BASE + 0x401008) >> 8, 0x030000u);
    wl(BASE + 0x401010, 0x40000000u);
    ck("+401010h: the chip's BAR0 written and read as a long", rl(BASE + 0x401010), 0x40000000u);
    wl(BASE + 0x400800, 0xdeadbeefu);
    ck("+400800h: the bridge's own configuration stores", rl(BASE + 0x400800), 0xdeadbeefu);
    ck("+400801h: as bytes in long order", rb(BASE + 0x400801), 0xad);
    // the I/O window at 600000h: byte preserving, index in the high byte of a word
    wb(IO + 0x3c2, 0x01);
    ww(IO + 0x3c4, 0x0612);
    ck("600000h + 3C4h, word 0612h: SR6 = 12h (as Picasso96 writes it)", rsr(0x06), 0x12);
    ck("600000h + 3D5h: CR27 reads B8h", rcr(0x27), 0xb8);
    ck("the I/O window answers 3B0h-3DFh only (3E0h reads FFh)", rb(IO + 0x3e0), 0xff);
    // the frame buffer at 1000000h: aperture 0 byte preserving, 1 word swapped, 2 dword swapped
    memset(vram, 0, 64);
    wsr(0x02, 0x0f);
    wl(VRAM1 + 0, 0x11223344u);
    ck("1000000h: a long lands in byte order", vram[0] | vram[1] << 8 | vram[2] << 16 | vram[3] << 24, 0x44332211u);
    ck("...and reads back", rl(VRAM1 + 0), 0x11223344u);
    ww(VRAM1 + 0x400000, 0xaabb);
    ck("1400000h: a word lands swapped (little-endian pixel)", vram[0] | vram[1] << 8, 0xaabb);
    wl(VRAM1 + 0x800000, 0x11223344u);
    ck("1800000h: a long lands swapped", vram[0] | vram[1] << 8 | vram[2] << 16 | vram[3] << 24, 0x11223344u);
    wb(VRAM1 + 0x400005, 0x77);
    ck("1400005h: a byte at +5 lands at +4", vram[4], 0x77);
    wl(BASE + 0x800010, 0x55667788u);
    ck("800000h: the second frame buffer alias, aperture 0", vram[0x10] | vram[0x13] << 8, 0x8855);
    ck("...reads back through 1000000h", rl(VRAM1 + 0x10), 0x55667788u);
    // the MMIO window at 200000h with bank[2] and SR17[2]
    wb(BASE + 0, 0x06);
    wsr(0x17, 0x04);
    wl(BASE + 0x200008, 0x21000500u);            // bytes in address order: GR20 21h, GR21 0, GR22 5, GR23 0
    ck("200000h + 8: BitBLT width through the memory-mapped block", (rgr(0x21) << 8) | rgr(0x20), 0x0021);
    ck("200000h + A: BitBLT height", rgr(0x22), 0x05);
    wsr(0x17, 0x00);
    wb(BASE + 0, 0x02);
}

static void test_chip_through_the_board() {
    printf("-- the chip through the board\n");
    // a solid fill through the I/O window
    wgr(0x0e, 0x20);
    wgr(0x01, 0x5a); wgr(0x20, 0x3f); wgr(0x21, 0x00); wgr(0x22, 0x07); wgr(0x23, 0x00);
    wgr(0x24, 0x80); wgr(0x25, 0x00); wgr(0x30, 0xc0); wgr(0x32, 0x0d); wgr(0x33, 0x04);
    wgr(0x28, 0x00); wgr(0x29, 0x10); wgr(0x2a, 0x00);
    wgr(0x31, 0x02);
    int n = 0;
    while ((rgr(0x31) & 1) && ++n < 100000) {}
    bool ok = true;
    for (int y = 0; y < 8; y++) for (int x = 0; x < 64; x++) if (vram[0x1000 + y * 128 + x] != 0x5a) ok = false;
    ck("a 64 x 8 solid fill through the I/O window", ok && vram[0x1000 + 64] == 0, 1);
    // a 64 x 16 8-bpp frame
    for (int i = 0; i < 256; i++) { wb(IO + 0x3c8, (uint8_t)i); wb(IO + 0x3c9, (uint8_t)(i >> 2)); wb(IO + 0x3c9, 0); wb(IO + 0x3c9, (uint8_t)((255 - i) >> 2)); }
    for (int y = 0; y < 16; y++) for (int x = 0; x < 64; x++) vram[y * 128 + x] = (uint8_t)(x * 4 + y);
    const int W = 64, H = 16, chars = 8;
    wcr(0x11, 0x00);
    wcr(0x00, chars + 3); wcr(0x01, chars - 1); wcr(0x02, chars); wcr(0x03, (chars + 7) & 0x1f);
    wcr(0x04, chars + 2); wcr(0x05, (chars + 5) & 0x1f);
    wcr(0x06, H + 6); wcr(0x07, 0x10); wcr(0x09, 0x40); wcr(0x10, H + 2); wcr(0x11, (H + 5) & 0x0f);
    wcr(0x12, H - 1); wcr(0x13, 128 / 8); wcr(0x14, 0); wcr(0x15, H); wcr(0x16, H + 7); wcr(0x18, 0xff);
    wcr(0x0c, 0); wcr(0x0d, 0); wcr(0x1b, 0x02); wcr(0x1d, 0); wcr(0x1a, 0);
    wsr(0x07, 0xa1); wsr(0x01, 0x01);
    for (int i = 0; i < 4; i++) rb(IO + 0x3c6);
    wb(IO + 0x3c6, 0x00); wb(IO + 0x3c6, 0xff);
    wb(IO + 0x3c2, 0x0f);
    wcr(0x17, 0xc3);
    frame_w = W; frame_h = H;
    frame_cur.assign(W * H, 0);
    int target = frames_seen + 3;
    uint64_t t0 = cycles;
    while (frames_seen < target && cycles - t0 < 5000000) tick();
    ok = (int)frame.size() == W * H;
    for (int y = 0; y < H && ok; y++)
        for (int x = 0; x < W; x++) {
            uint8_t i = (uint8_t)(x * 4 + y);
            uint32_t r = (i >> 2) << 2 | (i >> 2) >> 4, b = ((255 - i) >> 2) << 2 | ((255 - i) >> 2) >> 4;
            if ((frame[y * W + x] & 0xffffff) != ((r << 16) | b)) ok = false;
        }
    ck("a 64 x 16 8-bpp frame, pixel for pixel", ok, 1);
    ck("...64 pixels a line", cap_w, W);
    FILE *fp = fopen("obj_picasso4/picasso4-frame.ppm", "wb");
    if (fp) {
        fprintf(fp, "P6\n%d %d\n255\n", W, H);
        for (int i = 0; i < W * H; i++) { uint8_t px[3] = {(uint8_t)(frame[i] >> 16), (uint8_t)(frame[i] >> 8), (uint8_t)frame[i]}; fwrite(px, 1, 3, fp); }
        fclose(fp);
    }
    // the vertical interrupt reaches /INT2 and +408h
    // (CR11[4] = 0 clears and holds clear, CR11[5] = 1 disables: TRM 4.38)
    wcr(0x11, (uint8_t)((rcr(0x11) & ~0x10) & ~0x20));
    wcr(0x11, (uint8_t)(rcr(0x11) | 0x10));
    wgr(0x17, 0x04);
    target = frames_seen + 2;
    t0 = cycles;
    while (frames_seen < target && cycles - t0 < 5000000) tick();
    ck("the vertical interrupt pulls /INT2", m->int2_pull, 1);
    ck("+408h bit 7 shows it", rb(BASE + 0x408) >> 7, 1);
    wcr(0x11, (uint8_t)(rcr(0x11) & ~0x10));
    ck("cleared through CR11[4]", m->int2_pull | (rb(BASE + 0x408) >> 7), 0);
}

// the ports a host that draws the picture itself uses (smol68k's Picasso IV)
static void test_host_ports() {
    printf("-- the host's ports: scan_hold, pclk_stall, the register mirror\n");
    wcr(0x0c, 0x5a);
    ck("mirror: CR0C written through the I/O window", (m->mir_cr[0x0c / 4] >> ((0x0c % 4) * 8)) & 0xff, 0x5a);
    m->scan_hold = 1;
    uint64_t reqs = 0;
    for (int i = 0; i < 200000; i++) { tick(); if (m->m_req) reqs++; }
    ck("scan_hold: the display makes no memory requests", reqs, 0);
    m->scan_hold = 0;
    m->pclk_stall = 1;
    int f0 = frames_seen;
    for (int i = 0; i < 200000; i++) tick();
    ck("pclk_stall: the frame count stands still", frames_seen, f0);
    m->pclk_stall = 0;
    for (int i = 0; i < 200000; i++) tick();
    ck("...and runs again without it", frames_seen > f0, 1);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    setvbuf(stdout, NULL, _IOLBF, 0);
    m = new Vpicasso4;
    test_autoconfig();
    test_windows();
    test_chip_through_the_board();
    test_host_ports();
    printf("tb_picasso4: %d checks, %d failed\n", checks, fails);
    delete m;
    return fails ? 1 : 0;
}
