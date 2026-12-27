/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#include <stdlib.h>
#include <string.h>

#include "fmi3LsBusCan.h"

#include "bus.h"
#include "can_frame.h"
#include "engine.h"

/*
 * CAN, CAN FD and CAN XL bus.
 *
 * Every Transmit waits in the queue of its Bus Terminal (in its order of arrival) until the bus is idle. Then the
 * first frame of each queue takes part in the arbitration: the nodes in ERROR_ACTIVE before the ones in ERROR_PASSIVE,
 * then the lowest arbitration field. A frame that arrives in the time instant where an arbitration starts takes part
 * in it: the arbitration is done again. At the end of the frame (end of its EOF):
 * - the frame is delivered to every other Bus Terminal and confirmed to its sender, or, when an error is injected
 *   or no other node can acknowledge it, a Bus Error is delivered to every Bus Terminal and the frame is lost;
 * - the losers of the arbitration that use DISCARD_AND_NOTIFY get an Arbitration Lost and their frame is dropped;
 * - the bus is idle again after the intermission (3 bits).
 * Without bus notifications, no Confirm, Bus Error or Arbitration Lost is sent, and the losers keep their frame.
 */

#define TIMER_END_OF_FRAME      1

enum { RATE_NOMINAL, RATE_FD, RATE_XL, NB_RATES };

static const char *const rate_names[NB_RATES] = { "CAN_BAUDRATE", "CAN_FD_BAUDRATE", "CAN_XL_BAUDRATE" };
static const double rate_defaults[NB_RATES] = { 500000.0, 2000000.0, 10000000.0 };

typedef struct {
    can_frame_t                         frame;          /* frame.data points into operation */
    unsigned char                       *operation;     /* copy of the Transmit operation */
    size_t                              size;
} can_pending_t;

typedef struct {
    can_pending_t                       *pending;       /* frames waiting for the bus, in their order of arrival */
    size_t                              count;
    size_t                              capacity;
    fmi3LsBusCanStatusKind              status;
    fmi3LsBusCanArbitrationLostBehavior behavior;
    bool                                lost;           /* lost the current arbitration, its frame is dropped */
} can_node_t;

typedef struct {
    can_node_t                          *nodes;
    size_t                              nb_nodes;
    double                              rates[NB_RATES];
    fmi3LsBusCanBaudrate                configured[NB_RATES];   /* rate configured by the nodes, 0 if none */

    bool                                transmitting;   /* a frame won the arbitration */
    size_t                              sender;
    double                              start;          /* start of its arbitration */
    double                              idle;           /* the bus is idle from this time */
    fmi3Int32                           applied_error;  /* last value of ErrorInjection taken into account */
} can_t;


/*----------------------------------------------------------------------------
                          O P E R A T I O N S
----------------------------------------------------------------------------*/

static int deliver(bus_t *bus, size_t node, const void *operation, size_t size) {
    return bus_deliver(bus, node, bus_time(bus), operation, size);
}


static int send_confirm(bus_t *bus, size_t node, fmi3LsBusCanId id) {
    fmi3LsBusCanOperationConfirm operation;

    operation.header.opCode = FMI3_LS_BUS_CAN_OP_CONFIRM;
    operation.header.length = sizeof(operation);
    operation.id = id;
    return deliver(bus, node, &operation, sizeof(operation));
}


static int send_arbitration_lost(bus_t *bus, size_t node, fmi3LsBusCanId id) {
    fmi3LsBusCanOperationArbitrationLost operation;

    operation.header.opCode = FMI3_LS_BUS_CAN_OP_ARBITRATION_LOST;
    operation.header.length = sizeof(operation);
    operation.id = id;
    return deliver(bus, node, &operation, sizeof(operation));
}


