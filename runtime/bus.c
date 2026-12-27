/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fmi3LsBus.h"

#include "bus.h"

/*
 * Life of the Bus Simulation in Event Mode:
 * - the importer activates Rx_Clock and sets Rx_Data: the operations are handed to the engine;
 * - the engine schedules deliveries (operations for the Tx_Data of a Bus Terminal at a given time) and timers;
 * - fmi3GetIntervalDecimal() announces the earliest delivery or timer of each Bus Terminal on its countdown Tx_Clock;
 * - when the importer activates Tx_Clock, Tx_Data holds the operations due at that time (possibly none).
 * The work is done lazily, before any output is read, so that the outputs always reflect the inputs already set.
 */


/*----------------------------------------------------------------------------
                          L O O K U P   O F   V R
----------------------------------------------------------------------------*/

typedef enum {
    VR_RX_DATA,
    VR_RX_CLOCK,
    VR_TX_DATA,
    VR_TX_CLOCK,
    VR_BUS_NOTIFICATIONS,
    VR_ERROR,
    VR_UNKNOWN
} vr_kind_t;


static vr_kind_t bus_lookup(const bus_t *bus, fmi3ValueReference vr, size_t *node) {
    if (bus->config.vr_error != CONFIG_NO_VR && vr == bus->config.vr_error)
        return VR_ERROR;
    for (size_t i = 0; i < bus->config.nb_nodes; i += 1) {
        const config_node_t *config = &bus->config.nodes[i];

        *node = i;
        if (vr == config->vr_rx_data)
            return VR_RX_DATA;
        if (vr == config->vr_rx_clock)
            return VR_RX_CLOCK;
        if (vr == config->vr_tx_data)
            return VR_TX_DATA;
        if (vr == config->vr_tx_clock)
            return VR_TX_CLOCK;
        if (config->vr_bus_notifications != CONFIG_NO_VR && vr == config->vr_bus_notifications)
            return VR_BUS_NOTIFICATIONS;
    }
    return VR_UNKNOWN;
}


/*----------------------------------------------------------------------------
                      E N G I N E   S E R V I C E S
----------------------------------------------------------------------------*/

int bus_deliver(bus_t *bus, size_t node, double time, const void *operation, size_t size) {
    const logger_t *logger = &bus->logger;

    if (time < bus->time - scheduler_tolerance(bus->time)) {
        LOGGER_ERROR("Delivery to '%s' at %.9g s, in the past of %.9g s.", bus_node_name(bus, node), time, bus->time);
        return -1;
    }
    if (delivery_queue_push(&bus->nodes[node].deliveries, time, bus->seq++, operation, size)) {
        LOGGER_ERROR("Cannot allocate memory for a delivery.");
        return -1;
    }
    LOGGER_EVENT("t=%.9g s: delivery of %zu bytes to '%s' at %.9g s.", bus->time, size, bus_node_name(bus, node),
                 time);
    return 0;
}


int bus_timer(bus_t *bus, size_t node, double time, long long id) {
    const logger_t *logger = &bus->logger;

    if (time < bus->time - scheduler_tolerance(bus->time)) {
        LOGGER_ERROR("Timer at %.9g s, in the past of %.9g s.", time, bus->time);
        return -1;
    }
    if (timer_queue_push(&bus->timers, time, bus->seq++, node, id)) {
        LOGGER_ERROR("Cannot allocate memory for a timer.");
        return -1;
    }
    return 0;
}


void bus_cancel_timer(bus_t *bus, long long id) {
    timer_queue_remove(&bus->timers, id);
}


int bus_parameter_double(const bus_t *bus, const char *name, double default_value, double *value) {
    const logger_t *logger = &bus->logger;
    const char *text = config_parameter(&bus->config, name);

    *value = default_value;
    if (text && config_parse_double(text, value)) {
        LOGGER_ERROR("The parameter %s has an invalid value '%s'.", name, text);
        return -1;
    }
    return 0;
}


/* A Network FMU breaks a rule of the bus. STRICT (default): error, the simulation stops; else a warning, and the
   operation is answered with a Format Error. */
