/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#include <stdlib.h>
#include <string.h>

#include "fmi3LsBusCan.h"
#include "fmi3LsBusEthernet.h"
#include "fmi3LsBusFlexRay.h"
#include "fmi3LsBusLin.h"

#include "bus.h"
#include "config.h"
#include "engine.h"

/*
 * Ideal bus: every operation received from a Bus Terminal is delivered at the same time to every other one, without
 * simulating any protocol. As every Bus Simulation, it keeps the operations of configuration of the nodes (FMI-LS-BUS:
 * "the Bus Simulation must not forward the Configuration"): which ones depends on the parameter NETWORK (CAN:
 * Configuration and Status; LIN, Ethernet: Configuration; FlexRay: Configuration). For Ethernet, whose nodes wait for a
 * Configuration before transmitting, it sends its own at its start, with the PHY ETHERNET_PHY (default 100BASE-T1).
 * Without NETWORK, every operation is forwarded.
 */

#define MAX_KEPT    2

typedef struct {
    fmi3LsBusOperationCode  kept[MAX_KEPT];     /* op codes not forwarded */
    size_t                  nb_kept;
} ideal_t;


static int send_ethernet_configuration(bus_t *bus, size_t node, const char *phy) {
    const size_t length = strlen(phy) + 1;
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
    memcpy(operation + fixed, phy, length);
    return bus_deliver(bus, node, bus_time(bus), operation, fixed + length);
}


static engine_status_t ideal_create(bus_t *bus, void **state) {
    const logger_t *logger = bus_logger(bus);
    const char *network = config_parameter(&bus->config, "NETWORK");
    ideal_t *ideal = calloc(1, sizeof(*ideal));

    *state = ideal;
    if (!ideal)
        return ENGINE_ERROR;
    if (!network)
        return ENGINE_OK;

    if (strcmp(network, "CAN") == 0) {
        ideal->kept[ideal->nb_kept++] = FMI3_LS_BUS_CAN_OP_CONFIGURATION;
        ideal->kept[ideal->nb_kept++] = FMI3_LS_BUS_CAN_OP_STATUS;
    } else if (strcmp(network, "LIN") == 0) {
        ideal->kept[ideal->nb_kept++] = FMI3_LS_BUS_LIN_OP_CONFIGURATION;
    } else if (strcmp(network, "FLEXRAY") == 0) {
        ideal->kept[ideal->nb_kept++] = FMI3_LS_BUS_FLEXRAY_OP_CONFIGURATION;
    } else if (strcmp(network, "ETHERNET") == 0) {
        const char *phy = config_parameter(&bus->config, "ETHERNET_PHY");

        ideal->kept[ideal->nb_kept++] = FMI3_LS_BUS_ETHERNET_OP_CONFIGURATION;
        for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
            if (send_ethernet_configuration(bus, i, phy ? phy : "100BASE-T1"))
                return ENGINE_ERROR;
        }
    } else {
        LOGGER_ERROR("The network '%s' of the ideal bus is unknown.", network);
        return ENGINE_ERROR;
    }
    return ENGINE_OK;
}


static void ideal_destroy(void *state) {
    free(state);
}


static engine_status_t ideal_receive(bus_t *bus, void *state, size_t node, const unsigned char *operation,
                                     size_t size) {
    const ideal_t *ideal = state;
    fmi3LsBusOperationHeader header;

    memcpy(&header, operation, sizeof(header));
    for (size_t k = 0; k < ideal->nb_kept; k += 1) {
        if (header.opCode == ideal->kept[k])
            return ENGINE_OK;
    }
    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        if (i != node && bus_deliver(bus, i, bus_time(bus), operation, size))
            return ENGINE_ERROR;
    }
    return ENGINE_OK;
}


static engine_status_t ideal_timer(bus_t *bus, void *state, size_t node, long long id) {
    (void)bus; (void)state; (void)node; (void)id;
    return ENGINE_OK;
}


const engine_t engine_ideal = {
    "IDEAL",
    ideal_create,
    ideal_destroy,
    ideal_receive,
    ideal_timer,
};