static int send_bus_error(bus_t *bus, size_t node, fmi3LsBusCanId id, fmi3LsBusCanErrorCode code,
                          fmi3LsBusCanErrorFlag flag, bool is_sender) {
    fmi3LsBusCanOperationBusError operation;

    operation.header.opCode = FMI3_LS_BUS_CAN_OP_BUS_ERROR;
    operation.header.length = sizeof(operation);
    operation.id = id;
    operation.errorCode = code;
    operation.errorFlag = flag;
    operation.isSender = is_sender ? FMI3_LS_BUS_TRUE : FMI3_LS_BUS_FALSE;
    return deliver(bus, node, &operation, sizeof(operation));
}


/*----------------------------------------------------------------------------
                          A R B I T R A T I O N
----------------------------------------------------------------------------*/

static double frame_duration(const can_t *can, const can_frame_t *frame) {
    can_frame_bits_t bits;
    const double data_rate = (frame->type == CAN_FRAME_XL) ? can->rates[RATE_XL] : can->rates[RATE_FD];

    can_frame_bits(frame, &bits);
    return bits.nominal / can->rates[RATE_NOMINAL] + bits.data / data_rate;
}


/* true if the frame of node a wins against the one of node b. */
static bool wins(const can_t *can, size_t a, size_t b) {
    const can_node_t *na = &can->nodes[a];
    const can_node_t *nb = &can->nodes[b];
    const int passive_a = (na->status == FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_ERROR_PASSIVE);
    const int passive_b = (nb->status == FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_ERROR_PASSIVE);
    uint32_t priority_a, priority_b;

    if (passive_a != passive_b)
        return passive_b;
    priority_a = can_frame_priority(&na->pending[0].frame);
    priority_b = can_frame_priority(&nb->pending[0].frame);
    if (priority_a != priority_b)
        return priority_a < priority_b;
    return a < b;
}


/* Arbitration of the first frames of the queues, starting at time start. */
static engine_status_t arbitrate(bus_t *bus, can_t *can, double start) {
    const logger_t *logger = bus_logger(bus);
    size_t winner = 0;
    bool found = false;

    bus_cancel_timer(bus, TIMER_END_OF_FRAME);
    can->transmitting = false;
    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        can->nodes[i].lost = false;
        if (can->nodes[i].count == 0 || can->nodes[i].status == FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_BUS_OFF)
            continue;
        if (!found || wins(can, i, winner))
            winner = i;
        found = true;
    }
    if (!found)
        return ENGINE_OK;

    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        can_node_t *node = &can->nodes[i];

        if (i == winner || node->count == 0 || node->status == FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_BUS_OFF)
            continue;
        if (can_frame_priority(&node->pending[0].frame) == can_frame_priority(&can->nodes[winner].pending[0].frame))
            LOGGER_WARNING("t=%.9g s: '%s' and '%s' transmit the same arbitration field (ID 0x%X).", bus_time(bus),
                           bus_node_name(bus, winner), bus_node_name(bus, i), (unsigned)node->pending[0].frame.id);
        node->lost = bus_notifications(bus) &&
                     node->behavior == FMI3_LS_BUS_CAN_CONFIG_PARAM_ARBITRATION_LOST_BEHAVIOR_DISCARD_AND_NOTIFY;
    }

    can->transmitting = true;
    can->sender = winner;
    can->start = start;
    LOGGER_EVENT("t=%.9g s: '%s' wins the arbitration at %.9g s with ID 0x%X.", bus_time(bus),
                 bus_node_name(bus, winner), start, (unsigned)can->nodes[winner].pending[0].frame.id);
    if (bus_timer(bus, winner, start + frame_duration(can, &can->nodes[winner].pending[0].frame), TIMER_END_OF_FRAME))
        return ENGINE_ERROR;
    return ENGINE_OK;
}


/* A frame is waiting: start an arbitration when the bus is idle, or do it again if it starts now. */
static engine_status_t schedule(bus_t *bus, can_t *can) {
    const double now = bus_time(bus);

    if (can->transmitting)
        return scheduler_is_due(can->start, now) && scheduler_is_due(now, can->start) ?
               arbitrate(bus, can, can->start) : ENGINE_OK;
    return arbitrate(bus, can, (can->idle > now) ? can->idle : now);
}


