/*
 * test_pads.cpp - can a host drive this pad layer?
 *
 * Compiled once per pad layer, with the model's header and class
 * named on the command line. The question is the same for all of
 * them and it is the one that decides whether a pad layer can be in
 * an emulator at all: with a HOST-SIDE DRIVER inside the design --
 * which is what mkpinwrap.py adds, and what a board has -- does the
 * host's value reach the pin?
 *
 * Driving the inout variable directly does NOT work and that is not
 * a property of the chip: a verilated top-level inout is one
 * variable, the chip's released 'z resolves to zero, and the host's
 * value is overwritten. Put a driver in the design and the two
 * resolve as they would on a board.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include PINS_HDR
#include "verilated.h"

#include <cstdio>
#include <cstring>
#include <type_traits>

/*
 * A PIN VECTOR IS NOT ALWAYS A NUMBER. Up to 64 bits Verilator gives
 * a plain integer and past that a VlWide of 32-bit words -- and some
 * of these chips have more than 64 pins that can be driven (Akiko's
 * nine inouts, Bridgette's three buses). So every access goes
 * through these two.
 */
template <typename V>
static typename std::enable_if<std::is_integral<V>::value>::type
put_bit(V &v, unsigned i, int b)
{
    if (b) {
        v |= (V)1 << i;
    } else {
        v &= ~((V)1 << i);
    }
}

template <typename V>
static typename std::enable_if<!std::is_integral<V>::value>::type
put_bit(V &v, unsigned i, int b)
{
    if (b) {
        v[i >> 5] |= 1u << (i & 31);
    } else {
        v[i >> 5] &= ~(1u << (i & 31));
    }
}

template <typename V>
static typename std::enable_if<std::is_integral<V>::value, int>::type
get_bit(const V &v, unsigned i)
{
    return (int)((v >> i) & 1);
}

template <typename V>
static typename std::enable_if<!std::is_integral<V>::value, int>::type
get_bit(const V &v, unsigned i)
{
    return (int)((v[i >> 5] >> (i & 31)) & 1);
}

/* Clock the model if it has a clock pin, and do nothing if it has
 * not: a pad layer over a combinational chip has none. */
template <typename T>
static auto tick(T *t, int) -> decltype(t->clk, void())
{
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

template <typename T> static void tick(T *t, long)
{
    t->eval();
}

int main(int argc, char **argv)
{
    PINS_CLS *t = new PINS_CLS;
    unsigned carried = 0, bits = PINS_BITS;
    unsigned i;

    Verilated::commandArgs(argc, argv);

    /* every pin released, and a few clocks to settle */
    for (i = 0; i < bits; i++) {
        put_bit(t->host_drv, i, 0);
        put_bit(t->host_oe, i, 0);
    }
    t->eval();
    for (i = 0; i < 8; i++) {
        tick(t, 0);
    }

    /*
     * THE HOST DRIVES EVERY PIN, with a pattern that is not all ones
     * or all zeroes so that a pin stuck either way shows up.
     */
    for (i = 0; i < bits; i++) {
        put_bit(t->host_drv, i, (i & 1) ^ ((i >> 1) & 1));
        put_bit(t->host_oe, i, 1);
    }
    t->eval();
    for (i = 0; i < 4; i++) {
        tick(t, 0);
    }

    /* how many of the chip's pins carried what the host put on them */
    for (i = 0; i < bits; i++) {
        if (get_bit(t->pin_val, i) == ((int)((i & 1) ^ ((i >> 1) & 1)))) {
            carried++;
        }
    }
    printf("  %-24s %3u of %3u pins carried the host's value\n",
           PINS_NAME, carried, bits);
    /*
     * A pin the CHIP is driving does not carry it, and that is the
     * right answer rather than a failure -- a chip that drives /IRQ
     * low is driving it. What would be a failure is NOTHING
     * carrying, which is what driving the inout directly gives.
     */
    if (bits && !carried) {
        printf("  FAIL %s: the host could not drive a single pin\n",
               PINS_NAME);
        return 1;
    }
    return 0;
}
