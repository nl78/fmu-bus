/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#include <stdlib.h>
#include <string.h>

#include "fmi3LsBusLin.h"

#include "bus.h"
#include "engine.h"

/*
 * LIN bus.
 *
 * Each Bus Terminal configures its NODE_TYPE before its first Transmit, and one node at most is the LIN_COMMANDER.
 * The nominal times are used: 34 bits for a Header (break 13, break delimiter 1, sync 10, protected identifier 10),
 * 10 bits per byte of a Response (data and checksum), without inter-byte space or response space.
 * - At the end of a Header, it is delivered to every other node and confirmed to the commander; the bus then waits
 *   for the Response: if none starts within LIN_NO_RESPONSE_TIMEOUT bits, the commander gets a NO_RESPONSE_ERROR.
 * - At the end of a Response, it is delivered to every other node and confirmed to its sender.
 * - A frame part sent while another one is on the bus collides with it: neither is delivered. Two Headers (or a Header
 *   and a Response) give an IDENTIFIER_PARITY_ERROR with the ID 0 to every node, two Responses to the same Header a
 *   CHECKSUM_ERROR to the commander, at the end of the last part.
 * - ErrorInjection holds a LIN error code (1 to 9). Taken into account once, when its value changes, it applies to the
 *   next frame part of its kind (CHECKSUM_ERROR: Response; FRAME_ERROR, PHYSICAL_BUS_ERROR: any; others: Header),
 *   which is not delivered; the Bus Error goes to the nodes the table of the error codes names.
 * Without bus notifications, no Confirm or Bus Error is sent.
 */

#define TIMER_END_OF_HEADER     1
#define TIMER_END_OF_RESPONSE   2
#define TIMER_NO_RESPONSE       3

#define HEADER_BITS             34
#define BITS_PER_BYTE           10
#define NO_RESPONSE_DEFAULT     (1.4 * 9 * BITS_PER_BYTE)       /* longest Response of 8 bytes */

typedef struct {
    bool                active;
    bool                collided;
    size_t              sender;
    double              end;
    unsigned char       operation[sizeof(fmi3LsBusLinOperationTransmit) + 8];
    size_t              size;
    fmi3LsBusLinID      id;
} lin_part_t;

typedef struct {
    fmi3LsBusLinNodeType        *types;         /* 0 until configured */
    double                      rate;
    fmi3LsBusLinBaudrate        configured;     /* rate configured by the nodes, 0 if none */
    double                      no_response_bits;

    lin_part_t                  header;
    lin_part_t                  response;
    bool                        waiting;        /* a Header was delivered, its Response has not started */
    fmi3LsBusLinID              waiting_id;

    fmi3Int32                   applied_error;  /* last value of ErrorInjection taken into account */
    fmi3LsBusLinBusErrorCode    pending_error;  /* injected error waiting for its frame part */
} lin_t;


/*----------------------------------------------------------------------------
                          O P E R A T I O N S
----------------------------------------------------------------------------*/

static int deliver(bus_t *bus, size_t node, const void *operation, size_t size) {
    return bus_deliver(bus, node, bus_time(bus), operation, size);
}


static int send_confirm(bus_t *bus, size_t node, fmi3LsBusLinID id) {
    fmi3LsBusLinOperationConfirm operation;

    if (!bus_notifications(bus))
        return 0;
    operation.header.opCode = FMI3_LS_BUS_LIN_OP_CONFIRM;
    operation.header.length = sizeof(operation);
    operation.id = id;
    return deliver(bus, node, &operation, sizeof(operation));
}