static void drop_first(can_node_t *node) {
    free(node->pending[0].operation);
    node->count -= 1;
    memmove(&node->pending[0], &node->pending[1], node->count * sizeof(*node->pending));
}


/*----------------------------------------------------------------------------
                          E N D   O F   F R A M E
----------------------------------------------------------------------------*/

/* Bus Error of a frame to every Bus Terminal but the BUS_OFF ones. BIT_ERROR and ACK_ERROR are detected by the
   sender, the others by the first other node that is not BUS_OFF. */
static int bus_error(bus_t *bus, can_t *can, fmi3LsBusCanId id, fmi3LsBusCanErrorCode code) {
    const logger_t *logger = bus_logger(bus);
    size_t primary = can->sender;

    if (code != FMI3_LS_BUS_CAN_BUSERROR_PARAM_ERROR_CODE_BIT_ERROR &&
        code != FMI3_LS_BUS_CAN_BUSERROR_PARAM_ERROR_CODE_ACK_ERROR) {
        for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
            if (i != can->sender && can->nodes[i].status != FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_BUS_OFF) {
                primary = i;
                break;
            }
        }
    }

    LOGGER_EVENT("t=%.9g s: Bus Error %u on the frame 0x%X of '%s'.", bus_time(bus), (unsigned)code, (unsigned)id,
                 bus_node_name(bus, can->sender));
    if (!bus_notifications(bus))
        return 0;
    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        const fmi3LsBusCanErrorFlag flag = (i == primary) ? FMI3_LS_BUS_CAN_BUSERROR_PARAM_ERROR_FLAG_PRIMARY_ERROR_FLAG
                                                          : FMI3_LS_BUS_CAN_BUSERROR_PARAM_ERROR_FLAG_SECONDARY_ERROR_FLAG;
        if (i != can->sender && can->nodes[i].status == FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_BUS_OFF)
            continue;                               /* a BUS_OFF node takes no part in the bus */
        if (send_bus_error(bus, i, id, code, flag, i == can->sender))
            return -1;
    }
    return 0;
}


/* ErrorInjection is taken into account once, when its value changes. */
static fmi3LsBusCanErrorCode injected_error(bus_t *bus, can_t *can) {
    const logger_t *logger = bus_logger(bus);
    const fmi3Int32 value = bus_error_input(bus);

    if (value == can->applied_error)
        return 0;
    can->applied_error = value;
    if (value == 0)
        return 0;
    if (value < FMI3_LS_BUS_CAN_BUSERROR_PARAM_ERROR_CODE_BIT_ERROR ||
        value > FMI3_LS_BUS_CAN_BUSERROR_PARAM_ERROR_CODE_BROKEN_ERROR_FRAME) {
        LOGGER_WARNING("t=%.9g s: ErrorInjection = %d is not a CAN error code (1 to 6): ignored.", bus_time(bus),
                       (int)value);
        return 0;
    }
    return (fmi3LsBusCanErrorCode)value;
}


static engine_status_t end_of_frame(bus_t *bus, can_t *can) {
    can_node_t *sender = &can->nodes[can->sender];
    can_pending_t *frame = &sender->pending[0];
    fmi3LsBusCanErrorCode error = injected_error(bus, can);
    bool acknowledged = false;

    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        if (i != can->sender && can->nodes[i].status != FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_BUS_OFF)
            acknowledged = true;
    }
    if (!error && !acknowledged)
        error = FMI3_LS_BUS_CAN_BUSERROR_PARAM_ERROR_CODE_ACK_ERROR;

    if (error) {
        if (bus_error(bus, can, frame->frame.id, error))
            return ENGINE_ERROR;
    } else {
        for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
            if (i != can->sender && can->nodes[i].status != FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_BUS_OFF &&
                deliver(bus, i, frame->operation, frame->size))
                return ENGINE_ERROR;
        }
        if (bus_notifications(bus) && send_confirm(bus, can->sender, frame->frame.id))
            return ENGINE_ERROR;
    }
    drop_first(sender);

    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        can_node_t *node = &can->nodes[i];

        if (node->lost && node->count > 0) {
            if (send_arbitration_lost(bus, i, node->pending[0].frame.id))
                return ENGINE_ERROR;
            drop_first(node);
        }
        node->lost = false;
    }

    can->transmitting = false;
    can->idle = bus_time(bus) + CAN_INTERMISSION_BITS / can->rates[RATE_NOMINAL];
    return schedule(bus, can);
}