engine_status_t bus_rule_broken(const bus_t *bus, const char *format, ...) {
    const logger_t *logger = &bus->logger;
    char message[1024];
    va_list ap;

    va_start(ap, format);
    vsnprintf(message, sizeof(message), format, ap);
    va_end(ap);
    if (bus->strict) {
        LOGGER_ERROR("%s", message);
        return ENGINE_ERROR;
    }
    LOGGER_WARNING("%s STRICT is false: the operation is answered with a Format Error.", message);
    return ENGINE_FORMAT_ERROR;
}


/*----------------------------------------------------------------------------
                          P R O C E S S I N G
----------------------------------------------------------------------------*/

/* Answer to a corrupt operation: a Format Error that holds its bytes, delivered to its sender at once. */
static int bus_format_error(bus_t *bus, size_t node, const unsigned char *data, size_t size) {
    const logger_t *logger = &bus->logger;
    fmi3LsBusOperationFormatError header;
    unsigned char *operation;
    int status;

    if (size > 0xFFFF)                  /* dataLength is a UInt16 */
        size = 0xFFFF;
    LOGGER_WARNING("t=%.9g s: corrupt operation of %zu bytes received from '%s'.", bus->time, size,
                   bus_node_name(bus, node));

    operation = malloc(sizeof(header) + size);
    if (!operation) {
        LOGGER_ERROR("Cannot allocate memory for a Format Error.");
        return -1;
    }
    header.header.opCode = FMI3_LS_BUS_OP_FORMAT_ERROR;
    header.header.length = (fmi3LsBusOperationLength)(sizeof(header) + size);
    header.dataLength = (fmi3LsBusDataLength)size;
    memcpy(operation, &header, sizeof(header));
    if (size)
        memcpy(operation + sizeof(header), data, size);

    status = bus_deliver(bus, node, bus->time, operation, sizeof(header) + size);
    free(operation);
    return status;
}


/* Hand the operations of an Rx_Data to the engine, one by one. */
static int bus_receive(bus_t *bus, size_t node) {
    const logger_t *logger = &bus->logger;
    node_t *n = &bus->nodes[node];
    size_t offset = 0;

    n->rx_set = false;
    while (offset < n->rx_size) {
        const size_t remaining = n->rx_size - offset;
        fmi3LsBusOperationHeader header;
        engine_status_t status;

        if (remaining < sizeof(header))
            return bus_format_error(bus, node, n->rx + offset, remaining);
        memcpy(&header, n->rx + offset, sizeof(header));
        if (header.length < sizeof(header) || header.length > remaining)
            return bus_format_error(bus, node, n->rx + offset, remaining);

        LOGGER_EVENT("t=%.9g s: operation 0x%04X (%u bytes) received from '%s'.", bus->time, (unsigned)header.opCode,
                     (unsigned)header.length, bus_node_name(bus, node));
        status = bus->engine->receive(bus, bus->engine_state, node, n->rx + offset, header.length);
        if (status == ENGINE_ERROR)
            return -1;
        if (status == ENGINE_FORMAT_ERROR && bus_format_error(bus, node, n->rx + offset, header.length))
            return -1;
        offset += header.length;
    }
    return 0;
}


/* Everything that happened up to now: the timers due, then the operations received. */
static fmi3Status bus_process(bus_t *bus) {
    const logger_t *logger = &bus->logger;
    sched_timer_t timer;

    while (timer_queue_pop_due(&bus->timers, bus->time, &timer)) {
        if (timer.time < bus->time - scheduler_tolerance(bus->time))
            LOGGER_WARNING("t=%.9g s: timer of %.9g s handled late.", bus->time, timer.time);
        if (bus->engine->timer(bus, bus->engine_state, timer.node, timer.id) == ENGINE_ERROR)
            return fmi3Error;
    }

    for (size_t i = 0; i < bus->config.nb_nodes; i += 1) {
        if (bus->nodes[i].rx_clock && bus->nodes[i].rx_set && bus_receive(bus, i))
            return fmi3Error;
    }

    return fmi3OK;
}


/* Tx_Data of an active Tx_Clock: the operations due now. */
static fmi3Status bus_build_tx(bus_t *bus, size_t node) {
    const logger_t *logger = &bus->logger;
    node_t *n = &bus->nodes[node];

    if (n->tx_built)
        return fmi3OK;
    if (bus_process(bus) != fmi3OK)
        return fmi3Error;

    if (delivery_queue_pop_due(&n->deliveries, bus->time, n->tx, n->config->max_size_tx, &n->tx_size)) {
        LOGGER_ERROR("t=%.9g s: the operations to deliver to '%s' need %zu bytes, more than the maxSize %zu of its "
                     "Tx_Data.", bus->time, bus_node_name(bus, node), n->tx_size, n->config->max_size_tx);
        n->tx_size = 0;
        return fmi3Error;
    }
    n->tx_built = true;
    return fmi3OK;
}


