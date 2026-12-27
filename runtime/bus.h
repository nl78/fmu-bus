/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#ifndef BUS_H
#define BUS_H

#include <stdbool.h>
#include <stddef.h>

#include "fmi3Functions.h"
#include "config.h"
#include "engine.h"
#include "logger.h"
#include "scheduler.h"

/*
 * Instance of the Bus Simulation: the Bus Terminals, their clocks and buffers, the queues of the scheduler and the
 * engine of the bus type.
 */

typedef enum {
    BUS_MODE_INSTANTIATED,
    BUS_MODE_INITIALIZATION,
    BUS_MODE_EVENT,
    BUS_MODE_STEP,
    BUS_MODE_TERMINATED
} bus_mode_t;

typedef struct {
    const config_node_t *config;

    unsigned char       *rx;            /* last Rx_Data, maxSize bytes */
    size_t              rx_size;
    bool                rx_clock;       /* Rx_Clock active in the current super-dense time instant */
    bool                rx_set;         /* Rx_Data set while its clock was active, not processed yet */

    unsigned char       *tx;            /* Tx_Data of the current tick, maxSize bytes */
    size_t              tx_size;
    bool                tx_clock;       /* Tx_Clock active in the current super-dense time instant */
    bool                tx_built;       /* tx holds the operations of the current tick */

    delivery_queue_t    deliveries;

    bool                announced;      /* the importer knows the next tick of Tx_Clock */
    double              announced_time;
    double              announced_interval;
} node_t;

typedef struct bus_s {
    logger_t            logger;
    char                *instance_name;
    config_t            config;
    node_t              *nodes;

    bus_mode_t          mode;
    bool                unusable;       /* fmi3Reset could not create the engine again */
    bool                strict;         /* parameter STRICT: a rule broken by a Network FMU stops the simulation */
    double              time;
    unsigned long long  seq;
    timer_queue_t       timers;
    fmi3Int32           error_input;

    const engine_t      *engine;
    void                *engine_state;
} bus_t;

/* FMI side */
extern bool bus_mode_allowed(bus_t *bus, const char *function, unsigned modes);
extern bus_t *bus_new(const char *instance_name, const char *token, const char *resource_path,
                      fmi3InstanceEnvironment environment, fmi3LogMessageCallback log_message, bool debug);
extern void bus_free(bus_t *bus);
extern fmi3Status bus_reset(bus_t *bus);
extern fmi3Status bus_enter_initialization(bus_t *bus, double start_time);
extern fmi3Status bus_exit_initialization(bus_t *bus);
extern fmi3Status bus_enter_event_mode(bus_t *bus);
extern fmi3Status bus_enter_step_mode(bus_t *bus);
extern fmi3Status bus_do_step(bus_t *bus, double current_communication_point, double step_size,
                              fmi3Boolean *event_handling_needed, double *last_successful_time);
extern fmi3Status bus_update_discrete_states(bus_t *bus);
extern fmi3Status bus_terminate(bus_t *bus);
extern fmi3Status bus_set_clock(bus_t *bus, fmi3ValueReference vr, fmi3Clock value);
extern fmi3Status bus_get_interval(bus_t *bus, fmi3ValueReference vr, double *interval,
                                   fmi3IntervalQualifier *qualifier);
extern fmi3Status bus_set_binary(bus_t *bus, fmi3ValueReference vr, const fmi3Byte *value, size_t size);
extern fmi3Status bus_get_binary(bus_t *bus, fmi3ValueReference vr, const fmi3Byte **value, size_t *size);
extern fmi3Status bus_set_int32(bus_t *bus, fmi3ValueReference vr, fmi3Int32 value);
extern fmi3Status bus_get_int32(bus_t *bus, fmi3ValueReference vr, fmi3Int32 *value);
extern fmi3Status bus_get_boolean(bus_t *bus, fmi3ValueReference vr, fmi3Boolean *value);
extern fmi3Status bus_get_float64(bus_t *bus, fmi3ValueReference vr, fmi3Float64 *value);

/* Engine side */
static inline double bus_time(const bus_t *bus) { return bus->time; }
static inline size_t bus_nb_nodes(const bus_t *bus) { return bus->config.nb_nodes; }
static inline const char *bus_node_name(const bus_t *bus, size_t node) { return bus->config.nodes[node].name; }
static inline const logger_t *bus_logger(const bus_t *bus) { return &bus->logger; }
static inline fmi3Int32 bus_error_input(const bus_t *bus) { return bus->error_input; }
static inline bool bus_notifications(const bus_t *bus) { return bus->config.bus_notifications; }
extern int bus_deliver(bus_t *bus, size_t node, double time, const void *operation, size_t size);
extern int bus_timer(bus_t *bus, size_t node, double time, long long id);
extern void bus_cancel_timer(bus_t *bus, long long id);
extern int bus_parameter_double(const bus_t *bus, const char *name, double default_value, double *value);
extern engine_status_t bus_rule_broken(const bus_t *bus, const char *format, ...)
    __attribute__((__format__(__printf__, 2, 3)));

#endif