/*----------------------------------------------------------------------------
                          R E C E P T I O N
----------------------------------------------------------------------------*/

static bool is_boolean(fmi3UInt8 value) {
    return value == FMI3_LS_BUS_FALSE || value == FMI3_LS_BUS_TRUE;
}


/* Frame of a Transmit operation, or false if it is malformed. */
static bool parse_transmit(const unsigned char *operation, size_t size, can_frame_t *frame) {
    fmi3LsBusOperationHeader header;
    size_t fixed;

    memset(frame, 0, sizeof(*frame));
    memcpy(&header, operation, sizeof(header));
    switch (header.opCode) {
    case FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT: {
        fmi3LsBusCanOperationCanTransmit op;
        if (size < sizeof(op))
            return false;
        memcpy(&op, operation, sizeof(op));
        if (!is_boolean(op.ide) || !is_boolean(op.rtr))
            return false;
        frame->type = CAN_FRAME_CC;
        frame->id = op.id;
        frame->ide = op.ide;
        frame->rtr = op.rtr;
        frame->data_length = op.dataLength;
        fixed = sizeof(op);
        break;
    }
    case FMI3_LS_BUS_CAN_OP_CANFD_TRANSMIT: {
        fmi3LsBusCanOperationCanFdTransmit op;
        if (size < sizeof(op))
            return false;
        memcpy(&op, operation, sizeof(op));
        if (!is_boolean(op.ide) || !is_boolean(op.brs) || !is_boolean(op.esi))
            return false;
        frame->type = CAN_FRAME_FD;
        frame->id = op.id;
        frame->ide = op.ide;
        frame->brs = op.brs;
        frame->esi = op.esi;
        frame->data_length = op.dataLength;
        fixed = sizeof(op);
        break;
    }
    default: {
        fmi3LsBusCanOperationCanXlTransmit op;
        if (size < sizeof(op))
            return false;
        memcpy(&op, operation, sizeof(op));
        if (!is_boolean(op.ide) || !is_boolean(op.sec))
            return false;
        frame->type = CAN_FRAME_XL;
        frame->id = op.id;
        frame->ide = op.ide;
        frame->sec = op.sec;
        frame->sdt = op.sdt;
        frame->vcid = op.vcid;
        frame->af = op.af;
        frame->data_length = op.dataLength;
        fixed = sizeof(op);
        break;
    }
    }
    if (size != fixed + frame->data_length)
        return false;
    frame->data = operation + fixed;
    return can_frame_valid(frame);
}


static engine_status_t receive_transmit(bus_t *bus, can_t *can, size_t node, const unsigned char *operation,
                                        size_t size) {
    const logger_t *logger = bus_logger(bus);
    can_node_t *n = &can->nodes[node];
    can_pending_t pending;

    if (!parse_transmit(operation, size, &pending.frame))
        return ENGINE_FORMAT_ERROR;
    if (n->status == FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_BUS_OFF) {
        LOGGER_WARNING("t=%.9g s: '%s' transmits the frame 0x%X while BUS_OFF: ignored.", bus_time(bus),
                       bus_node_name(bus, node), (unsigned)pending.frame.id);
        return ENGINE_OK;
    }

    pending.operation = malloc(size);
    if (!pending.operation)
        return ENGINE_ERROR;
    memcpy(pending.operation, operation, size);
    pending.size = size;
    pending.frame.data = pending.operation + (pending.frame.data - operation);

    if (n->count == n->capacity) {
        const size_t capacity = n->capacity ? 2 * n->capacity : 8;
        can_pending_t *items = realloc(n->pending, capacity * sizeof(*items));
        if (!items) {
            free(pending.operation);
            return ENGINE_ERROR;
        }
        n->pending = items;
        n->capacity = capacity;
    }
    n->pending[n->count++] = pending;
    return schedule(bus, can);
}


