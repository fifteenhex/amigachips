/*
 * test_buster.c - the Zorro bus controller: who answers, and who
 * gets the bus.
 *
 * The chips are checked in tb/tb_buster.cpp and tb/tb_superbuster.cpp.
 * This is the host's view, and a host that has an expansion bus has
 * exactly two questions for this chip: is more than one card
 * answering this address, and may this card have the bus?
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include "amigachips_buster.h"

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

/* A slot's /SLAVEn is LOW when that card is answering. */
#define SLAVE(n)    (0x7fu & ~(1u << (n)))
#define NOBODY      0x7fu

/*
 * FOUR MODELS NOW, not two: each part as a core and as the part in
 * its socket. On Super Buster the socket is not a formality -- its
 * /SLAVEn lines are inouts there, so "a card answered" becomes the
 * HOST pulling the line low, which is what a card does.
 */
static int use_pins;

static void both(const char *what, unsigned slave_n, int want_any,
                 int want_collision)
{
    int part;

    for (part = AC_BUSTER_Z2; part <= AC_BUSTER_Z3; part++) {
        AmigaChipsBuster *b = use_pins ? amigachips_buster_new_pins(part)
                                       : amigachips_buster_new(part);
        int collision = 0;
        int any = amigachips_buster_decode(b, slave_n, &collision);
        char line[160];

        snprintf(line, sizeof(line), "%s (%s)", what,
                 part == AC_BUSTER_Z2 ? "Buster" : "Super Buster");
        ck(line, any == want_any && collision == want_collision);
        if (any != want_any || collision != want_collision) {
            printf("       any %d want %d, collision %d want %d\n",
                   any, want_any, collision, want_collision);
        }
        amigachips_buster_free(b);
    }
}

static int run(const char *what)
{
    AmigaChipsBuster *b = use_pins
        ? amigachips_buster_new_pins(AC_BUSTER_Z2)
        : amigachips_buster_new(AC_BUSTER_Z2);
    unsigned bg;
    int cpu_br = 1;
    int before = fails;

    printf("\n==== %s ====\n", what);

    printf("\nnobody, somebody, and two somebodies\n");
    both("with no card answering, nothing is claimed", NOBODY, 0, 0);
    both("one card answering is a normal cycle", SLAVE(2), 1, 0);
    /*
     * TWO CARDS AT ONE ADDRESS is what the specification calls a bus
     * collision and says should never happen -- and it happens when
     * autoconfig has gone wrong and two boards have the same base.
     * The controller can see it only because it has each slot's
     * /SLAVEn separately; a bussed one could not.
     */
    both("two cards answering is a COLLISION",
         SLAVE(2) & SLAVE(5), 1, 1);

    printf("\nand the bus is handed over, not taken\n");
    /* slot 3 asks for it, and the 68000 has not granted anything yet */
    bg = amigachips_buster_arbitrate(b, SLAVE(3), 1, 1, &cpu_br);
    printf("       /BG %02x, /BR to the CPU %d\n", bg, cpu_br);
    ck("the controller asks the 68000 first", cpu_br == 0);
    ck("and grants nothing until it answers", bg == 0x7f);
    /* now the CPU grants it */
    bg = amigachips_buster_arbitrate(b, SLAVE(3), 0, 1, &cpu_br);
    printf("       /BG %02x\n", bg);
    ck("then the asking slot gets it", bg == SLAVE(3));
    ck("and only that slot", (~bg & 0x7fu) == (1u << 3));

    amigachips_buster_free(b);
    return fails - before;
}

int main(void)
{
    int core, pads;

    printf("the Zorro bus controller: who answers, and who gets the bus\n");

    use_pins = 0;
    core = run("the cores");
    use_pins = 1;
    pads = run("the parts, in their sockets");
    printf("\ncore %d failure(s), pads %d failure(s)\n", core, pads);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
