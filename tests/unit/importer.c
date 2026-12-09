#include <math.h>
#include <stdio.h>
#include <string.h>

#include "fmi3LsBus.h"

#include "importer.h"

static void log_message(fmi3InstanceEnvironment environment, fmi3Status status, fmi3String category,
                        fmi3String message) {
    importer_t *importer = environment;

    (void)category;
    if (status == fmi3Error)
        importer->errors += 1;
    if (status == fmi3Warning)
        importer->warnings += 1;
    snprintf(importer->last, sizeof(importer->last), "%s", message);
}


static fmi3Status update(importer_t *importer) {
    fmi3Boolean need_update, terminate, nominals, values, next_defined;
    fmi3Float64 next;

    return fmi3UpdateDiscreteStates(importer->instance, &need_update, &terminate, &nominals, &values, &next_defined,
                                    &next);
}


int importer_start(importer_t *importer, const char *resources, const char *token, size_t nb_nodes) {
    memset(importer, 0, sizeof(*importer));
    importer->nb_nodes = nb_nodes;
    importer->instance = fmi3InstantiateCoSimulation("bus", token, resources, fmi3False, fmi3False, fmi3True,
                                                     fmi3False, NULL, 0, importer, log_message, NULL);
    if (!importer->instance)
        return 1;
    if (fmi3EnterInitializationMode(importer->instance, fmi3False, 0.0, 0.0, fmi3False, 0.0) != fmi3OK ||
        fmi3ExitInitializationMode(importer->instance) != fmi3OK || update(importer) != fmi3OK)
        return 1;
    return 0;       /* in Event Mode at time 0 */
}


int importer_reset(importer_t *importer) {
    if (fmi3Reset(importer->instance) != fmi3OK)
        return 1;
    importer->time = 0.0;
    memset(importer->announced, 0, sizeof(importer->announced));
    if (fmi3EnterInitializationMode(importer->instance, fmi3False, 0.0, 0.0, fmi3False, 0.0) != fmi3OK ||
        fmi3ExitInitializationMode(importer->instance) != fmi3OK || update(importer) != fmi3OK)
        return 1;
    return 0;
}


void importer_stop(importer_t *importer) {
    fmi3FreeInstance(importer->instance);
    importer->instance = NULL;
}


fmi3Status importer_stage(importer_t *importer, size_t node, const void *data, size_t size) {
    const fmi3ValueReference vr_clock = (fmi3ValueReference)(4 * node + 1);
    const fmi3ValueReference vr_data = (fmi3ValueReference)(4 * node);
    const fmi3Clock active = fmi3ClockActive;
    const fmi3Binary value = data;

    if (fmi3SetClock(importer->instance, &vr_clock, 1, &active) != fmi3OK)
        return fmi3Error;
    return fmi3SetBinary(importer->instance, &vr_data, 1, &size, &value, 1);
}


fmi3Status importer_send(importer_t *importer, size_t node, const void *data, size_t size) {
    const fmi3ValueReference vr_clock = (fmi3ValueReference)(4 * node + 1);
    const fmi3ValueReference vr_data = (fmi3ValueReference)(4 * node);
    const fmi3Clock active = fmi3ClockActive;
    const fmi3Binary value = data;

    if (fmi3SetClock(importer->instance, &vr_clock, 1, &active) != fmi3OK ||
        fmi3SetBinary(importer->instance, &vr_data, 1, &size, &value, 1) != fmi3OK)
        return fmi3Error;
    return update(importer);
}


fmi3Status importer_set_error(importer_t *importer, int value) {
    const fmi3ValueReference vr = IMPORTER_VR_ERROR;
    const fmi3Int32 v = value;

    return fmi3SetInt32(importer->instance, &vr, 1, &v, 1);
}


