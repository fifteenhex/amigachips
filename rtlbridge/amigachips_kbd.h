/*
 * amigachips_kbd.h - the Amiga keyboard's microcontroller, behind a C
 * interface.
 *
 * Inside every Amiga keyboard is a 6500/1 (A1000, A2000) or 6570-036
 * (A500) running mask-programmed firmware, and it is the ONLY part of
 * an Amiga that talks to CIA-A as a master: it clocks each keycode out
 * on two open-collector wires and waits for the machine to acknowledge.
 * rtl/kbd6570/kbd6570.sv is that part; this is the wrapper an emulator
 * drives.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * THE MODEL IS TIMED IN MICROSECONDS. KCLK's pulses are tens of
 *     microseconds wide and the handshake timeout is 143 ms, so the
 *     host gives it microseconds (amigachips_kbd_tick_us) rather than
 *     calling it when something happens.
 *   * THE WIRES ARE OPEN COLLECTOR. The keyboard pulls KCLK and KDAT
 *     low or lets the board's pull-up take over, and the MACHINE pulls
 *     KDAT low too -- that is the handshake. So the level on KDAT is
 *     the AND of both, and the host owns that wired-AND: it tells this
 *     model what the wire reads with amigachips_kbd_set_kdat_in().
 *   * A KEY IS A KEY, not a byte. The rotate-left-and-invert the wire
 *     format needs is the chip's job, and getting it wrong gives a
 *     keyboard where every key is a different key.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_KBD_H
#define AMIGACHIPS_KBD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsKbd AmigaChipsKbd;

AmigaChipsKbd *amigachips_kbd_new(void);

/*
 * ...or the same MCU through its CONNECTOR: rtl/kbd6570/kbd6570_pins.sv,
 * where KCLK and KDAT are open-drain pads and KDAT is bidirectional,
 * because the computer answers a byte on the same wire the keyboard
 * sent it on. Every function below behaves the same way, so a host
 * swaps one call -- what changes is that the wire's resolution happens
 * in the pads rather than in the shim, and that "what is this chip
 * pulling" is then a question the shim has to ask the chip rather than
 * read off an output.
 */
AmigaChipsKbd *amigachips_kbd_new_pins(void);
int amigachips_kbd_is_pins(const AmigaChipsKbd *k);
void amigachips_kbd_free(AmigaChipsKbd *k);
void amigachips_kbd_reset(AmigaChipsKbd *k);

/* Advance the keyboard by `us` microseconds. */
void amigachips_kbd_tick_us(AmigaChipsKbd *k, uint64_t us);

/*
 * A key went down or came up: the 7-bit Amiga raw code and the
 * direction. Queued here rather than handed straight to the chip,
 * because the chip takes one key at a time (its own scanner is what
 * would have produced them) and a host's events arrive in bursts.
 * Returns 0 if the queue is full, which is the keyboard's own overflow
 * case and is worth reporting rather than hiding.
 */
int amigachips_kbd_key(AmigaChipsKbd *k, uint8_t code, int key_up);

/* Ctrl + both Amiga keys, held: the reset warning. */
void amigachips_kbd_set_reset_combo(AmigaChipsKbd *k, int held);

/* The KDAT wire as it reads, AFTER the host has resolved the wired-AND
 * between this keyboard and the machine's acknowledge. 1 = released. */
void amigachips_kbd_set_kdat_in(AmigaChipsKbd *k, int level);

/* What this chip is doing to the two wires: 1 = pulling low. */
int amigachips_kbd_kclk_pull(const AmigaChipsKbd *k);
int amigachips_kbd_kdat_pull(const AmigaChipsKbd *k);

/* The keyboard noticed a handshake that never came and resent. */
int amigachips_kbd_code_lost(const AmigaChipsKbd *k);

/*
 * Is there anything to do? A host that ticks a keyboard with nothing
 * in it is burning microseconds a few at a time for no reason, so this
 * says when the clock can stop: nothing queued, neither wire pulled,
 * and no handshake outstanding.
 */
int amigachips_kbd_idle(const AmigaChipsKbd *k);

#ifdef __cplusplus
}
#endif

#endif
