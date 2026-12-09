#ifndef IMPORTER_H
#define IMPORTER_H

#include <stdbool.h>
#include <stddef.h>

#include "fmi3Functions.h"

/*
 * Minimal importer of the tests: it drives the Bus Simulation as an FMI 3.0 importer does, ticking each countdown
 * Tx_Clock at the time it announced, in a super-dense time instant of its own, and records what each Bus Terminal
 * receives. Value references of the test configurations: Bus Terminal i has Rx_Data 4i, Rx_Clock 4i+1, Tx_Data 4i+2,
 * Tx_Clock 4i+3, BusNotifications 50+i; ErrorInjection is 100.
 */

#define IMPORTER_MAX_NODES      4
#define IMPORTER_MAX_TICKS      64
#define IMPORTER_VR_ERROR       100

typedef struct {
    double              time;
    size_t              size;
    unsigned char       data[256];
} importer_tick_t;

typedef struct {
    fmi3Instance        instance;
    int                 errors;
    int                 warnings;
    char                last[1024];

    double              time;
    size_t              nb_nodes;
    bool                announced[IMPORTER_MAX_NODES];
    double              tick[IMPORTER_MAX_NODES];
    importer_tick_t     ticks[IMPORTER_MAX_NODES][IMPORTER_MAX_TICKS];  /* non-empty Tx_Data received */
    size_t              nb_ticks[IMPORTER_MAX_NODES];
} importer_t;

extern int importer_start(importer_t *importer, const char *resources, const char *token, size_t nb_nodes);
extern void importer_stop(importer_t *importer);
/* fmi3Reset, then the initialization again: in Event Mode at time 0. */
extern int importer_reset(importer_t *importer);
extern fmi3Status importer_send(importer_t *importer, size_t node, const void *data, size_t size);
/* Like importer_send(), without ending the super-dense time instant: the next importer_send() ends it. */
extern fmi3Status importer_stage(importer_t *importer, size_t node, const void *data, size_t size);
extern fmi3Status importer_set_error(importer_t *importer, int value);
extern fmi3Status importer_run(importer_t *importer, double until);

/* The n-th operation of op_code received by node (in every tick), or NULL. */
extern const unsigned char *importer_find(const importer_t *importer, size_t node, unsigned op_code, size_t n,
                                          double *time);
extern size_t importer_count(const importer_t *importer, size_t node, unsigned op_code);

#endif