/* Bus Error to the nodes the table of the error codes names. */
static int send_bus_error(bus_t *bus, lin_t *lin, fmi3LsBusLinID id, fmi3LsBusLinBusErrorCode code) {
    const logger_t *logger = bus_logger(bus);
    fmi3LsBusLinOperationBusError operation;

    LOGGER_EVENT("t=%.9g s: LIN Bus Error %u on the ID %u.", bus_time(bus), (unsigned)code, (unsigned)id);
    if (!bus_notifications(bus))
        return 0;
    operation.header.opCode = FMI3_LS_BUS_LIN_OP_BUS_ERROR;
    operation.header.length = sizeof(operation);
    operation.id = id;
    operation.errorCode = code;
    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        bool recipient;

        switch (code) {
        case FMI3_LS_BUS_LIN_BUS_ERROR_CODE_BIT_ERROR:
        case FMI3_LS_BUS_LIN_BUS_ERROR_CODE_CHECKSUM_ERROR:
        case FMI3_LS_BUS_LIN_BUS_ERROR_CODE_NO_RESPONSE_ERROR:
            recipient = (lin->types[i] == FMI3_LS_BUS_LIN_NODE_TYPE_LIN_COMMANDER);
            break;
        case FMI3_LS_BUS_LIN_BUS_ERROR_CODE_SYNCH_FIELD_ERROR:
        case FMI3_LS_BUS_LIN_BUS_ERROR_CODE_SYNCH_TOLERANCE_ERROR:
        case FMI3_LS_BUS_LIN_BUS_ERROR_CODE_HEADER_TIMEOUT_ERROR:
            recipient = (lin->types[i] == FMI3_LS_BUS_LIN_NODE_TYPE_LIN_RESPONDER);
            break;
        default:                                    /* IDENTIFIER_PARITY_ERROR, FRAME_ERROR, PHYSICAL_BUS_ERROR */
            recipient = true;
            break;
        }
        if (recipient && deliver(bus, i, &operation, sizeof(operation)))
            return -1;
    }
    return 0;
}


/*----------------------------------------------------------------------------
                          E R R O R   I N J E C T I O N
----------------------------------------------------------------------------*/

static void read_error_input(bus_t *bus, lin_t *lin) {
    const logger_t *logger = bus_logger(bus);
    const fmi3Int32 value = bus_error_input(bus);

    if (value == lin->applied_error)
        return;
    lin->applied_error = value;
    if (value == 0)
        return;
    if (value < FMI3_LS_BUS_LIN_BUS_ERROR_CODE_BIT_ERROR || value > FMI3_LS_BUS_LIN_BUS_ERROR_CODE_PHYSICAL_BUS_ERROR) {
        LOGGER_WARNING("t=%.9g s: ErrorInjection = %d is not a LIN error code (1 to 9): ignored.", bus_time(bus),
                       (int)value);
        return;
    }
    lin->pending_error = (fmi3LsBusLinBusErrorCode)value;
}


/* The injected error that applies to a frame part, if any. */
static fmi3LsBusLinBusErrorCode take_error(bus_t *bus, lin_t *lin, bool response) {
    fmi3LsBusLinBusErrorCode code;
    bool applies;

    read_error_input(bus, lin);
    if (!lin->pending_error)
        return 0;
    switch (lin->pending_error) {
    case FMI3_LS_BUS_LIN_BUS_ERROR_CODE_CHECKSUM_ERROR:
        applies = response;
        break;
    case FMI3_LS_BUS_LIN_BUS_ERROR_CODE_FRAME_ERROR:
    case FMI3_LS_BUS_LIN_BUS_ERROR_CODE_PHYSICAL_BUS_ERROR:
        applies = true;
        break;
    default:
        applies = !response;
        break;
    }
    if (!applies)
        return 0;
    code = lin->pending_error;
    lin->pending_error = 0;
    return code;
}


/*----------------------------------------------------------------------------
                          E N D S   O F   P A R T S
----------------------------------------------------------------------------*/

static engine_status_t end_of_header(bus_t *bus, lin_t *lin) {
    lin_part_t *header = &lin->header;
    const fmi3LsBusLinBusErrorCode error = header->collided ? 0 : take_error(bus, lin, false);

    header->active = false;
    if (header->collided) {
        return send_bus_error(bus, lin, 0, FMI3_LS_BUS_LIN_BUS_ERROR_CODE_IDENTIFIER_PARITY_ERROR) ? ENGINE_ERROR
                                                                                                    : ENGINE_OK;
    }
    if (error)
        return send_bus_error(bus, lin, header->id, error) ? ENGINE_ERROR : ENGINE_OK;

    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        if (i != header->sender && deliver(bus, i, header->operation, header->size))
            return ENGINE_ERROR;
    }
    if (send_confirm(bus, header->sender, header->id))
        return ENGINE_ERROR;

    lin->waiting = true;
    lin->waiting_id = header->id;
    if (bus_timer(bus, header->sender, bus_time(bus) + lin->no_response_bits / lin->rate, TIMER_NO_RESPONSE))
        return ENGINE_ERROR;
    return ENGINE_OK;
}


