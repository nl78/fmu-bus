#include <stdlib.h>
#include <string.h>

#include "fmi3LsBusEthernet.h"

#include "bus.h"
#include "config.h"
#include "engine.h"

/*
 * Ethernet segment.
 *
 * The PHY of the segment is the parameter ETHERNET_PHY (default 100BASE-T1); its bit rate comes from its name
 * (10BASE-T1S: 10 Mbit/s, 2.5GBASE-T1: 2.5 Gbit/s...). At its start the Bus Simulation sends to every node a
 * Configuration with this PHY. Each node must send its Configuration, whose list of supported PHYs holds the one of the
 * segment, before its first Transmit.
 *
 * Time of a frame on the wire: preamble and SFD (8 bytes), MAC header (14 bytes), data padded to 46 bytes and FCS (4
 * bytes), then an inter-frame gap of 12 bytes. A continuation mPacket of the MAC Merge sublayer has no MAC header (8
 * bytes of preamble, SMD-C and fragment counter, data, mCRC), nor do the Verify and Respond mPackets. At the end of the
 * frame, it is delivered to every other node and confirmed to its sender.
 *
 * - Two Bus Terminals: point-to-point, full duplex. Each direction is independent; the frames of a sender follow one
 *   another with the inter-frame gap.
 * - More: multidrop. A Transmit that starts within the first ETHERNET_COLLISION_WINDOW bits (default 512) of the frame
 *   on the medium collides with it: both are lost, and every node gets a COLLISION. Later, or during the inter-frame
 *   gap, its sender gets a MEDIUM_BUSY and the frame is dropped.
 *
 * ErrorInjection holds the error code + 1 (1 UNKNOWN, 2 MEDIUM_BUSY, 3 COLLISION), taken into account once when its
 * value changes, for the next frame: MEDIUM_BUSY (to its sender) and COLLISION (to every node) when the frame is
 * received, UNKNOWN (to every node) at its end; the frame is not delivered.
 * Without bus notifications, no Confirm or Bus Error is sent.
 */

#define TIMER_END_OF_FRAME      100     /* + index of the sender */

#define PREAMBLE_BYTES          8
#define HEADER_BYTES            14
#define MIN_DATA_BYTES          46
#define FCS_BYTES               4
#define IFG_BYTES               12

#define INJECT_UNKNOWN          1
#define INJECT_MEDIUM_BUSY      2
#define INJECT_COLLISION        3

typedef struct {
    unsigned char       *operation;
    size_t              size;
    double              start;
    double              end;
    bool                error;          /* UNKNOWN error injected */
} eth_frame_t;

typedef struct {
    bool                configured;
    eth_frame_t         *queue;         /* point-to-point: frames of the sender, the first one on the wire */
    size_t              count;
    size_t              capacity;
    double              idle;           /* point-to-point: its direction is idle from this time */
} eth_node_t;

typedef struct {
    eth_node_t          *nodes;
    const char          *phy;
    double              rate;
    double              collision_window;   /* bits */
    bool                multidrop;

    bool                busy;           /* multidrop: a frame is on the medium */
    size_t              sender;
    eth_frame_t         frame;
    double              idle;           /* multidrop: the medium is idle from this time */

    fmi3Int32           applied_error;
    int                 pending_error;
} eth_t;


/*----------------------------------------------------------------------------
                                 P H Y
----------------------------------------------------------------------------*/

/* Bit rate of a PHY named as in IEEE 802.3 "30.3.2.1.2 aPhyType": <rate>[G]BASE-..., in Mbit/s or Gbit/s. */
static int phy_rate(const char *phy, double *rate) {
    const char *base = strstr(phy, "BASE");
    char number[32];
    size_t length;
    double scale = 1e6;

    if (!base || base == phy)
        return -1;
    length = (size_t)(base - phy);
    if (phy[length - 1] == 'G') {
        scale = 1e9;
        length -= 1;
    }
    if (length == 0 || length >= sizeof(number))
        return -1;
    memcpy(number, phy, length);
    number[length] = '\0';
    if (config_parse_double(number, rate) || *rate <= 0.0)
        return -1;
    *rate *= scale;
    return 0;
}


/*----------------------------------------------------------------------------
                          O P E R A T I O N S
----------------------------------------------------------------------------*/

static int deliver(bus_t *bus, size_t node, const void *operation, size_t size) {
    return bus_deliver(bus, node, bus_time(bus), operation, size);
}