static engine_status_t receive_configuration(bus_t *bus, can_t *can, size_t node, const unsigned char *operation,
                                             size_t size) {
    const logger_t *logger = bus_logger(bus);
    fmi3LsBusOperationHeader header;
    fmi3LsBusCanConfigParameterType type;
    int rate;

    if (size < sizeof(header) + 1)
        return ENGINE_FORMAT_ERROR;
    memcpy(&header, operation, sizeof(header));
    type = operation[sizeof(header)];

    switch (type) {
    case FMI3_LS_BUS_CAN_CONFIG_PARAM_TYPE_CAN_BAUDRATE:
    case FMI3_LS_BUS_CAN_CONFIG_PARAM_TYPE_CANFD_BAUDRATE:
    case FMI3_LS_BUS_CAN_CONFIG_PARAM_TYPE_CANXL_BAUDRATE: {
        fmi3LsBusCanBaudrate baudrate;

        if (size != sizeof(header) + 1 + sizeof(baudrate))
            return ENGINE_FORMAT_ERROR;
        memcpy(&baudrate, operation + sizeof(header) + 1, sizeof(baudrate));
        if (baudrate == 0)
            return ENGINE_FORMAT_ERROR;
        rate = (type == FMI3_LS_BUS_CAN_CONFIG_PARAM_TYPE_CAN_BAUDRATE) ? RATE_NOMINAL :
               (type == FMI3_LS_BUS_CAN_CONFIG_PARAM_TYPE_CANFD_BAUDRATE) ? RATE_FD : RATE_XL;
        if (can->configured[rate] && can->configured[rate] != baudrate) {
            return bus_rule_broken(bus, "t=%.9g s: '%s' configures %s = %u bit/s, incompatible with the %u bit/s "
                                   "configured before.", bus_time(bus), bus_node_name(bus, node), rate_names[rate],
                                   (unsigned)baudrate, (unsigned)can->configured[rate]);
        }
        can->configured[rate] = baudrate;
        can->rates[rate] = baudrate;
        LOGGER_EVENT("t=%.9g s: '%s' configures %s = %u bit/s.", bus_time(bus), bus_node_name(bus, node),
                     rate_names[rate], (unsigned)baudrate);
        return ENGINE_OK;
    }

    case FMI3_LS_BUS_CAN_CONFIG_PARAM_TYPE_ARBITRATION_LOST_BEHAVIOR: {
        const fmi3LsBusCanArbitrationLostBehavior behavior = (size == sizeof(header) + 2) ? operation[size - 1] : 0;

        if (behavior != FMI3_LS_BUS_CAN_CONFIG_PARAM_ARBITRATION_LOST_BEHAVIOR_BUFFER_AND_RETRANSMIT &&
            behavior != FMI3_LS_BUS_CAN_CONFIG_PARAM_ARBITRATION_LOST_BEHAVIOR_DISCARD_AND_NOTIFY)
            return ENGINE_FORMAT_ERROR;
        if (behavior == FMI3_LS_BUS_CAN_CONFIG_PARAM_ARBITRATION_LOST_BEHAVIOR_DISCARD_AND_NOTIFY &&
            !bus_notifications(bus))
            LOGGER_WARNING("t=%.9g s: '%s' configures DISCARD_AND_NOTIFY, but the bus sends no notification: its "
                           "frames are buffered.", bus_time(bus), bus_node_name(bus, node));
        can->nodes[node].behavior = behavior;
        return ENGINE_OK;
    }

    default:
        return ENGINE_FORMAT_ERROR;
    }
}