static engine_status_t end_of_response(bus_t *bus, lin_t *lin) {
    lin_part_t *response = &lin->response;
    fmi3LsBusLinBusErrorCode error;

    response->active = false;
    if (response->collided)
        return send_bus_error(bus, lin, response->id, FMI3_LS_BUS_LIN_BUS_ERROR_CODE_CHECKSUM_ERROR) ? ENGINE_ERROR
                                                                                                      : ENGINE_OK;
    error = take_error(bus, lin, true);
    if (error)
        return send_bus_error(bus, lin, response->id, error) ? ENGINE_ERROR : ENGINE_OK;

    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        if (i != response->sender && deliver(bus, i, response->operation, response->size))
            return ENGINE_ERROR;
    }
    return send_confirm(bus, response->sender, response->id) ? ENGINE_ERROR : ENGINE_OK;
}


static engine_status_t lin_timer(bus_t *bus, void *state, size_t node, long long id) {
    lin_t *lin = state;

    (void)node;
    switch (id) {
    case TIMER_END_OF_HEADER:
        return lin->header.active ? end_of_header(bus, lin) : ENGINE_OK;
    case TIMER_END_OF_RESPONSE:
        return lin->response.active ? end_of_response(bus, lin) : ENGINE_OK;
    case TIMER_NO_RESPONSE:
        if (!lin->waiting)
            return ENGINE_OK;
        lin->waiting = false;
        return send_bus_error(bus, lin, lin->waiting_id, FMI3_LS_BUS_LIN_BUS_ERROR_CODE_NO_RESPONSE_ERROR) ?
               ENGINE_ERROR : ENGINE_OK;
    default:
        return ENGINE_OK;
    }
}


/*----------------------------------------------------------------------------
                          R E C E P T I O N
----------------------------------------------------------------------------*/

/* A frame part starts: it ends after its nominal time, or collides with the part on the bus. */
static engine_status_t start_part(bus_t *bus, lin_t *lin, lin_part_t *part, int timer, size_t node,
                                  const fmi3LsBusLinOperationTransmit *op, const unsigned char *operation,
                                  size_t size, double bits) {
    const double end = bus_time(bus) + bits / lin->rate;

    part->active = true;
    part->collided = false;
    part->sender = node;
    part->end = end;
    part->id = op->id;
    part->size = size;
    memcpy(part->operation, operation, size);
    bus_cancel_timer(bus, timer);
    return bus_timer(bus, node, end, timer) ? ENGINE_ERROR : ENGINE_OK;
}


/* The part on the bus is destroyed: it ends at the latest of the two ends. */
static engine_status_t collide(bus_t *bus, lin_t *lin, lin_part_t *part, int timer, double bits) {
    const logger_t *logger = bus_logger(bus);
    const double end = bus_time(bus) + bits / lin->rate;

    LOGGER_EVENT("t=%.9g s: LIN collision.", bus_time(bus));
    part->collided = true;
    if (end > part->end) {
        part->end = end;
        bus_cancel_timer(bus, timer);
        if (bus_timer(bus, part->sender, end, timer))
            return ENGINE_ERROR;
    }
    return ENGINE_OK;
}