static bool bus_node_next_time(const bus_t *bus, size_t node, double *time) {
    double delivery, timer;
    const bool has_delivery = delivery_queue_next_time(&bus->nodes[node].deliveries, &delivery);
    const bool has_timer = timer_queue_next_time(&bus->timers, node, &timer);

    if (has_delivery && has_timer)
        *time = (delivery < timer) ? delivery : timer;
    else if (has_delivery)
        *time = delivery;
    else if (has_timer)
        *time = timer;
    return has_delivery || has_timer;
}


/*----------------------------------------------------------------------------
                          L I F E   C Y C L E
----------------------------------------------------------------------------*/

static const char *const mode_names[] = {
    "Instantiated", "Initialization Mode", "Event Mode", "Step Mode", "Terminated"
};


/* modes: mask of (1 << bus_mode_t). A function not allowed in the current state answers fmi3Error, which moves the
   FMU to Terminated (FMI-3 §2.3.1). */
bool bus_mode_allowed(bus_t *bus, const char *function, unsigned modes) {
    const logger_t *logger = &bus->logger;

    if (modes & (1u << bus->mode))
        return true;
    LOGGER_ERROR("%s is not allowed in %s.", function, mode_names[bus->mode]);
    bus->mode = BUS_MODE_TERMINATED;
    return false;
}


static char *string_copy(const char *text) {
    const size_t size = strlen(text) + 1;
    char *copy = malloc(size);

    if (copy)
        memcpy(copy, text, size);
    return copy;
}


static void bus_clear(bus_t *bus) {
    for (size_t i = 0; i < bus->config.nb_nodes; i += 1) {
        node_t *n = &bus->nodes[i];

        delivery_queue_clear(&n->deliveries);
        n->rx_size = 0;
        n->rx_clock = false;
        n->rx_set = false;
        n->tx_size = 0;
        n->tx_clock = false;
        n->tx_built = false;
        n->announced = false;
    }
    timer_queue_clear(&bus->timers);
    bus->time = 0.0;
    bus->seq = 0;
    bus->error_input = 0;
    bus->mode = BUS_MODE_INSTANTIATED;
}


bus_t *bus_new(const char *instance_name, const char *token, const char *resource_path,
               fmi3InstanceEnvironment environment, fmi3LogMessageCallback log_message, bool debug) {
    bus_t *bus = calloc(1, sizeof(*bus));
    const logger_t *logger;

    if (!bus)
        return NULL;
    bus->instance_name = string_copy(instance_name ? instance_name : "");
    bus->logger.environment = environment;
    bus->logger.callback = log_message;
    bus->logger.instance_name = bus->instance_name;
    bus->logger.debug = debug;
    logger = &bus->logger;
    if (!bus->instance_name) {
        free(bus);
        return NULL;
    }

    if (!resource_path) {
        LOGGER_ERROR("The resources of the FMU are needed: resourcePath is NULL.");
        goto error;
    }
    if (config_read_file(&bus->config, logger, resource_path))
        goto error;
    if (!token || strcmp(token, bus->config.token) != 0) {
        LOGGER_ERROR("The instantiationToken '%s' does not match the one of the FMU '%s'.", token ? token : "",
                     bus->config.token);
        goto error;
    }
    {
        double strict;

        if (bus_parameter_double(bus, "STRICT", 1.0, &strict))
            goto error;
        bus->strict = (strict != 0.0);
    }
    bus->engine = engine_find(bus->config.bus_type);
    if (!bus->engine) {
        LOGGER_ERROR("The bus type '%s' is not supported.", bus->config.bus_type);
        goto error;
    }

    bus->nodes = calloc(bus->config.nb_nodes, sizeof(*bus->nodes));
    if (!bus->nodes)
        goto error_memory;
    for (size_t i = 0; i < bus->config.nb_nodes; i += 1) {
        node_t *n = &bus->nodes[i];

        n->config = &bus->config.nodes[i];
        n->rx = malloc(n->config->max_size_rx ? n->config->max_size_rx : 1);
        n->tx = malloc(n->config->max_size_tx ? n->config->max_size_tx : 1);
        if (!n->rx || !n->tx)
            goto error_memory;
    }

    bus_clear(bus);     /* before the engine, which may schedule deliveries at its start */
    if (bus->engine->create(bus, &bus->engine_state) != ENGINE_OK)
        goto error;
    return bus;

error_memory:
    LOGGER_ERROR("Cannot allocate memory.");
error:
    bus_free(bus);
    return NULL;
}