static engine_status_t receive_status(bus_t *bus, can_t *can, size_t node, const unsigned char *operation,
                                      size_t size) {
    const logger_t *logger = bus_logger(bus);
    fmi3LsBusCanOperationStatus op;
    can_node_t *n = &can->nodes[node];

    if (size != sizeof(op))
        return ENGINE_FORMAT_ERROR;
    memcpy(&op, operation, sizeof(op));
    if (op.status < FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_ERROR_ACTIVE ||
        op.status > FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_BUS_OFF)
        return ENGINE_FORMAT_ERROR;

    n->status = op.status;
    LOGGER_EVENT("t=%.9g s: '%s' is now in status %u.", bus_time(bus), bus_node_name(bus, node), (unsigned)op.status);
    if (op.status == FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_BUS_OFF) {
        /* The frames waiting are dropped, but the one on the wire. */
        const bool on_the_wire = can->transmitting && can->sender == node && bus_time(bus) > can->start;
        while (n->count > (on_the_wire ? 1u : 0u))
            drop_first(n);
        if (can->transmitting && can->sender == node && !on_the_wire) {
            /* Its frame won an arbitration that has not started yet: the arbitration is done again without it. */
            bus_cancel_timer(bus, TIMER_END_OF_FRAME);
            can->transmitting = false;
        }
    }
    return schedule(bus, can);
}


static engine_status_t can_receive(bus_t *bus, void *state, size_t node, const unsigned char *operation,
                                   size_t size) {
    const logger_t *logger = bus_logger(bus);
    can_t *can = state;
    fmi3LsBusOperationHeader header;

    memcpy(&header, operation, sizeof(header));
    switch (header.opCode) {
    case FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT:
    case FMI3_LS_BUS_CAN_OP_CANFD_TRANSMIT:
    case FMI3_LS_BUS_CAN_OP_CANXL_TRANSMIT:
        return receive_transmit(bus, can, node, operation, size);

    case FMI3_LS_BUS_CAN_OP_CONFIGURATION:
        return receive_configuration(bus, can, node, operation, size);

    case FMI3_LS_BUS_CAN_OP_STATUS:
        return receive_status(bus, can, node, operation, size);

    case FMI3_LS_BUS_CAN_OP_WAKEUP:
        if (size != sizeof(fmi3LsBusCanOperationWakeup))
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

static void can_destroy(void *state) {
    can_t *can = state;

    if (!can)
        return;
    if (can->nodes) {
        for (size_t i = 0; i < can->nb_nodes; i += 1) {
            while (can->nodes[i].count)
                drop_first(&can->nodes[i]);
            free(can->nodes[i].pending);
        }
        free(can->nodes);
    }
    free(can);
}


static engine_status_t can_create(bus_t *bus, void **state) {
    const logger_t *logger = bus_logger(bus);
    can_t *can = calloc(1, sizeof(*can));

    *state = can;
    if (!can)
        return ENGINE_ERROR;
    can->nodes = calloc(bus_nb_nodes(bus), sizeof(*can->nodes));
    if (!can->nodes)
        return ENGINE_ERROR;
    can->nb_nodes = bus_nb_nodes(bus);
    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        can->nodes[i].status = FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_ERROR_ACTIVE;
        can->nodes[i].behavior = FMI3_LS_BUS_CAN_CONFIG_PARAM_ARBITRATION_LOST_BEHAVIOR_BUFFER_AND_RETRANSMIT;
    }
    for (int rate = 0; rate < NB_RATES; rate += 1) {
        if (bus_parameter_double(bus, rate_names[rate], rate_defaults[rate], &can->rates[rate]))
            return ENGINE_ERROR;
        if (can->rates[rate] <= 0.0) {
            LOGGER_ERROR("The parameter %s must be positive.", rate_names[rate]);
            return ENGINE_ERROR;
        }
    }
    return ENGINE_OK;
}


static engine_status_t can_timer(bus_t *bus, void *state, size_t node, long long id) {
    can_t *can = state;

    (void)node;
    if (id == TIMER_END_OF_FRAME && can->transmitting && can->nodes[can->sender].count > 0)
        return end_of_frame(bus, can);
    return ENGINE_OK;
}


const engine_t engine_can = {
    "CAN",
    can_create,
    can_destroy,
    can_receive,
    can_timer,
};
