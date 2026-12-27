/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#ifndef ENGINE_H
#define ENGINE_H

#include <stddef.h>

/*
 * Interface of the engines, one per bus type. The bus calls them in Event Mode, at the current time:
 * - receive() for each operation received in the Rx_Data of a Bus Terminal;
 * - timer() when a timer the engine set with bus_timer() is due.
 * They answer with bus_deliver() (operations to write in the Tx_Data of a Bus Terminal at a given time) and
 * bus_timer().
 */

struct bus_s;

typedef enum {
    ENGINE_OK,
    ENGINE_FORMAT_ERROR,        /* unknown or malformed operation: the bus answers with a Format Error */
    ENGINE_ERROR                /* the simulation cannot go on */
} engine_status_t;

typedef struct engine_s {
    const char          *name;  /* bus type, as written in the configuration */
    engine_status_t     (*create)(struct bus_s *bus, void **state);
    void                (*destroy)(void *state);
    engine_status_t     (*receive)(struct bus_s *bus, void *state, size_t node, const unsigned char *operation,
                                   size_t size);
    engine_status_t     (*timer)(struct bus_s *bus, void *state, size_t node, long long id);
} engine_t;

extern const engine_t *engine_find(const char *name);

extern const engine_t engine_ideal;
extern const engine_t engine_can;
extern const engine_t engine_lin;
extern const engine_t engine_ethernet;
extern const engine_t engine_flexray;

#endif