static fmi3Status read_intervals(importer_t *importer) {
    for (size_t i = 0; i < importer->nb_nodes; i += 1) {
        const fmi3ValueReference vr = (fmi3ValueReference)(4 * i + 3);
        fmi3Float64 interval;
        fmi3IntervalQualifier qualifier;

        if (fmi3GetIntervalDecimal(importer->instance, &vr, 1, &interval, &qualifier) != fmi3OK)
            return fmi3Error;
        if (qualifier == fmi3IntervalChanged) {
            importer->announced[i] = true;
            importer->tick[i] = importer->time + interval;
        }
    }
    return fmi3OK;
}


/* Tick, one per super-dense time instant, the clocks due now, until none is. */
static fmi3Status handle_instant(importer_t *importer) {
    for (;;) {
        bool ticked = false;

        if (read_intervals(importer) != fmi3OK)
            return fmi3Error;
        for (size_t i = 0; i < importer->nb_nodes; i += 1) {
            const fmi3ValueReference vr_clock = (fmi3ValueReference)(4 * i + 3);
            const fmi3ValueReference vr_data = (fmi3ValueReference)(4 * i + 2);
            const fmi3Clock active = fmi3ClockActive;
            fmi3Binary data;
            size_t size;

            if (!importer->announced[i] || importer->tick[i] > importer->time + 1e-12)
                continue;
            importer->announced[i] = false;
            if (fmi3SetClock(importer->instance, &vr_clock, 1, &active) != fmi3OK ||
                fmi3GetBinary(importer->instance, &vr_data, 1, &size, &data, 1) != fmi3OK)
                return fmi3Error;
            if (size > 0 && importer->nb_ticks[i] < IMPORTER_MAX_TICKS && size <= sizeof(importer->ticks[i][0].data)) {
                importer_tick_t *tick = &importer->ticks[i][importer->nb_ticks[i]++];
                tick->time = importer->time;
                tick->size = size;
                memcpy(tick->data, data, size);
            }
            if (update(importer) != fmi3OK)
                return fmi3Error;
            ticked = true;
            break;
        }
        if (!ticked)
            return fmi3OK;
    }
}


static fmi3Status advance(importer_t *importer, double to) {
    fmi3Boolean event_needed, terminate, early_return;
    fmi3Float64 last;

    if (fmi3EnterStepMode(importer->instance) != fmi3OK ||
        fmi3DoStep(importer->instance, importer->time, to - importer->time, fmi3True, &event_needed, &terminate,
                   &early_return, &last) != fmi3OK ||
        fmi3EnterEventMode(importer->instance) != fmi3OK)
        return fmi3Error;
    importer->time = to;
    return fmi3OK;
}


fmi3Status importer_run(importer_t *importer, double until) {
    for (;;) {
        double next = until;

        if (handle_instant(importer) != fmi3OK)
            return fmi3Error;
        for (size_t i = 0; i < importer->nb_nodes; i += 1) {
            if (importer->announced[i] && importer->tick[i] < next)
                next = importer->tick[i];
        }
        if (next <= importer->time) {
            if (importer->time >= until)
                return fmi3OK;
            next = until;
        }
        if (advance(importer, next) != fmi3OK)
            return fmi3Error;
        if (next >= until)
            return handle_instant(importer);
    }
}


const unsigned char *importer_find(const importer_t *importer, size_t node, unsigned op_code, size_t n,
                                   double *time) {
    for (size_t t = 0; t < importer->nb_ticks[node]; t += 1) {
        const importer_tick_t *tick = &importer->ticks[node][t];
        size_t offset = 0;

        while (offset + sizeof(fmi3LsBusOperationHeader) <= tick->size) {
            fmi3LsBusOperationHeader header;

            memcpy(&header, tick->data + offset, sizeof(header));
            if (header.length < sizeof(header))
                break;
            if (header.opCode == op_code && n-- == 0) {
                if (time)
                    *time = tick->time;
                return tick->data + offset;
            }
            offset += header.length;
        }
    }
    return NULL;
}


size_t importer_count(const importer_t *importer, size_t node, unsigned op_code) {
    size_t n = 0;

    while (importer_find(importer, node, op_code, n, NULL))
        n += 1;
    return n;
}