static int send_confirm(bus_t *bus, size_t node) {
    fmi3LsBusEthernetOperationConfirm operation;

    if (!bus_notifications(bus))
        return 0;
    operation.header.opCode = FMI3_LS_BUS_ETHERNET_OP_CONFIRM;
    operation.header.length = sizeof(operation);
    return deliver(bus, node, &operation, sizeof(operation));
}


static int send_bus_error(bus_t *bus, size_t node, fmi3LsBusEthernetBusErrorCode code, bool is_sender) {
    fmi3LsBusEthernetOperationBusError operation;

    if (!bus_notifications(bus))
        return 0;
    operation.header.opCode = FMI3_LS_BUS_ETHERNET_OP_BUS_ERROR;
    operation.header.length = sizeof(operation);
    operation.errorCode = code;
    operation.isSender = is_sender ? FMI3_LS_BUS_TRUE : FMI3_LS_BUS_FALSE;
    return deliver(bus, node, &operation, sizeof(operation));
}


/* Bus Error to every node; is_sender is set for the senders a and b (b may be a). */
static int send_bus_error_to_all(bus_t *bus, fmi3LsBusEthernetBusErrorCode code, size_t a, size_t b) {
    const logger_t *logger = bus_logger(bus);

    LOGGER_EVENT("t=%.9g s: Ethernet Bus Error %u.", bus_time(bus), (unsigned)code);
    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        if (send_bus_error(bus, i, code, i == a || i == b))
            return -1;
    }
    return 0;
}


static int send_configuration(bus_t *bus, eth_t *eth, size_t node) {
    const size_t length = strlen(eth->phy) + 1;
    const size_t fixed = sizeof(fmi3LsBusOperationHeader) + 1 + 1 + sizeof(fmi3LsBusEthernetPhyTypeLength);
    unsigned char operation[256];
    fmi3LsBusOperationHeader header;
    const fmi3LsBusEthernetPhyTypeLength phy_length = (fmi3LsBusEthernetPhyTypeLength)length;

    if (fixed + length > sizeof(operation))
        return -1;
    header.opCode = FMI3_LS_BUS_ETHERNET_OP_CONFIGURATION;
    header.length = (fmi3LsBusOperationLength)(fixed + length);
    memcpy(operation, &header, sizeof(header));
    operation[sizeof(header)] = FMI3_LS_BUS_ETHERNET_CONFIG_PARAMETER_TYPE_SUPPORTED_PHY_TYPES;
    operation[sizeof(header) + 1] = FMI3_LS_BUS_ETHERNET_MDI_MODE_NONE;
    memcpy(operation + sizeof(header) + 2, &phy_length, sizeof(phy_length));
    memcpy(operation + fixed, eth->phy, length);
    return deliver(bus, node, operation, fixed + length);
}


/*----------------------------------------------------------------------------
                                F R A M E S
----------------------------------------------------------------------------*/

static bool is_continuation(fmi3LsBusEthernetStartDelimiter delimiter) {
    return delimiter == 0x61 || delimiter == 0x52 || delimiter == 0x9E || delimiter == 0x2A;     /* SMD-C0..3 */
}


static bool is_delimiter(fmi3LsBusEthernetStartDelimiter delimiter) {
    switch (delimiter) {
    case 0xD5:                                  /* SFD, SMD-E */
    case 0xE6: case 0x4C: case 0x7F: case 0xB3: /* SMD-S0..3 */
    case 0x07: case 0x19:                       /* SMD-V, SMD-R */
        return true;
    default:
        return is_continuation(delimiter);
    }
}


/* Time of the frame on the wire, without the inter-frame gap. */
static double frame_time(const eth_t *eth, const fmi3LsBusEthernetOperationTransmit *op) {
    const bool header = op->startDelimiter != 0x07 && op->startDelimiter != 0x19 &&
                        !is_continuation(op->startDelimiter);
    double bytes = PREAMBLE_BYTES + FCS_BYTES + op->dataLength;

    if (header) {
        bytes += HEADER_BYTES;
        if (op->lastFragment && op->startDelimiter == 0xD5 && op->dataLength < MIN_DATA_BYTES)
            bytes += MIN_DATA_BYTES - op->dataLength;           /* padding of a full frame */
    }
    return 8.0 * bytes / eth->rate;
}


static double ifg_time(const eth_t *eth) {
    return 8.0 * IFG_BYTES / eth->rate;
}