static engine_status_t receive_transmit(bus_t *bus, lin_t *lin, size_t node, const unsigned char *operation,
                                        size_t size) {
    const logger_t *logger = bus_logger(bus);
    fmi3LsBusLinOperationTransmit op;
    const double now = bus_time(bus);

    if (size < sizeof(op))
        return ENGINE_FORMAT_ERROR;
    memcpy(&op, operation, sizeof(op));
    if (size != sizeof(op) + op.dataLength || op.id > 63 ||
        (op.checksumType != FMI3_LS_BUS_LIN_CHECKSUM_TYPE_CLASSIC_CHECKSUM &&
         op.checksumType != FMI3_LS_BUS_LIN_CHECKSUM_TYPE_ENHANCED_CHECKSUM))
        return ENGINE_FORMAT_ERROR;
    if (lin->types[node] == 0) {
        return bus_rule_broken(bus, "t=%.9g s: '%s' transmits before configuring its NODE_TYPE.", now,
                               bus_node_name(bus, node));
    }

    switch (op.framePart) {
    case FMI3_LS_BUS_LIN_FRAME_PART_HEADER:
        if (op.dataLength != 0)
            return ENGINE_FORMAT_ERROR;
        if (lin->types[node] != FMI3_LS_BUS_LIN_NODE_TYPE_LIN_COMMANDER) {
            return bus_rule_broken(bus, "t=%.9g s: '%s' transmits a Header, but it is not the LIN_COMMANDER.", now,
                                   bus_node_name(bus, node));
        }
        lin->waiting = false;
        bus_cancel_timer(bus, TIMER_NO_RESPONSE);
        if (lin->header.active && now < lin->header.end)
            return collide(bus, lin, &lin->header, TIMER_END_OF_HEADER, HEADER_BITS);
        if (lin->response.active && now < lin->response.end) {
            /* The Header and the Response on the bus are destroyed: one IDENTIFIER_PARITY_ERROR at the end of
               the last one. */
            const double response_bits = (lin->response.end - now) * lin->rate;
            engine_status_t status = start_part(bus, lin, &lin->header, TIMER_END_OF_HEADER, node, &op, operation,
                                                size, HEADER_BITS);
            if (status != ENGINE_OK)
                return status;
            lin->response.active = false;
            bus_cancel_timer(bus, TIMER_END_OF_RESPONSE);
            return collide(bus, lin, &lin->header, TIMER_END_OF_HEADER, response_bits);
        }
        return start_part(bus, lin, &lin->header, TIMER_END_OF_HEADER, node, &op, operation, size, HEADER_BITS);

    case FMI3_LS_BUS_LIN_FRAME_PART_RESPONSE: {
        const double bits = BITS_PER_BYTE * (op.dataLength + 1.0);

        if (op.dataLength < 1 || op.dataLength > 8)
            return ENGINE_FORMAT_ERROR;
        if (lin->response.active && now < lin->response.end)
            return collide(bus, lin, &lin->response, TIMER_END_OF_RESPONSE, bits);
        if (lin->header.active && now < lin->header.end)
            /* The Header on the bus is destroyed: one IDENTIFIER_PARITY_ERROR at the end of the last part. */
            return collide(bus, lin, &lin->header, TIMER_END_OF_HEADER, bits);
        if (!lin->waiting || op.id != lin->waiting_id) {
            LOGGER_WARNING("t=%.9g s: '%s' transmits a Response to the ID %u, which no Header waits for: ignored.",
                           now, bus_node_name(bus, node), (unsigned)op.id);
            return ENGINE_OK;
        }
        lin->waiting = false;
        bus_cancel_timer(bus, TIMER_NO_RESPONSE);
        return start_part(bus, lin, &lin->response, TIMER_END_OF_RESPONSE, node, &op, operation, size, bits);
    }

    default:
        return ENGINE_FORMAT_ERROR;
    }
}


