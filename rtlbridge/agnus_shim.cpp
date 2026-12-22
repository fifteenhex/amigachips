/*
 * agnus_shim.cpp - amigachips_agnus.h over the WHOLE of Alice.
 *
 * The chip is rtl/agnus8367/agnus_alice.sv with agnus_fat.sv and
 * agnus8367.sv under it, which is nine modules and a DRAM controller.
 * The host's side of it is three pins' worth of work:
 *
 *   * THE REGISTER BUS, which is a write a clock;
 *   * THE DRAM STROBES -- /RAS latches the row, /CAS the column, and
 *     the word address is the two of them together. A read has to be
 *     on `mem_din` when /CAS falls;
 *   * THE RGA BUS, which is every register the chip writes into
 *     Denise and Paula: the fetched bitplane and sprite words, and
 *     the copper's MOVEs.
 *
 * EIGHT MASTER CLOCKS A COLOUR CLOCK, because the memory cycle is six
 * states and has to fit inside a slot. That ratio is the whole cost
 * difference between this bridge and the block ones: they ask the
 * chip for a transaction and evaluate once a colour clock, and this
 * one drives the pins.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_agnus.h"
#include "amigachips_models.h"

#include "Vagnus_alice.h"
#include "Vagnus_alice_pins_wrap.h"
#include "Vagnus_ecs_pins_wrap.h"
#include "Vagnus_fat_pins_wrap.h"
#include "Vagnus8367_pins_wrap.h"
#include "Vagnus_ecs_chip.h"
#include "Vagnus_fat_chip.h"
#include "Vagnus_alice23.h"
#include "Vagnus_ecs2m_chip.h"
#include "Vagnus_alice23_pins_wrap.h"
#include "Vagnus_ecs2m_pins_wrap.h"
#include "verilated.h"

#include <cstdlib>

#define CLKS_PER_CCK    8

/*
 * THREE PARTS, one shim: a Fat Agnus, a Fatter (ECS) one and an
 * Alice. The pins are identical -- all three are the same package
 * with different silicon behind it -- so the host's side is the same
 * code and only the build differs.
 */
/*
 * ...OR THE PART IN ITS SOCKET, which for this chip is the biggest
 * difference in the library: AGNUS HAS ONE DATA BUS. The core has
 * cpu_din, dout, mem_din, mem_dout and rga_data -- five ports -- and
 * the package has D(0:15), which carries every one of them in turn.
 * A register write, a DRAM read, a DRAM write and the word Agnus
 * hands to Denise all go over the same sixteen pins, and which it is
 * at any moment is decided by /RAS, /CAS, DRAM_WE and RGA_WE, all of
 * which are pins.
 *
 * The sync pins are bidirectional too, because a genlocked machine
 * takes its sync from outside: ERSY says which way they point.
 */
struct AmigaChipsAgnus {
    Vagnus_alice *top;
    Vagnus_ecs_chip *ecs;
    Vagnus_fat_chip *fat;
    Vagnus_alice_pins_wrap *alicep;
    Vagnus_ecs_pins_wrap *ecsp;
    Vagnus_fat_pins_wrap *fatp;
    Vagnus8367_pins_wrap *ocsp;
    /* the same cores built as other parts: an Alice reporting $23 and
     * a 2 MB Fatter Agnus reporting $22 (Makefile, GEN_alice23 and
     * GEN_agnusecs2m), as cores and in their sockets */
    Vagnus_alice23 *top23;
    Vagnus_ecs2m_chip *ecs2;
    Vagnus_alice23_pins_wrap *alice23p;
    Vagnus_ecs2m_pins_wrap *ecs2p;
    AmigaChipsAgnusOps ops;
    int prev_ras, prev_cas;
    unsigned row;
    unsigned reads, writes;
    unsigned clks;              /* master clocks a colour clock */
};