static void read_error_input(bus_t *bus, eth_t *eth) {
    const logger_t *logger = bus_logger(bus);
    const fmi3Int32 value = bus_error_input(bus);

    if (value == eth->applied_error)
        return;
    eth->applied_error = value;
    if (value == 0)
        return;
    if (value < INJECT_UNKNOWN || value > INJECT_COLLISION) {
        LOGGER_WARNING("t=%.9g s: ErrorInjection = %d is not an Ethernet error code + 1 (1 to 3): ignored.",
                       bus_time(bus), (int)value);
        return;
    }
    eth->pending_error = value;
}


/* End of a frame: delivered and confirmed, or UNKNOWN error. */
static engine_status_t finish(bus_t *bus, size_t sender, const eth_frame_t *frame) {
    if (frame->error)
        return send_bus_error_to_all(bus, FMI3_LS_BUS_ETHERNET_BUS_ERROR_CODE_UNKNOWN, sender, sender) ?
               ENGINE_ERROR : ENGINE_OK;
    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        if (i != sender && deliver(bus, i, frame->operation, frame->size))
            return ENGINE_ERROR;
    }
    return send_confirm(bus, sender) ? ENGINE_ERROR : ENGINE_OK;
}


/*----------------------------------------------------------------------------
                    P O I N T - T O - P O I N T
----------------------------------------------------------------------------*/

static engine_status_t p2p_start_next(bus_t *bus, eth_t *eth, size_t node) {
    eth_node_t *n = &eth->nodes[node];
    eth_frame_t *frame;
    fmi3LsBusEthernetOperationTransmit op;
    const double now = bus_time(bus);

    if (n->count == 0)
        return ENGINE_OK;
    frame = &n->queue[0];
    memcpy(&op, frame->operation, sizeof(op));
    frame->start = (n->idle > now) ? n->idle : now;
    frame->end = frame->start + frame_time(eth, &op);
    return bus_timer(bus, node, frame->end, TIMER_END_OF_FRAME + (int)node) ? ENGINE_ERROR : ENGINE_OK;
}


static engine_status_t p2p_end(bus_t *bus, eth_t *eth, size_t node) {
    eth_node_t *n = &eth->nodes[node];
    engine_status_t status;

    if (n->count == 0)
        return ENGINE_OK;
    status = finish(bus, node, &n->queue[0]);
    free(n->queue[0].operation);
    n->count -= 1;
    memmove(&n->queue[0], &n->queue[1], n->count * sizeof(*n->queue));
    n->idle = bus_time(bus) + ifg_time(eth);
    if (status != ENGINE_OK)
        return status;
    return p2p_start_next(bus, eth, node);
}


static engine_status_t p2p_transmit(bus_t *bus, eth_t *eth, size_t node, eth_frame_t *frame) {
    eth_node_t *n = &eth->nodes[node];

    if (n->count == n->capacity) {
        const size_t capacity = n->capacity ? 2 * n->capacity : 8;
        eth_frame_t *queue = realloc(n->queue, capacity * sizeof(*queue));
        if (!queue)
            return ENGINE_ERROR;
        n->queue = queue;
        n->capacity = capacity;
    }
    n->queue[n->count++] = *frame;
    frame->operation = NULL;
    return (n->count == 1) ? p2p_start_next(bus, eth, node) : ENGINE_OK;
}


/*----------------------------------------------------------------------------
                            M U L T I D R O P
----------------------------------------------------------------------------*/

static engine_status_t multidrop_end(bus_t *bus, eth_t *eth) {
    engine_status_t status;

    if (!eth->busy)
        return ENGINE_OK;
    eth->busy = false;
    status = finish(bus, eth->sender, &eth->frame);
    free(eth->frame.operation);
    eth->frame.operation = NULL;
    eth->idle = bus_time(bus) + ifg_time(eth);
    return status;
}


