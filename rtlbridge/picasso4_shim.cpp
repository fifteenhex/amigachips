/*
 * picasso4_shim.cpp - amigachips_picasso4.h over the verilated Picasso IV.
 *
 * Plumbing only; the board is rtl/picasso4/picasso4.sv and the chip in
 * it is retrochips' gd5446. The shim is the rest of the card: 4 Mbytes
 * of DRAM and the flash, both answered in a tick, the Zorro port driven
 * with 68000 lane rules, a frame grabber on the VGA output, and the
 * chip's C render called with pointers into this model's register state.
 * Two models: Vpicasso4 (no flash) and Vpicasso4flash (HAS_FLASH = 1);
 * which one is built depends on whether an image was given.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_picasso4.h"
#include "amigachips_models.h"
#include "retrochips_gd5446.h"
#include "Vpicasso4.h"
#include "Vpicasso4___024root.h"
#include "Vpicasso4flash.h"
#include "Vpicasso4flash___024root.h"
#include "verilated.h"

#include <cstring>
#include <vector>

namespace {
const size_t VRAM_SIZE = 4u * 1024 * 1024;
const size_t FLASH_SIZE = 128u * 1024;
}

// the two classes have the same ports; a tiny adaptor hides which one
struct Model {
    Vpicasso4 *a = nullptr;
    Vpicasso4flash *b = nullptr;
#define P4_FWD(name) \
    auto &name() { return a ? a->name : b->name; }
    P4_FWD(clk) P4_FWD(rst) P4_FWD(diag_valid) P4_FWD(cfgin) P4_FWD(cfgout)
    P4_FWD(z_req) P4_FWD(z_cfg) P4_FWD(z_we) P4_FWD(z_addr) P4_FWD(z_be) P4_FWD(z_wdata)
    P4_FWD(z_ack) P4_FWD(z_slave) P4_FWD(z_rdata) P4_FWD(configured) P4_FWD(shutup) P4_FWD(base_hi)
    P4_FWD(int2_pull)
    P4_FWD(m_req) P4_FWD(m_we) P4_FWD(m_addr) P4_FWD(m_be) P4_FWD(m_wdata) P4_FWD(m_ack) P4_FWD(m_rdata)
    P4_FWD(fl_req) P4_FWD(fl_we) P4_FWD(fl_addr) P4_FWD(fl_wdata) P4_FWD(fl_ack) P4_FWD(fl_rdata)
    P4_FWD(pix_de) P4_FWD(pix_rgb) P4_FWD(frame) P4_FWD(fifo_underruns)
#undef P4_FWD
    void eval() { if (a) a->eval(); else b->eval(); }
    // the chip's register state (public_flat_rd in retrochips' RTL)
    RetrochipsGd5446State state(const uint8_t *vram) {
        RetrochipsGd5446State st;
#define P4_ST(root) \
        st.cr = &root->picasso4__DOT__u_gd__DOT__cr[0]; \
        st.sr = &root->picasso4__DOT__u_gd__DOT__sr[0]; \
        st.misc = root->picasso4__DOT__u_gd__DOT__misc; \
        st.hdr = root->picasso4__DOT__u_gd__DOT__hdr; \
        st.pixmask = root->picasso4__DOT__u_gd__DOT__pixmask; \
        st.cur_x = ((unsigned)st.sr[0x10] << 3) | root->picasso4__DOT__u_gd__DOT__cur_x_lo; \
        st.cur_y = ((unsigned)st.sr[0x11] << 3) | root->picasso4__DOT__u_gd__DOT__cur_y_lo; \
        st.pal = &root->picasso4__DOT__u_gd__DOT__pal[0]; \
        st.pal_x = &root->picasso4__DOT__u_gd__DOT__pal_x[0];
        if (a) { P4_ST(a->rootp) } else { P4_ST(b->rootp) }
#undef P4_ST
        st.vram = vram;
        return st;
    }
    bool blt_busy() { return a ? a->rootp->picasso4__DOT__u_gd__DOT__blt_busy : b->rootp->picasso4__DOT__u_gd__DOT__blt_busy; }
    uint8_t grx() { return a ? a->rootp->picasso4__DOT__u_gd__DOT__grx : b->rootp->picasso4__DOT__u_gd__DOT__grx; }
};

struct AmigaChipsPicasso4 {
    Model m;
    uint64_t ticks;
    unsigned poll_boost;
    uint8_t *vram, *flash;
    bool has_flash;
    // flash transaction in flight
    bool fl_pending, fl_w;
    uint32_t fl_a;
    uint8_t fl_d;
    // frame grabbing
    std::vector<uint32_t> cur, last;
    int cap_x, cap_y, cap_w, last_w, last_h;
    bool last_de;
    uint64_t frames;
};

static void tick(AmigaChipsPicasso4 *p) {
    Model &m = p->m;
    m.clk() = 0;
    m.eval();
    m.m_ack() = m.m_req();
    if (m.m_req()) {
        uint32_t a = (uint32_t)m.m_addr() * 8;
        if (m.m_we()) {
            for (int i = 0; i < 8; i++)
                if (m.m_be() & (1u << i)) p->vram[a + i] = (uint8_t)(m.m_wdata() >> (8 * i));
        } else {
            uint64_t q = 0;
            for (int i = 0; i < 8; i++) q |= (uint64_t)p->vram[a + i] << (8 * i);
            m.m_rdata() = q;
        }
    }
    m.fl_ack() = 0;
    if (p->fl_pending) {
        if (p->fl_w) p->flash[p->fl_a] = p->fl_d; else m.fl_rdata() = p->flash[p->fl_a];
        m.fl_ack() = 1;
        p->fl_pending = false;
    }
    if (m.fl_req()) { p->fl_pending = true; p->fl_a = m.fl_addr() & (FLASH_SIZE - 1); p->fl_w = m.fl_we(); p->fl_d = m.fl_wdata(); }
    m.eval();
    m.clk() = 1;
    m.eval();
    p->ticks++;

    if (m.frame()) {
        p->last.swap(p->cur);
        p->last_w = p->cap_w;
        p->last_h = p->cap_y + (p->last_de ? 1 : 0);
        p->frames++;
        p->cur.clear();
        p->cap_x = p->cap_y = 0;
        p->cap_w = 0;
        p->last_de = false;
    }
    if (m.pix_de()) {
        p->cur.push_back(m.pix_rgb());
        p->cap_x++;
    } else if (p->last_de) {
        if (p->cap_w == 0) p->cap_w = p->cap_x;
        p->cap_x = 0;
        p->cap_y++;
    }
    p->last_de = m.pix_de();
}

extern "C" {

AmigaChipsPicasso4 *amigachips_picasso4_new(const uint8_t *flash, size_t flash_len) {
    AmigaChipsPicasso4 *p = new AmigaChipsPicasso4();
    p->has_flash = flash != nullptr;
    if (p->has_flash) p->m.b = AC_NEW(Vpicasso4flash);
    else p->m.a = AC_NEW(Vpicasso4);
    p->vram = new uint8_t[VRAM_SIZE]();
    p->flash = new uint8_t[FLASH_SIZE];
    memset(p->flash, 0xff, FLASH_SIZE);
    if (flash) memcpy(p->flash, flash, flash_len < FLASH_SIZE ? flash_len : FLASH_SIZE);
    p->poll_boost = 64;
    p->m.cfgin() = 1;
    p->m.diag_valid() = p->has_flash;     // the image is in the flash from the start
    amigachips_picasso4_reset(p);
    return p;
}

void amigachips_picasso4_free(AmigaChipsPicasso4 *p) {
    delete p->m.a;
    delete p->m.b;
    delete[] p->vram;
    delete[] p->flash;
    delete p;
}

void amigachips_picasso4_reset(AmigaChipsPicasso4 *p) {
    p->m.rst() = 1;
    p->m.z_req() = 0;
    for (int i = 0; i < 4; i++) tick(p);
    p->m.rst() = 0;
    tick(p);
    p->cur.clear();
    p->cap_x = p->cap_y = p->cap_w = 0;
    p->last_de = false;
    p->fl_pending = false;
}

void amigachips_picasso4_run(AmigaChipsPicasso4 *p, uint64_t n) {
    while (n-- > 0) tick(p);
}

uint64_t amigachips_picasso4_ticks(const AmigaChipsPicasso4 *p) { return p->ticks; }

// one Zorro access with 68000 lanes: z_be[3] is the byte at the lowest address
static uint32_t zaccess(AmigaChipsPicasso4 *p, uint32_t addr, int size, bool we, uint32_t val, bool cfg, int *slave) {
    Model &m = p->m;
    // the lane of the access's LOWEST byte: a byte at A is lane 3 - A%4, a
    // word at A%4 = 0 is lanes 3:2 (shift 16), at A%4 = 2 lanes 1:0
    unsigned shift = (size == 1) ? 8 * (3 - (addr & 3)) : (size == 2) ? ((addr & 2) ? 0 : 16) : 0;
    unsigned be = (size == 1) ? 1u << (shift / 8) : (size == 2) ? 3u << (shift / 8) : 0xfu;
    uint32_t data = (size == 4) ? val : (val & ((1u << (8 * size)) - 1u)) << shift;
    m.z_addr() = addr & ~3u;
    m.z_we() = we;
    m.z_be() = be;
    m.z_wdata() = data;
    m.z_cfg() = cfg;
    m.z_req() = 1;
    uint64_t t0 = p->ticks;
    do {
        tick(p);
        if (p->ticks - t0 > 20000000ull) break;
    } while (!m.z_ack());
    uint32_t rd = m.z_rdata();
    if (slave) *slave = m.z_slave();
    m.z_req() = 0;
    tick(p);
    return (size == 4) ? rd : (rd >> shift) & ((1u << (8 * size)) - 1u);
}

uint32_t amigachips_picasso4_read(AmigaChipsPicasso4 *p, uint32_t addr, int size, int *slave) {
    uint32_t v = zaccess(p, addr, size, false, 0, false, slave);
    if (p->poll_boost && p->m.blt_busy()) {
        uint32_t off = addr - ((uint32_t)p->m.base_hi() << 25);
        bool io = (off >> 21) == 3 && ((off >> 10) & 0x7ff) == 0;
        if (io && (off & 0x3ff) == 0x3cf && p->m.grx() == 0x31) amigachips_picasso4_run(p, p->poll_boost);
    }
    return v;
}

void amigachips_picasso4_write(AmigaChipsPicasso4 *p, uint32_t addr, int size, uint32_t val, int *slave) {
    zaccess(p, addr, size, true, val, false, slave);
}

void amigachips_picasso4_set_cfgin(AmigaChipsPicasso4 *p, int level) {
    p->m.cfgin() = !!level;
    p->m.eval();
}

uint32_t amigachips_picasso4_cfg_read(AmigaChipsPicasso4 *p, uint32_t offset, int size) {
    return zaccess(p, offset & 0xfff, size, false, 0, true, nullptr);
}

void amigachips_picasso4_cfg_write(AmigaChipsPicasso4 *p, uint32_t offset, int size, uint32_t val) {
    zaccess(p, offset & 0xfff, size, true, val, true, nullptr);
}

void amigachips_picasso4_configure(AmigaChipsPicasso4 *p, uint32_t base) {
    int save = p->m.cfgin();
    p->m.cfgin() = 1;
    zaccess(p, 0x44, 2, true, base >> 16, true, nullptr);
    p->m.cfgin() = save;
}

int amigachips_picasso4_configured(const AmigaChipsPicasso4 *p, uint32_t *base) {
    Model &m = const_cast<Model &>(p->m);
    if (base) *base = (uint32_t)m.base_hi() << 25;
    return m.configured();
}

int amigachips_picasso4_shutup(const AmigaChipsPicasso4 *p) {
    return const_cast<Model &>(p->m).shutup();
}

void amigachips_picasso4_autoconfig(const AmigaChipsPicasso4 *p, uint8_t *er_type, uint8_t *er_product,
                                    uint8_t *er_flags, uint16_t *er_manufacturer, uint32_t *size) {
    // the values rtl/picasso4/picasso4.sv answers with (doc/picasso4.md)
    if (er_type) *er_type = 0x81 | (p->has_flash ? 0x10 : 0);
    if (er_product) *er_product = 0x18;
    if (er_flags) *er_flags = 0x30;
    if (er_manufacturer) *er_manufacturer = 0x0877;
    if (size) *size = 32u << 20;
}

int amigachips_picasso4_int2(AmigaChipsPicasso4 *p) { return p->m.int2_pull(); }

uint8_t *amigachips_picasso4_vram(AmigaChipsPicasso4 *p, size_t *size) {
    if (size) *size = VRAM_SIZE;
    return p->vram;
}

uint8_t *amigachips_picasso4_flash(AmigaChipsPicasso4 *p, size_t *size) {
    if (size) *size = FLASH_SIZE;
    return p->flash;
}

int amigachips_picasso4_mode(AmigaChipsPicasso4 *p, int *width, int *height, int *bpp,
                             uint32_t *pixel_clock_hz, uint32_t *frame_ticks) {
    RetrochipsGd5446State st = p->m.state(p->vram);
    return retrochips_gd5446_mode_state(&st, width, height, bpp, pixel_clock_hz, frame_ticks);
}

int amigachips_picasso4_run_frame(AmigaChipsPicasso4 *p, uint64_t max_ticks,
                                  const uint32_t **pixels, int *w, int *h) {
    uint64_t f0 = p->frames, t0 = p->ticks;
    while (p->frames == f0) {
        tick(p);
        if (p->ticks - t0 >= max_ticks) return 0;
    }
    if (pixels) *pixels = p->last.data();
    if (w) *w = p->last_w;
    if (h) *h = p->last_h;
    return 1;
}

int amigachips_picasso4_render(AmigaChipsPicasso4 *p, uint32_t *out, int max_pixels) {
    RetrochipsGd5446State st = p->m.state(p->vram);
    return retrochips_gd5446_render_state(&st, out, max_pixels);
}

void amigachips_picasso4_set_poll_boost(AmigaChipsPicasso4 *p, unsigned t) { p->poll_boost = t; }
int amigachips_picasso4_blt_busy(AmigaChipsPicasso4 *p) { return p->m.blt_busy(); }
unsigned amigachips_picasso4_underruns(AmigaChipsPicasso4 *p) { return p->m.fifo_underruns(); }

}  /* extern "C" */
