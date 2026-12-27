/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#include <stdarg.h>
#include <stdio.h>

#include "logger.h"

/*
 * Errors and warnings are always sent; the events only once fmi3SetDebugLogging() enabled them.
 */

void logger_log(const logger_t *logger, fmi3Status status, const char *category, const char *message, ...) {
    char buffer[1024];
    va_list ap;

    if (!logger || !logger->callback)
        return;

    va_start(ap, message);
    vsnprintf(buffer, sizeof(buffer), message, ap);
    va_end(ap);

    logger->callback(logger->environment, status, category, buffer);
}