static engine_status_t multidrop_transmit(bus_t *bus, eth_t *eth, size_t node, eth_frame_t *frame,
                                          const fmi3LsBusEthernetOperationTransmit *op) {
    const logger_t *logger = bus_logger(bus);
    const double now = bus_time(bus);

    if (eth->busy && now < eth->frame.end) {
        if ((now - eth->frame.start) * eth->rate < eth->collision_window) {
            const size_t other = eth->sender;

            LOGGER_EVENT("t=%.9g s: collision of '%s' with '%s'.", now, bus_node_name(bus, node),
                         bus_node_name(bus, other));
            bus_cancel_timer(bus, TIMER_END_OF_FRAME);
            eth->busy = false;
            free(eth->frame.operation);
            eth->frame.operation = NULL;
            eth->idle = now + ifg_time(eth);
            return send_bus_error_to_all(bus, FMI3_LS_BUS_ETHERNET_BUS_ERROR_CODE_COLLISION, node, other) ?
                   ENGINE_ERROR : ENGINE_OK;
        }
        return send_bus_error(bus, node, FMI3_LS_BUS_ETHERNET_BUS_ERROR_CODE_MEDIUM_BUSY, true) ? ENGINE_ERROR
                                                                                                 : ENGINE_OK;
    }
    if (now < eth->idle - SCHEDULER_TOLERANCE)       /* inter-frame gap */
        return send_bus_error(bus, node, FMI3_LS_BUS_ETHERNET_BUS_ERROR_CODE_MEDIUM_BUSY, true) ? ENGINE_ERROR
                                                                                                 : ENGINE_OK;

    eth->busy = true;
    eth->sender = node;
    eth->frame = *frame;
    frame->operation = NULL;
    eth->frame.start = now;
    eth->frame.end = now + frame_time(eth, op);
    return bus_timer(bus, node, eth->frame.end, TIMER_END_OF_FRAME) ? ENGINE_ERROR : ENGINE_OK;
}


/*----------------------------------------------------------------------------
                          R E C E P T I O N
----------------------------------------------------------------------------*/

static engine_status_t receive_transmit(bus_t *bus, eth_t *eth, size_t node, const unsigned char *operation,
                                        size_t size) {
    const logger_t *logger = bus_logger(bus);
    fmi3LsBusEthernetOperationTransmit op;
    eth_frame_t frame;
    engine_status_t status;

    if (size < sizeof(op))
        return ENGINE_FORMAT_ERROR;
    memcpy(&op, operation, sizeof(op));
    if (size != sizeof(op) + op.dataLength || !is_delimiter(op.startDelimiter) ||
        (op.lastFragment != FMI3_LS_BUS_FALSE && op.lastFragment != FMI3_LS_BUS_TRUE) ||
        (is_continuation(op.startDelimiter) ? op.fragmentCounter > 3 : op.fragmentCounter != 0))
        return ENGINE_FORMAT_ERROR;
    if (!eth->nodes[node].configured) {
        LOGGER_ERROR("t=%.9g s: '%s' transmits before sending its Configuration.", bus_time(bus),
                     bus_node_name(bus, node));
        return ENGINE_ERROR;
    }

    read_error_input(bus, eth);
    if (eth->pending_error == INJECT_MEDIUM_BUSY) {
        eth->pending_error = 0;
        return send_bus_error(bus, node, FMI3_LS_BUS_ETHERNET_BUS_ERROR_CODE_MEDIUM_BUSY, true) ? ENGINE_ERROR
                                                                                                 : ENGINE_OK;
    }
    if (eth->pending_error == INJECT_COLLISION) {
        eth->pending_error = 0;
        return send_bus_error_to_all(bus, FMI3_LS_BUS_ETHERNET_BUS_ERROR_CODE_COLLISION, node, node) ? ENGINE_ERROR
                                                                                                      : ENGINE_OK;
    }

    memset(&frame, 0, sizeof(frame));
    frame.error = (eth->pending_error == INJECT_UNKNOWN);
    eth->pending_error = frame.error ? 0 : eth->pending_error;
    frame.operation = malloc(size);
    if (!frame.operation)
        return ENGINE_ERROR;
    memcpy(frame.operation, operation, size);
    frame.size = size;

    status = eth->multidrop ? multidrop_transmit(bus, eth, node, &frame, &op) : p2p_transmit(bus, eth, node, &frame);
    free(frame.operation);          /* NULL when the frame was taken */
    return status;
}


