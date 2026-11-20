/*
 * amigachips_models.h - which verilated models a host actually built.
 *
 * WHY THIS EXISTS. "How many of these chips are wired into the
 * emulator" was being answered by counting what the LIBRARY compiles,
 * which is not the same question and flatters the answer: a model can
 * be in libamigachips.a and be reachable from no device at all. The
 * only honest measure is to run the emulator and ask which models it
 * built.
 *
 * So every shim notes its model as it constructs it, and a host that
 * sets AMIGACHIPS_TRACE=<file> gets the list written there when it
 * exits. `make census` in this directory runs qemu-amiga over every
 * machine and every switch and unions the results, which is how the
 * table in README.md is produced rather than asserted.
 *
 * It costs one strcmp-free pointer append per model constructed, once,
 * and nothing at all when the variable is unset.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_MODELS_H
#define AMIGACHIPS_MODELS_H

#ifdef __cplusplus
extern "C" {
#endif

/* Note that `name` (a verilated class name) has just been built. */
void amigachips_model_note(const char *name);

/*
 * The models this process has built, in the order they first
 * appeared. Returns how many there are; `out` takes up to `max` of
 * them and may be NULL.
 */
unsigned amigachips_model_list(const char **out, unsigned max);

#ifdef __cplusplus
}
#endif

/*
 * Construct a model and note it in one breath, so the two cannot
 * drift apart: every `new Vfoo` in a shim is `AC_NEW(Vfoo)`.
 */
#ifdef __cplusplus
#define AC_NEW(T) (amigachips_model_note(#T), new T)
#endif

#endif
