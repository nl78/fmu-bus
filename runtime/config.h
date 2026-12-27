/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#ifndef CONFIG_H
#define CONFIG_H

#include <stddef.h>
#include <stdio.h>

#include "fmi3Functions.h"
#include "logger.h"

/*
 * Configuration of the runtime, written by the generator in resources/fmu_bus.txt.
 */

#define CONFIG_FILENAME     "fmu_bus.txt"
#define CONFIG_VERSION      1
#define CONFIG_NO_VR        ((fmi3ValueReference)-1)

typedef struct {
    char                *name;
    char                *value;
} config_parameter_t;

typedef struct {
    fmi3ValueReference  vr;
    fmi3Boolean         value;
} config_constant_t;

typedef struct {
    char                *name;                  /* name of the Bus Terminal */
    fmi3ValueReference  vr_rx_data;
    fmi3ValueReference  vr_rx_clock;
    fmi3ValueReference  vr_tx_data;
    fmi3ValueReference  vr_tx_clock;
    fmi3ValueReference  vr_bus_notifications;   /* Boolean output of its Configuration Terminal, or CONFIG_NO_VR */
    size_t              max_size_rx;            /* maxSize of Rx_Data */
    size_t              max_size_tx;            /* maxSize of Tx_Data */
} config_node_t;

typedef struct {
    char                *token;                 /* instantiationToken */
    char                *bus_type;              /* name of the engine */
    fmi3ValueReference  vr_error;               /* Int32 input of the error injection, or CONFIG_NO_VR */
    fmi3ValueReference  vr_time;                /* Float64 independent variable, or CONFIG_NO_VR */
    int                 bus_notifications;      /* Confirm, Bus Error, Arbitration Lost... are sent */
    size_t              nb_parameters;
    config_parameter_t  *parameters;            /* parameters of the engine */
    size_t              nb_constants;
    config_constant_t   *constants;             /* Boolean constant outputs, besides BusNotifications */
    size_t              nb_nodes;
    config_node_t       *nodes;
} config_t;

extern FILE *config_fopen(const char *path, const char *mode);
extern int config_read(config_t *config, const logger_t *logger, const char *path);
extern int config_read_file(config_t *config, const logger_t *logger, const char *dirname);
extern void config_free(config_t *config);
extern const char *config_parameter(const config_t *config, const char *name);
extern int config_parse_double(const char *text, double *value);

#endif