/* Configuration of a node: its list of supported PHYs must hold the one of the segment. */
static engine_status_t receive_configuration(bus_t *bus, eth_t *eth, size_t node, const unsigned char *operation,
                                             size_t size) {
    const logger_t *logger = bus_logger(bus);
    const size_t fixed = sizeof(fmi3LsBusOperationHeader) + 1 + 1 + sizeof(fmi3LsBusEthernetPhyTypeLength);
    fmi3LsBusEthernetPhyTypeLength length;
    const char *phys;
    bool supported = false;

    if (size < fixed || operation[sizeof(fmi3LsBusOperationHeader)] !=
                        FMI3_LS_BUS_ETHERNET_CONFIG_PARAMETER_TYPE_SUPPORTED_PHY_TYPES ||
        operation[sizeof(fmi3LsBusOperationHeader) + 1] > FMI3_LS_BUS_ETHERNET_MDI_MODE_AUTO_MDI_X)
        return ENGINE_FORMAT_ERROR;
    memcpy(&length, operation + fixed - sizeof(length), sizeof(length));
    phys = (const char *)operation + fixed;
    if (length == 0 || size != fixed + length || phys[length - 1] != '\0')
        return ENGINE_FORMAT_ERROR;

    for (size_t offset = 0; offset < length; offset += strlen(phys + offset) + 1) {
        if (strcmp(phys + offset, eth->phy) == 0)
            supported = true;
    }
    if (!supported) {
        LOGGER_ERROR("t=%.9g s: '%s' does not support the PHY %s of the segment (it uses %s).", bus_time(bus),
                     bus_node_name(bus, node), eth->phy, phys);
        return ENGINE_ERROR;
    }
    eth->nodes[node].configured = true;
    return ENGINE_OK;
}


static engine_status_t ethernet_receive(bus_t *bus, void *state, size_t node, const unsigned char *operation,
                                        size_t size) {
    const logger_t *logger = bus_logger(bus);
    eth_t *eth = state;
    fmi3LsBusOperationHeader header;

    memcpy(&header, operation, sizeof(header));
    switch (header.opCode) {
    case FMI3_LS_BUS_ETHERNET_OP_TRANSMIT:
        return receive_transmit(bus, eth, node, operation, size);

    case FMI3_LS_BUS_ETHERNET_OP_CONFIGURATION:
        return receive_configuration(bus, eth, node, operation, size);

    case FMI3_LS_BUS_ETHERNET_OP_WAKEUP:
        if (size != sizeof(fmi3LsBusEthernetOperationWakeup))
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


static engine_status_t ethernet_timer(bus_t *bus, void *state, size_t node, int id) {
    eth_t *eth = state;

    if (eth->multidrop)
        return (id == TIMER_END_OF_FRAME) ? multidrop_end(bus, eth) : ENGINE_OK;
    return (id == TIMER_END_OF_FRAME + (int)node) ? p2p_end(bus, eth, node) : ENGINE_OK;
}


/*----------------------------------------------------------------------------
                          L I F E   C Y C L E
----------------------------------------------------------------------------*/

static void ethernet_destroy(void *state) {
    eth_t *eth = state;

    if (!eth)
        return;
    if (eth->nodes) {
        for (size_t i = 0; eth->nodes[i].idle >= 0.0; i += 1) {     /* the array ends with idle = -1 */
            for (size_t j = 0; j < eth->nodes[i].count; j += 1)
                free(eth->nodes[i].queue[j].operation);
            free(eth->nodes[i].queue);
        }
        free(eth->nodes);
    }
    free(eth->frame.operation);
    free(eth);
}


static engine_status_t ethernet_create(bus_t *bus, void **state) {
    const logger_t *logger = bus_logger(bus);
    const char *phy = config_parameter(&bus->config, "ETHERNET_PHY");
    eth_t *eth = calloc(1, sizeof(*eth));
    const size_t nb_nodes = bus_nb_nodes(bus);

    *state = eth;
    if (!eth)
        return ENGINE_ERROR;
    eth->nodes = calloc(nb_nodes + 1, sizeof(*eth->nodes));
    if (!eth->nodes)
        return ENGINE_ERROR;
    eth->nodes[nb_nodes].idle = -1.0;
    eth->phy = phy ? phy : "100BASE-T1";
    if (phy_rate(eth->phy, &eth->rate)) {
        LOGGER_ERROR("The bit rate of the PHY '%s' (ETHERNET_PHY) is unknown: expected <rate>[G]BASE-...", eth->phy);
        return ENGINE_ERROR;
    }
    if (bus_parameter_double(bus, "ETHERNET_COLLISION_WINDOW", 512.0, &eth->collision_window))
        return ENGINE_ERROR;
    eth->multidrop = (nb_nodes != 2);

    for (size_t i = 0; i < nb_nodes; i += 1) {
        if (send_configuration(bus, eth, i))
            return ENGINE_ERROR;
    }
    return ENGINE_OK;
}


const engine_t engine_ethernet = {
    "ETHERNET",
    ethernet_create,
    ethernet_destroy,
    ethernet_receive,
    ethernet_timer,
};