static engine_status_t receive_configuration(bus_t *bus, lin_t *lin, size_t node, const unsigned char *operation,
                                             size_t size) {
    const size_t header = sizeof(fmi3LsBusOperationHeader);

    if (size < header + 1)
        return ENGINE_FORMAT_ERROR;
    switch (operation[header]) {
    case FMI3_LS_BUS_LIN_CONFIG_PARAMETER_TYPE_BAUDRATE: {
        fmi3LsBusLinBaudrate baudrate;

        if (size != header + 1 + sizeof(baudrate))
            return ENGINE_FORMAT_ERROR;
        memcpy(&baudrate, operation + header + 1, sizeof(baudrate));
        if (baudrate == 0)
            return ENGINE_FORMAT_ERROR;
        if (lin->configured && lin->configured != baudrate) {
            return bus_rule_broken(bus, "t=%.9g s: '%s' configures BAUDRATE = %u bit/s, incompatible with the %u "
                                   "bit/s configured before.", bus_time(bus), bus_node_name(bus, node),
                                   (unsigned)baudrate, (unsigned)lin->configured);
        }
        lin->configured = baudrate;
        lin->rate = baudrate;
        return ENGINE_OK;
    }

    case FMI3_LS_BUS_LIN_CONFIG_PARAMETER_TYPE_NODE_TYPE: {
        const fmi3LsBusLinNodeType type = (size == header + 2) ? operation[header + 1] : 0;

        if (type != FMI3_LS_BUS_LIN_NODE_TYPE_LIN_COMMANDER && type != FMI3_LS_BUS_LIN_NODE_TYPE_LIN_RESPONDER)
            return ENGINE_FORMAT_ERROR;
        if (type == FMI3_LS_BUS_LIN_NODE_TYPE_LIN_COMMANDER) {
            for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
                if (i != node && lin->types[i] == FMI3_LS_BUS_LIN_NODE_TYPE_LIN_COMMANDER) {
                    return bus_rule_broken(bus, "t=%.9g s: '%s' and '%s' are both LIN_COMMANDER.", bus_time(bus),
                                           bus_node_name(bus, i), bus_node_name(bus, node));
                }
            }
        }
        lin->types[node] = type;
        return ENGINE_OK;
    }

    default:
        return ENGINE_FORMAT_ERROR;
    }
}


static engine_status_t lin_receive(bus_t *bus, void *state, size_t node, const unsigned char *operation,
                                   size_t size) {
    const logger_t *logger = bus_logger(bus);
    lin_t *lin = state;
    fmi3LsBusOperationHeader header;

    memcpy(&header, operation, sizeof(header));
    switch (header.opCode) {
    case FMI3_LS_BUS_LIN_OP_TRANSMIT:
        return receive_transmit(bus, lin, node, operation, size);

    case FMI3_LS_BUS_LIN_OP_CONFIGURATION:
        return receive_configuration(bus, lin, node, operation, size);

    case FMI3_LS_BUS_LIN_OP_WAKEUP:
        if (size != sizeof(fmi3LsBusLinOperationWakeup))
            return ENGINE_FORMAT_ERROR;
        for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
            if (i != node && deliver(bus, i, operation, size))
                return ENGINE_ERROR;
        }
        return ENGINE_OK;

    case FMI3_LS_BUS_OP_FORMAT_ERROR:
        LOGGER_WARNING("t=%.9g s: '%s' reports a Format Error.", bus_time(bus), bus_node_name(bus, node));
        return ENGINE_OK;

    default:
        return ENGINE_FORMAT_ERROR;
    }
}


/*----------------------------------------------------------------------------
                          L I F E   C Y C L E
----------------------------------------------------------------------------*/

static void lin_destroy(void *state) {
    lin_t *lin = state;

    if (lin)
        free(lin->types);
    free(lin);
}


static engine_status_t lin_create(bus_t *bus, void **state) {
    const logger_t *logger = bus_logger(bus);
    lin_t *lin = calloc(1, sizeof(*lin));

    *state = lin;
    if (!lin)
        return ENGINE_ERROR;
    lin->types = calloc(bus_nb_nodes(bus), sizeof(*lin->types));
    if (!lin->types)
        return ENGINE_ERROR;
    if (bus_parameter_double(bus, "LIN_BAUDRATE", 19200.0, &lin->rate) ||
        bus_parameter_double(bus, "LIN_NO_RESPONSE_TIMEOUT", NO_RESPONSE_DEFAULT, &lin->no_response_bits))
        return ENGINE_ERROR;
    if (lin->rate <= 0.0 || lin->no_response_bits <= 0.0) {
        LOGGER_ERROR("The parameters LIN_BAUDRATE and LIN_NO_RESPONSE_TIMEOUT must be positive.");
        return ENGINE_ERROR;
    }
    return ENGINE_OK;
}


const engine_t engine_lin = {
    "LIN",
    lin_create,
    lin_destroy,
    lin_receive,
    lin_timer,
};
