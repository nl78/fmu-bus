/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#include <string.h>

#include "engine.h"

static const engine_t *const engines[] = {
    &engine_ideal,
    &engine_can,
    &engine_lin,
    &engine_ethernet,
    &engine_flexray,
};


const engine_t *engine_find(const char *name) {
    for (size_t i = 0; i < sizeof(engines) / sizeof(engines[0]); i += 1) {
        if (strcmp(engines[i]->name, name) == 0)
            return engines[i];
    }
    return NULL;
}