void bus_free(bus_t *bus) {
    if (!bus)
        return;
    if (bus->engine && bus->engine_state)
        bus->engine->destroy(bus->engine_state);
    for (size_t i = 0; bus->nodes && i < bus->config.nb_nodes; i += 1) {
        delivery_queue_clear(&bus->nodes[i].deliveries);
        free(bus->nodes[i].rx);
        free(bus->nodes[i].tx);
    }
    free(bus->nodes);
    timer_queue_clear(&bus->timers);
    config_free(&bus->config);
    free(bus->instance_name);
    free(bus);
}


/* If the engine cannot be created again, the instance is unusable: every function but fmi3Reset, fmi3Terminate and
   fmi3FreeInstance answers fmi3Error. */
fmi3Status bus_reset(bus_t *bus) {
    if (bus->engine_state)
        bus->engine->destroy(bus->engine_state);
    bus->engine_state = NULL;
    bus_clear(bus);
    if (bus->engine->create(bus, &bus->engine_state) != ENGINE_OK) {
        if (bus->engine_state)
            bus->engine->destroy(bus->engine_state);
        bus->engine_state = NULL;
        bus->unusable = true;
        return fmi3Error;
    }
    bus->unusable = false;
    return fmi3OK;
}


fmi3Status bus_enter_initialization(bus_t *bus, double start_time) {
    bus->time = start_time;
    bus->mode = BUS_MODE_INITIALIZATION;
    return fmi3OK;
}


/* With eventModeUsed, an FMU leaves the Initialization Mode for the Event Mode (FMI-3 §4.2). */
fmi3Status bus_exit_initialization(bus_t *bus) {
    bus->mode = BUS_MODE_EVENT;
    return fmi3OK;
}


fmi3Status bus_enter_event_mode(bus_t *bus) {
    bus->mode = BUS_MODE_EVENT;
    return fmi3OK;
}


fmi3Status bus_enter_step_mode(bus_t *bus) {
    bus->mode = BUS_MODE_STEP;
    return fmi3OK;
}


fmi3Status bus_do_step(bus_t *bus, double current_communication_point, double step_size,
                       fmi3Boolean *event_handling_needed, double *last_successful_time) {
    const logger_t *logger = &bus->logger;
    const double end = current_communication_point + step_size;

    if (!(step_size > 0.0)) {
        LOGGER_ERROR("fmi3DoStep: the communication step size %.9g s must be positive.", step_size);
        return fmi3Error;
    }
    for (size_t i = 0; i < bus->config.nb_nodes; i += 1) {
        const node_t *n = &bus->nodes[i];

        if (n->announced && end > n->announced_time + scheduler_tolerance(end))
            LOGGER_WARNING("t=%.9g s: the step ends at %.9g s, after the tick of the Tx_Clock of '%s' at %.9g s.",
                           current_communication_point, end, bus_node_name(bus, i), n->announced_time);
    }

    bus->time = end;
    *event_handling_needed = fmi3False;
    *last_successful_time = end;
    return fmi3OK;
}


/* End of a super-dense time instant: the clocks are deactivated by the FMU (FMI-3 §2.3.5). */
fmi3Status bus_update_discrete_states(bus_t *bus) {
    if (bus_process(bus) != fmi3OK)
        return fmi3Error;

    for (size_t i = 0; i < bus->config.nb_nodes; i += 1) {
        node_t *n = &bus->nodes[i];

        n->rx_clock = false;
        n->rx_set = false;
        n->tx_clock = false;
        n->tx_built = false;
        n->tx_size = 0;
    }
    return fmi3OK;
}


fmi3Status bus_terminate(bus_t *bus) {
    bus->mode = BUS_MODE_TERMINATED;
    return fmi3OK;
}


