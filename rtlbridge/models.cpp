/*
 * models.cpp - the census: which models this process built.
 *
 * See amigachips_models.h for why. The list is a flat array of
 * pointers to the string literals the shims pass in, so there is
 * nothing to free and no allocation on the path a host actually
 * runs; the only work is a linear scan to keep it unique, over a
 * list that is at most as long as the number of models in the
 * library.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_models.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#define AC_MODELS_MAX 256

static const char *ac_models[AC_MODELS_MAX];
static unsigned ac_nmodels;

/*
 * WRITTEN AS IT HAPPENS, not at exit. The first version of this
 * registered an atexit handler, and an atexit handler does not run
 * when the process is killed -- which is how every emulator run in
 * the census ends, because a host that boots a machine for twelve
 * seconds ends it with a signal. The census duly reported that
 * qemu-amiga built no models at all, which was true of the
 * measurement and of nothing else.
 */
static void ac_note_out(const char *name)
{
    const char *path = getenv("AMIGACHIPS_TRACE");
    FILE *f;

    if (!path) {
        return;
    }
    f = fopen(path, "a");
    if (!f) {
        return;
    }
    fprintf(f, "%s\n", name);
    fclose(f);
}

extern "C" {

void amigachips_model_note(const char *name)
{
    unsigned i;

    for (i = 0; i < ac_nmodels; i++) {
        if (!strcmp(ac_models[i], name)) {
            return;
        }
    }
    if (ac_nmodels < AC_MODELS_MAX) {
        ac_models[ac_nmodels++] = name;
    }
    ac_note_out(name);
}

unsigned amigachips_model_list(const char **out, unsigned max)
{
    unsigned i;

    for (i = 0; out && i < max && i < ac_nmodels; i++) {
        out[i] = ac_models[i];
    }
    return ac_nmodels;
}

}
