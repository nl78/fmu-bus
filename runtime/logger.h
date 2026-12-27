/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#ifndef LOGGER_H
#define LOGGER_H

#include <stdbool.h>

#include "fmi3Functions.h"

#ifdef _WIN32
#   define __attribute__(x)
#endif

/*
 * Messages of an instance, sent to the logMessage callback of the importer.
 */

typedef struct logger_s {
    fmi3InstanceEnvironment     environment;
    fmi3LogMessageCallback      callback;
    const char                  *instance_name;
    bool                        debug;          /* fmi3SetDebugLogging(): the category "logEvents" is enabled */
} logger_t;

#define LOG_CATEGORY_ERROR      "logStatusError"
#define LOG_CATEGORY_WARNING    "logStatusWarning"
#define LOG_CATEGORY_EVENTS     "logEvents"

extern void logger_log(const logger_t *logger, fmi3Status status, const char *category, const char *message, ...)
    __attribute__((__format__(__printf__, 4, 5)));

#define LOGGER_ERROR(...)   logger_log(logger, fmi3Error, LOG_CATEGORY_ERROR, __VA_ARGS__)
#define LOGGER_WARNING(...) logger_log(logger, fmi3Warning, LOG_CATEGORY_WARNING, __VA_ARGS__)
#define LOGGER_EVENT(...)   do { if (logger->debug) logger_log(logger, fmi3OK, LOG_CATEGORY_EVENTS, __VA_ARGS__); } while (0)

#endif