/*----------------------------------------------------------------------------
                          V A R I A B L E S
----------------------------------------------------------------------------*/

fmi3Status bus_set_clock(bus_t *bus, fmi3ValueReference vr, fmi3Clock value) {
    const logger_t *logger = &bus->logger;
    size_t node;

    switch (bus_lookup(bus, vr, &node)) {
    case VR_RX_CLOCK:
        bus->nodes[node].rx_clock = value;
        return fmi3OK;

    case VR_TX_CLOCK:
        if (value) {
            node_t *n = &bus->nodes[node];

            if (!n->announced || !scheduler_is_due(n->announced_time, bus->time))
                LOGGER_WARNING("t=%.9g s: the Tx_Clock of '%s' ticks, but no tick was announced at that time.",
                               bus->time, bus_node_name(bus, node));
            n->tx_clock = true;
            n->announced = false;
        } else
            bus->nodes[node].tx_clock = false;
        return fmi3OK;

    default:
        LOGGER_ERROR("fmi3SetClock: %u is not the value reference of an input clock.", (unsigned)vr);
        return fmi3Error;
    }
}


/* Interval of a countdown Tx_Clock (FMI-3 §2.2.8): fmi3IntervalChanged when the earliest delivery or timer of the
   Bus Terminal differs from the tick announced to the importer, fmi3IntervalUnchanged when it was announced, and
   fmi3IntervalNotYetKnown when there is nothing to announce. An announced tick cannot be withdrawn: it may tick with
   an empty Tx_Data. */
fmi3Status bus_get_interval(bus_t *bus, fmi3ValueReference vr, double *interval, fmi3IntervalQualifier *qualifier) {
    const logger_t *logger = &bus->logger;
    size_t node;
    node_t *n;
    double next;

    if (bus_lookup(bus, vr, &node) != VR_TX_CLOCK) {
        LOGGER_ERROR("fmi3GetIntervalDecimal: %u is not the value reference of a countdown clock.", (unsigned)vr);
        return fmi3Error;
    }
    if (bus->mode == BUS_MODE_EVENT && bus_process(bus) != fmi3OK)
        return fmi3Error;

    n = &bus->nodes[node];
    if (bus_node_next_time(bus, node, &next) &&
        (!n->announced || next < n->announced_time - scheduler_tolerance(next))) {
        if (n->tx_clock && scheduler_is_due(next, bus->time) && n->tx_built)
            LOGGER_WARNING("t=%.9g s: new operations for '%s' after its Tx_Data was read in this time instant.",
                           bus->time, bus_node_name(bus, node));
        n->announced = true;
        n->announced_time = (next < bus->time) ? bus->time : next;
        n->announced_interval = n->announced_time - bus->time;
        *interval = n->announced_interval;
        *qualifier = fmi3IntervalChanged;
    } else if (n->announced) {
        *interval = n->announced_interval;
        *qualifier = fmi3IntervalUnchanged;
    } else {
        *interval = 0.0;
        *qualifier = fmi3IntervalNotYetKnown;
    }
    return fmi3OK;
}


fmi3Status bus_set_binary(bus_t *bus, fmi3ValueReference vr, const fmi3Byte *value, size_t size) {
    const logger_t *logger = &bus->logger;
    size_t node;
    node_t *n;

    if (bus_lookup(bus, vr, &node) != VR_RX_DATA) {
        LOGGER_ERROR("fmi3SetBinary: %u is not the value reference of an Rx_Data.", (unsigned)vr);
        return fmi3Error;
    }
    n = &bus->nodes[node];
    if (bus->mode == BUS_MODE_EVENT && !n->rx_clock) {
        LOGGER_ERROR("t=%.9g s: the Rx_Data of '%s' is set while its Rx_Clock is not active (FMI-3 §2.2.8.3).",
                     bus->time, bus_node_name(bus, node));
        return fmi3Error;
    }
    if (size > n->config->max_size_rx) {
        LOGGER_ERROR("t=%.9g s: %zu bytes set to the Rx_Data of '%s', more than its maxSize %zu.", bus->time, size,
                     bus_node_name(bus, node), n->config->max_size_rx);
        return fmi3Error;
    }
    if (size)
        memcpy(n->rx, value, size);
    n->rx_size = size;
    n->rx_set = true;
    return fmi3OK;
}