#define ANY(a, expr) ((a)->top ? ((a)->top->expr) :            \
                      (a)->top23 ? ((a)->top23->expr) :         \
                      (a)->ecs ? ((a)->ecs->expr) :             \
                      (a)->ecs2 ? ((a)->ecs2->expr) :           \
                      (a)->fat ? ((a)->fat->expr) :             \
                      (a)->alicep ? ((a)->alicep->expr) :       \
                      (a)->alice23p ? ((a)->alice23p->expr) :   \
                      (a)->ecsp ? ((a)->ecsp->expr) :           \
                      (a)->ecs2p ? ((a)->ecs2p->expr) :         \
                      (a)->fatp ? ((a)->fatp->expr) : ((a)->ocsp->expr))

#define AGNUS_PINS(a)   ((a)->alicep || (a)->alice23p || (a)->ecsp || \
                         (a)->ecs2p || (a)->fatp || (a)->ocsp)
#define AGNUS_PIN_DO(a, f, ...)                                 \
    ((a)->alicep ? f((a)->alicep, ##__VA_ARGS__) :               \
     (a)->alice23p ? f((a)->alice23p, ##__VA_ARGS__) :           \
     (a)->ecsp ? f((a)->ecsp, ##__VA_ARGS__) :                   \
     (a)->ecs2p ? f((a)->ecs2p, ##__VA_ARGS__) :                 \
     (a)->fatp ? f((a)->fatp, ##__VA_ARGS__) : f((a)->ocsp, ##__VA_ARGS__))

/*
 * WHERE D IS IN THE PIN VECTOR, and it is not the same on all four:
 * the three later parts declare /HSY and /VSY first and then D, and
 * the original 8367 declares D first. mkpinwrap.py packs in port
 * order, so the base is a property of the part.
 */
static unsigned ag_dbase(Vagnus_alice_pins_wrap *) { return 2; }
static unsigned ag_dbase(Vagnus_ecs_pins_wrap *) { return 2; }
static unsigned ag_dbase(Vagnus_fat_pins_wrap *) { return 2; }
static unsigned ag_dbase(Vagnus_alice23_pins_wrap *) { return 2; }
static unsigned ag_dbase(Vagnus_ecs2m_pins_wrap *) { return 2; }
static unsigned ag_dbase(Vagnus8367_pins_wrap *) { return 0; }

template <typename T> static uint16_t agnus_bus(T *t)
{
    return (uint16_t)((t->pin_val >> ag_dbase(t)) & 0xffffu);
}

template <typename T> static void agnus_drive(T *t, uint16_t v, int on)
{
    unsigned base = ag_dbase(t);

    if (on) {
        t->host_drv = (uint32_t)v << base;
        t->host_oe = 0xffffu << base;
    } else {
        t->host_oe = 0;
    }
    t->eval();
}

/*
 * THE FOUR PLACES THE DATA BUS IS, which is where the core and the
 * part really differ. On the core each has its own port; on the
 * package they are all D(0:15), and the host has to drive it or read
 * it according to what the strobes say.
 */
template <typename T> static uint32_t agnus_ra(T *t) { return t->dram_addr; }
template <typename T> static uint16_t agnus_mem_out(T *t)
{
    return t->mem_dout;
}
template <typename T> static void agnus_mem_in(T *t, uint16_t v)
{
    t->mem_din = v;
}
template <typename T> static uint16_t agnus_rga(T *t) { return t->rga_data; }

#define AGNUS_PIN_ACCESSORS(CLS)                                \
    static uint32_t agnus_ra(CLS *t) { return t->ra; }          \
    static uint16_t agnus_mem_out(CLS *t) { return agnus_bus(t); } \
    static void agnus_mem_in(CLS *t, uint16_t v)                \
    {                                                           \
        /* the memory drives the bus for the chip's read, and    \
         * lets go again the moment the strobe passes */        \
        agnus_drive(t, v, 1);                                   \
    }                                                           \
    static uint16_t agnus_rga(CLS *t) { return agnus_bus(t); }

AGNUS_PIN_ACCESSORS(Vagnus_alice_pins_wrap)
AGNUS_PIN_ACCESSORS(Vagnus_ecs_pins_wrap)
AGNUS_PIN_ACCESSORS(Vagnus_alice23_pins_wrap)
AGNUS_PIN_ACCESSORS(Vagnus_ecs2m_pins_wrap)
AGNUS_PIN_ACCESSORS(Vagnus_fat_pins_wrap)

/* One master clock, with the pins read afterwards. */
template <typename T> static void clk_pins(AmigaChipsAgnus *a, T *t, int cck)
{
    uint16_t bus, rga;

    t->cck = cck;
    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();

    /*
     * THE BUS IS SAMPLED ONCE, BEFORE ANYTHING IS DRIVEN ONTO IT.
     * On the part there is only one of it: the word the chip is
     * writing to memory and the word it is handing to Denise are the
     * same sixteen pins, so a host that answered a memory read first
     * and then looked for the copper's write would read back its own
     * answer. (On the core these are two separate ports and the two
     * reads are free.) That is a mistake this shim made for exactly
     * one test run.
     */
    bus = agnus_mem_out(t);
    rga = agnus_rga(t);

    /*
     * THE MEMORY IS DRAM. The row arrives with /RAS and the column
     * with /CAS, and the word address is bits 20..11 and 10..1 of
     * what the chip wanted -- see agnus_fat.sv, which splits it.
     */
    if (a->prev_ras && !t->ras_n) {
        a->row = agnus_ra(t);
    }
    if (a->prev_cas && !t->cas_n) {
        uint32_t addr = (a->row << 10) | agnus_ra(t);

        if (!t->dram_we_n) {
            a->ops.write16(a->ops.opaque, addr, bus);
            a->writes++;
        } else {
            agnus_mem_in(t, a->ops.read16(a->ops.opaque, addr));
            a->reads++;
        }
    }
    a->prev_ras = t->ras_n;
    a->prev_cas = t->cas_n;

    /* ...and what the chip wrote into the rest of the chipset */
    if (t->rga_we && a->ops.rga_write) {
        a->ops.rga_write(a->ops.opaque, (unsigned)t->rga_addr << 1, rga);
    }

    t->cck = 0;
    t->eval();
}

/*
 * THE ORIGINAL 8367 HAS NO DRAM CONTROLLER. That arrived with the Fat
 * Agnus; the A1000's part asks the board for a word with /MEMREQ and
 * waits for /MEMACK, and the board's memory controller does the rows
 * and columns. So its cycle is a different shape -- a request and an
 * acknowledgement rather than two strobes -- and it is the only pad
 * layer here whose memory interface is not the core's at all.
 */
static void clk_8367(AmigaChipsAgnus *a, int cck)
{
    Vagnus8367_pins_wrap *t = a->ocsp;

    /*
     * THE ACKNOWLEDGEMENT COSTS NO EXTRA CLOCKS. The first version
     * of this serviced the request and then clocked the chip twice
     * more to deliver /MEMACK -- which gave the 8367 more master
     * clocks per colour clock than the host was counting, and a
     * display drawn from DMA slots that had drifted. The picture was
     * a smear of blue lines, and it is the reason this is written
     * down: a board answers a request DURING the cycle, not by
     * adding cycles to it.
     *
     * So: the acknowledgement is cleared here and raised at the end,
     * which the next call's edge takes.
     */
    /*
     * THE BOARD ANSWERS WITHIN THE CYCLE, which is what the core
     * means by "if the memory answers in the same cycle there is
     * nothing to carry" (agnus8367.sv, the slot carry): /MEMACK and
     * the word have to be on the pins BEFORE the clock edge that
     * consumes the request, not after it.
     *
     * Two wrong versions got here first, and both are worth the
     * space. Clocking the chip twice more to deliver the
     * acknowledgement gave it more master clocks per colour clock
     * than the host was counting, and the display drifted into a
     * smear of blue lines. Answering AFTER the edge instead left
     * every fetch returning nothing, and the screen went white --
     * the Amiga's colour 0, which is what a bitplane of zeroes is.
     */
    t->mem_ack = 0;
    t->cck = cck;
    t->eval();

    if (t->mem_req) {
        uint32_t addr = (uint32_t)t->mem_addr;

        if (t->mem_wr) {
            a->ops.write16(a->ops.opaque, addr, agnus_bus(t));
            a->writes++;
        } else {
            t->mem_din = a->ops.read16(a->ops.opaque, addr);
            a->reads++;
        }
        t->mem_ack = 1;
        t->eval();
    }

    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();

    if (t->rga_we && a->ops.rga_write) {
        a->ops.rga_write(a->ops.opaque, (unsigned)t->rga_addr << 1,
                         agnus_bus(t));
    }

    t->cck = 0;
    t->eval();
}

static void clk1(AmigaChipsAgnus *a, int cck)
{
    if (a->top) {
        clk_pins(a, a->top, cck);
    } else if (a->top23) {
        clk_pins(a, a->top23, cck);
    } else if (a->ecs) {
        clk_pins(a, a->ecs, cck);
    } else if (a->ecs2) {
        clk_pins(a, a->ecs2, cck);
    } else if (a->fat) {
        clk_pins(a, a->fat, cck);
    } else if (a->alicep) {
        clk_pins(a, a->alicep, cck);
    } else if (a->alice23p) {
        clk_pins(a, a->alice23p, cck);
    } else if (a->ecsp) {
        clk_pins(a, a->ecsp, cck);
    } else if (a->ecs2p) {
        clk_pins(a, a->ecs2p, cck);
    } else if (a->fatp) {
        clk_pins(a, a->fatp, cck);
    } else {
        clk_8367(a, cck);
    }
    /*
     * THE MEMORY HOLDS THE WORD UNTIL THE STROBE ENDS, which is what
     * a DRAM does and what the chip is waiting for: releasing the bus
     * at the end of the master clock that answered the read takes the
     * word away before Agnus has latched it, and the copper then
     * fetches nothing at all -- which is how this was found.
     */
    if (AGNUS_PINS(a) && a->prev_cas) {
        AGNUS_PIN_DO(a, agnus_drive, 0, 0);
    }
}

/* The pins all four share, whichever side of the package they are. */
template <typename T> static void init_common(T *t)
{
    t->clk = 0;
    t->rst = 1;
    t->cck = 0;
    t->ntsc = 0;
    t->lace = 0;
    t->ersy = 0;
    t->lpen = 0;
    t->lp_n = 1;
    t->cpu_we = 0;
    t->cpu_addr = 0;
    t->dsk_req = 0;
    t->aud_req = 0;
    t->aud_reload = 0;
    t->cpu_req = 0;
    t->eval();
}

template <typename T> static void init(T *t)
{
    t->hsy_n = 1;
    t->vsy_n = 1;
    t->cpu_din = 0;
    t->mem_din = 0;
    init_common(t);
}

template <typename T> static void init_pins(T *t)
{
    /* every bus released: the sync pins are the chip's unless a
     * genlock is driving them, and D is the board's between cycles */
    t->host_drv = 0;
    t->host_oe = 0;
    init_common(t);
}

extern "C" {

/*
 * WHICH BUILD IS THE PART. `chip_id` is what VPOSR's bits 14..8 report
 * on a PAL machine and `ram_512k` the chip RAM it addresses, in 512 KB
 * units; each pair the library has is a Verilator build of the core
 * with those parameters, and a pair it has not is refused -- a host
 * that asks for a 2 MB part and gets the 1 MB one would see a fetch
 * above 1 MB wrap in the chip and not in the blocks, silently.
 */
static int agnus_build(int part, unsigned chip_id, unsigned ram_512k)
{
    switch (part) {
    case AC_AGNUS_FAT:
    case AC_AGNUS_8367:
        return chip_id == 0x00 && ram_512k == 1 ? 0 : -1;
    case AC_AGNUS_ECS:
        return chip_id == 0x20 && ram_512k == 2 ? 0 :
               chip_id == 0x22 && ram_512k == 4 ? 1 : -1;
    case AC_AGNUS_ALICE:
        return chip_id == 0x22 && ram_512k == 4 ? 0 :
               chip_id == 0x23 && ram_512k == 4 ? 1 : -1;
    }
    return -1;
}

static AmigaChipsAgnus *agnus_alloc(const AmigaChipsAgnusOps *ops)
{
    AmigaChipsAgnus *a = (AmigaChipsAgnus *)calloc(1, sizeof(*a));

    if (!a || !ops || !ops->read16 || !ops->write16) {
        free(a);
        return NULL;
    }
    a->ops = *ops;
    a->prev_ras = 1;
    a->prev_cas = 1;
    a->clks = CLKS_PER_CCK;
    return a;
}

AmigaChipsAgnus *amigachips_agnus_new(const AmigaChipsAgnusOps *ops,
                                      int part, unsigned chip_id,
                                      unsigned ram_512k)
{
    int b = agnus_build(part, chip_id, ram_512k);
    AmigaChipsAgnus *a;

    if (b < 0 || part == AC_AGNUS_8367) {
        return NULL;
    }
    a = agnus_alloc(ops);
    if (!a) {
        return NULL;
    }
    switch (part) {
    case AC_AGNUS_FAT:
        a->fat = AC_NEW(Vagnus_fat_chip);
        init(a->fat);
        break;
    case AC_AGNUS_ECS:
        if (b) {
            a->ecs2 = AC_NEW(Vagnus_ecs2m_chip);
            init(a->ecs2);
        } else {
            a->ecs = AC_NEW(Vagnus_ecs_chip);
            init(a->ecs);
        }
        break;
    default:
        if (b) {
            a->top23 = AC_NEW(Vagnus_alice23);
            init(a->top23);
        } else {
            a->top = AC_NEW(Vagnus_alice);
            init(a->top);
        }
        break;
    }
    amigachips_agnus_reset(a);
    return a;
}

/*
 * ...and the same parts in their sockets. There are FOUR pad layers
 * here and only three cores: agnus8367_pins.sv is the original
 * 8367 -- the one in an A1000 -- beside the Fat, the Fatter and
 * Alice, and nothing in this library reached it before.
 */
AmigaChipsAgnus *amigachips_agnus_new_pins(const AmigaChipsAgnusOps *ops,
                                           int part, unsigned chip_id,
                                           unsigned ram_512k)
{
    int b = agnus_build(part, chip_id, ram_512k);
    AmigaChipsAgnus *a;

    if (b < 0) {
        return NULL;
    }
    a = agnus_alloc(ops);
    if (!a) {
        return NULL;
    }
    switch (part) {
    case AC_AGNUS_FAT:
        a->fatp = AC_NEW(Vagnus_fat_pins_wrap);
        init_pins(a->fatp);
        break;
    case AC_AGNUS_ECS:
        if (b) {
            a->ecs2p = AC_NEW(Vagnus_ecs2m_pins_wrap);
            init_pins(a->ecs2p);
        } else {
            a->ecsp = AC_NEW(Vagnus_ecs_pins_wrap);
            init_pins(a->ecsp);
        }
        break;
    case AC_AGNUS_8367:
        a->ocsp = AC_NEW(Vagnus8367_pins_wrap);
        a->ocsp->mem_din = 0;
        a->ocsp->mem_ack = 0;
        init_pins(a->ocsp);
        break;
    default:
        if (b) {
            a->alice23p = AC_NEW(Vagnus_alice23_pins_wrap);
            init_pins(a->alice23p);
        } else {
            a->alicep = AC_NEW(Vagnus_alice_pins_wrap);
            init_pins(a->alicep);
        }
        break;
    }
    amigachips_agnus_reset(a);
    return a;
}

int amigachips_agnus_is_pins(const AmigaChipsAgnus *a)
{
    return AGNUS_PINS(a);
}

void amigachips_agnus_free(AmigaChipsAgnus *a)
{
    if (!a) {
        return;
    }
    delete a->top;
    delete a->top23;
    delete a->ecs;
    delete a->ecs2;
    delete a->fat;
    delete a->alicep;
    delete a->alice23p;
    delete a->ecsp;
    delete a->ecs2p;
    delete a->fatp;
    delete a->ocsp;
    free(a);
}

void amigachips_agnus_reset(AmigaChipsAgnus *a)
{
    ANY(a, rst) = 1;
    clk1(a, 0);
    clk1(a, 0);
    ANY(a, rst) = 0;
    clk1(a, 0);
    a->reads = 0;
    a->writes = 0;
}

void amigachips_agnus_write(AmigaChipsAgnus *a, unsigned reg, uint16_t val)
{
    ANY(a, cpu_addr) = (reg >> 1) & 0xff;
    ANY(a, cpu_we) = 1;
    if (AGNUS_PINS(a)) {
        /* the CPU holds the word on D for the cycle */
        AGNUS_PIN_DO(a, agnus_drive, val, 1);
    } else if (a->top) {
        a->top->cpu_din = val;
    } else if (a->top23) {
        a->top23->cpu_din = val;
    } else if (a->ecs) {
        a->ecs->cpu_din = val;
    } else if (a->ecs2) {
        a->ecs2->cpu_din = val;
    } else {
        a->fat->cpu_din = val;
    }
    clk1(a, 0);
    ANY(a, cpu_we) = 0;
    ANY(a, cpu_addr) = 0;
    ANY(a, eval());
}

uint16_t amigachips_agnus_read(AmigaChipsAgnus *a, unsigned reg, int *oe)
{
    uint16_t v;

    ANY(a, cpu_addr) = (reg >> 1) & 0xff;
    ANY(a, cpu_we) = 0;
    ANY(a, eval());
    if (AGNUS_PINS(a)) {
        /* the chip is driving D if it answers at all; a package has
         * no enable to read, so what the host gets is the bus */
        v = AGNUS_PIN_DO(a, agnus_bus);
        if (oe) {
            *oe = v != 0xffff;
        }
    } else if (a->top) {
        v = a->top->dout;
        if (oe) {
            *oe = a->top->dout_oe;
        }
    } else if (a->top23) {
        v = a->top23->dout;
        if (oe) {
            *oe = a->top23->dout_oe;
        }
    } else if (a->ecs) {
        v = a->ecs->dout;
        if (oe) {
            *oe = a->ecs->dout_oe;
        }
    } else if (a->ecs2) {
        v = a->ecs2->dout;
        if (oe) {
            *oe = a->ecs2->dout_oe;
        }
    } else {
        v = a->fat->dout;
        if (oe) {
            *oe = a->fat->dout_oe;
        }
    }
    ANY(a, cpu_addr) = 0;
    ANY(a, eval());
    return v;
}

void amigachips_agnus_set_clocks(AmigaChipsAgnus *a, unsigned clks)
{
    a->clks = clks < 2 ? 2 : clks;
}

void amigachips_agnus_run(AmigaChipsAgnus *a, unsigned ccks)
{
    unsigned h, i;

    for (h = 0; h < ccks; h++) {
        clk1(a, 1);
        for (i = 1; i < a->clks; i++) {
            clk1(a, 0);
        }
    }
}

unsigned amigachips_agnus_vpos(const AmigaChipsAgnus *a)
{
    AmigaChipsAgnus *aa = (AmigaChipsAgnus *)a;

    return ANY(aa, vpos);
}

unsigned amigachips_agnus_hpos(const AmigaChipsAgnus *a)
{
    AmigaChipsAgnus *aa = (AmigaChipsAgnus *)a;

    return ANY(aa, hpos);
}

unsigned amigachips_agnus_reads(const AmigaChipsAgnus *a)
{
    return a->reads;
}

unsigned amigachips_agnus_writes(const AmigaChipsAgnus *a)
{
    return a->writes;
}

}