/* A clocked variable is read in Initialization Mode, or in Event Mode while its clock is active (FMI-3 §2.2.8.3). */
static bool clocked_access(const bus_t *bus, size_t node, fmi3ValueReference vr, const char *function) {
    const logger_t *logger = &bus->logger;
    const node_t *n = &bus->nodes[node];
    const bool rx = (vr == n->config->vr_rx_data);

    if (bus->mode == BUS_MODE_INITIALIZATION || (bus->mode == BUS_MODE_EVENT && (rx ? n->rx_clock : n->tx_clock)))
        return true;
    LOGGER_ERROR("t=%.9g s: %s: the %s of '%s' is read while its %s is not active (FMI-3 §2.2.8.3).", bus->time,
                 function, rx ? "Rx_Data" : "Tx_Data", bus_node_name(bus, node), rx ? "Rx_Clock" : "Tx_Clock");
    return false;
}


fmi3Status bus_get_binary(bus_t *bus, fmi3ValueReference vr, const fmi3Byte **value, size_t *size) {
    const logger_t *logger = &bus->logger;
    size_t node;

    switch (bus_lookup(bus, vr, &node)) {
    case VR_RX_DATA:
    case VR_TX_DATA:
        if (!clocked_access(bus, node, vr, "fmi3GetBinary"))
            return fmi3Error;
        break;
    default:
        break;
    }

    switch (bus_lookup(bus, vr, &node)) {
    case VR_RX_DATA:
        *value = bus->nodes[node].rx;
        *size = bus->nodes[node].rx_size;
        return fmi3OK;

    case VR_TX_DATA: {
        node_t *n = &bus->nodes[node];

        if (n->tx_clock && bus_build_tx(bus, node) != fmi3OK)
            return fmi3Error;
        *value = n->tx;
        *size = n->tx_clock ? n->tx_size : 0;
        return fmi3OK;
    }

    default:
        LOGGER_ERROR("fmi3GetBinary: %u is not the value reference of a binary variable.", (unsigned)vr);
        return fmi3Error;
    }
}


fmi3Status bus_set_int32(bus_t *bus, fmi3ValueReference vr, fmi3Int32 value) {
    const logger_t *logger = &bus->logger;
    size_t node;

    if (bus_lookup(bus, vr, &node) != VR_ERROR) {
        LOGGER_ERROR("fmi3SetInt32: %u is not the value reference of an Int32 input.", (unsigned)vr);
        return fmi3Error;
    }
    bus->error_input = value;
    return fmi3OK;
}


fmi3Status bus_get_int32(bus_t *bus, fmi3ValueReference vr, fmi3Int32 *value) {
    const logger_t *logger = &bus->logger;
    size_t node;

    if (bus_lookup(bus, vr, &node) != VR_ERROR) {
        LOGGER_ERROR("fmi3GetInt32: %u is not the value reference of an Int32 variable.", (unsigned)vr);
        return fmi3Error;
    }
    *value = bus->error_input;
    return fmi3OK;
}


fmi3Status bus_get_boolean(bus_t *bus, fmi3ValueReference vr, fmi3Boolean *value) {
    const logger_t *logger = &bus->logger;
    size_t node;

    for (size_t i = 0; i < bus->config.nb_constants; i += 1) {
        if (bus->config.constants[i].vr == vr) {
            *value = bus->config.constants[i].value;
            return fmi3OK;
        }
    }
    if (bus_lookup(bus, vr, &node) != VR_BUS_NOTIFICATIONS) {
        LOGGER_ERROR("fmi3GetBoolean: %u is not the value reference of a Boolean variable.", (unsigned)vr);
        return fmi3Error;
    }
    *value = bus->config.bus_notifications ? fmi3True : fmi3False;
    return fmi3OK;
}


/* The independent variable: the current time. */
fmi3Status bus_get_float64(bus_t *bus, fmi3ValueReference vr, fmi3Float64 *value) {
    const logger_t *logger = &bus->logger;

    if (bus->config.vr_time == CONFIG_NO_VR || vr != bus->config.vr_time) {
        LOGGER_ERROR("fmi3GetFloat64: %u is not the value reference of a Float64 variable.", (unsigned)vr);
        return fmi3Error;
    }
    *value = bus->time;
    return fmi3OK;
}
