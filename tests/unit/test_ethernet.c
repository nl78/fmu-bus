#include <math.h>
#include <string.h>

#include "fmi3LsBusEthernet.h"

#include "importer.h"
#include "test.h"

/*
 * Ethernet engine driven by the test importer: tests/unit/data/ethernet (multidrop of 3 nodes, 10BASE-T1S, bus
 * notifications) and tests/unit/data/ethernet_p2p (point-to-point, 100BASE-T1 by default).
 */

#define MULTIDROP       TEST_DATA_DIR "/ethernet/"
#define P2P             TEST_DATA_DIR "/ethernet_p2p/"
#define BYTE_10M        (8.0 / 10e6)
#define BYTE_100M       (8.0 / 100e6)
#define CLOSE(a, b)     (fabs((a) - (b)) < 1e-9)

static uint8_t payload[100];


static size_t eth_transmit(unsigned char *buffer, fmi3LsBusEthernetStartDelimiter delimiter, uint8_t counter,
                           size_t length) {
    fmi3LsBusEthernetOperationTransmit op;

    memset(&op, 0, sizeof(op));
    op.header.opCode = FMI3_LS_BUS_ETHERNET_OP_TRANSMIT;
    op.header.length = (fmi3LsBusOperationLength)(sizeof(op) + length);
    op.startDelimiter = delimiter;
    op.fragmentCounter = counter;
    op.lastFragment = FMI3_LS_BUS_TRUE;
    op.typeOrLength = 0x0800;
    op.dataLength = (fmi3LsBusEthernetDataLength)length;
    memcpy(buffer, &op, sizeof(op));
    memcpy(buffer + sizeof(op), payload, length);
    return sizeof(op) + length;
}


static fmi3Status configure(importer_t *importer, size_t node, const char *phys, size_t length) {
    unsigned char operation[64] = { 0x40, 0, 0, 0, 0, 0, 0, 0,
                                    FMI3_LS_BUS_ETHERNET_CONFIG_PARAMETER_TYPE_SUPPORTED_PHY_TYPES,
                                    FMI3_LS_BUS_ETHERNET_MDI_MODE_NONE, 0, 0 };
    const fmi3LsBusEthernetPhyTypeLength phy_length = (fmi3LsBusEthernetPhyTypeLength)length;

    operation[4] = (unsigned char)(12 + length);
    memcpy(operation + 10, &phy_length, sizeof(phy_length));
    memcpy(operation + 12, phys, length);
    return importer_send(importer, node, operation, 12 + length);
}


static int start(importer_t *importer, const char *resources, const char *token, size_t nb_nodes,
                 const char *phys, size_t length) {
    if (importer_start(importer, resources, token, nb_nodes))
        return 1;
    for (size_t i = 0; i < nb_nodes; i += 1) {
        if (configure(importer, i, phys, length) != fmi3OK)
            return 1;
    }
    return importer_run(importer, 0.1) != fmi3OK;
}


static fmi3LsBusEthernetOperationBusError bus_error(const importer_t *importer, size_t node) {
    fmi3LsBusEthernetOperationBusError error;
    const unsigned char *operation = importer_find(importer, node, FMI3_LS_BUS_ETHERNET_OP_BUS_ERROR, 0, NULL);

    memset(&error, 0xFF, sizeof(error));
    if (operation)
        memcpy(&error, operation, sizeof(error));
    return error;
}

#define MULTIDROP_START(importer) start(importer, MULTIDROP, "{test-ethernet}", 3, "100BASE-T1\0" "10BASE-T1S", 22)


/* At its start, the Bus Simulation sends its Configuration (10BASE-T1S) to every node; a frame is delivered at its
   end. */
int test_ethernet_frame(void) {
    importer_t importer;
    unsigned char operation[256];
    const size_t size = eth_transmit(operation, 0xD5, 0, 100);
    const unsigned char *configuration;
    double time;

    TEST_ASSERT_EQUAL_INT(0, MULTIDROP_START(&importer));
    for (size_t node = 0; node < 3; node += 1) {
        configuration = importer_find(&importer, node, FMI3_LS_BUS_ETHERNET_OP_CONFIGURATION, 0, &time);
        TEST_ASSERT(configuration != NULL);
        TEST_ASSERT(time == 0.0);
        TEST_ASSERT(strcmp((const char *)configuration + 12, "10BASE-T1S") == 0);
    }
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    for (size_t node = 1; node < 3; node += 1) {
        TEST_ASSERT(importer_find(&importer, node, FMI3_LS_BUS_ETHERNET_OP_TRANSMIT, 0, &time) != NULL);
        TEST_ASSERT(CLOSE(time, 0.1 + 126 * BYTE_10M));
    }
    TEST_ASSERT(importer_find(&importer, 0, FMI3_LS_BUS_ETHERNET_OP_CONFIRM, 0, &time) != NULL);
    TEST_ASSERT(CLOSE(time, 0.1 + 126 * BYTE_10M));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_ETHERNET_OP_CONFIGURATION) - 1);  /* not forwarded */
    TEST_ASSERT_EQUAL_INT(0, importer.errors);
    TEST_ASSERT_EQUAL_INT(0, importer.warnings);
    importer_stop(&importer);
    return 0;
}


/* Multidrop: a Transmit 20 bits after the start of a frame collides with it, another 600 bits after (beyond the
   window of 512 bits) gets MEDIUM_BUSY, as one during the inter-frame gap. */
int test_ethernet_collision_and_busy(void) {
    importer_t importer;
    unsigned char operation[256];
    const size_t size = eth_transmit(operation, 0xD5, 0, 100);
    const double end = 0.2 + 126 * BYTE_10M;
    fmi3LsBusEthernetOperationBusError error;

    TEST_ASSERT_EQUAL_INT(0, MULTIDROP_START(&importer));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1 + 20e-7));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.15));
    for (size_t node = 0; node < 3; node += 1) {
        error = bus_error(&importer, node);
        TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_ETHERNET_BUS_ERROR_CODE_COLLISION, error.errorCode);
        TEST_ASSERT_EQUAL_INT(node < 2 ? FMI3_LS_BUS_TRUE : FMI3_LS_BUS_FALSE, error.isSender);
    }
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 2, FMI3_LS_BUS_ETHERNET_OP_TRANSMIT));

    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2 + 600e-7));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, end + 1e-6));     /* in the inter-frame gap */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 2, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.3));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 2, FMI3_LS_BUS_ETHERNET_OP_TRANSMIT));   /* Node1's frame */
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 0, FMI3_LS_BUS_ETHERNET_OP_CONFIRM));
    TEST_ASSERT_EQUAL_INT(2, importer_count(&importer, 1, FMI3_LS_BUS_ETHERNET_OP_BUS_ERROR));
    memcpy(&error, importer_find(&importer, 1, FMI3_LS_BUS_ETHERNET_OP_BUS_ERROR, 1, NULL), sizeof(error));
    TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_ETHERNET_BUS_ERROR_CODE_MEDIUM_BUSY, error.errorCode);
    TEST_ASSERT_EQUAL_INT(2, importer_count(&importer, 2, FMI3_LS_BUS_ETHERNET_OP_BUS_ERROR));  /* collision, busy */
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 0, FMI3_LS_BUS_ETHERNET_OP_BUS_ERROR));  /* collision only */
    importer_stop(&importer);
    return 0;
}


/* Injected errors: UNKNOWN to every node at the end of the frame, MEDIUM_BUSY to the sender, COLLISION to all. */
int test_ethernet_injected_errors(void) {
    importer_t importer;
    unsigned char operation[256];
    const size_t size = eth_transmit(operation, 0xD5, 0, 100);
    double time;

    TEST_ASSERT_EQUAL_INT(0, MULTIDROP_START(&importer));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_set_error(&importer, 1));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    for (size_t node = 0; node < 3; node += 1) {
        TEST_ASSERT(importer_find(&importer, node, FMI3_LS_BUS_ETHERNET_OP_BUS_ERROR, 0, &time) != NULL);
        TEST_ASSERT(CLOSE(time, 0.1 + 126 * BYTE_10M));
        TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_ETHERNET_BUS_ERROR_CODE_UNKNOWN, bus_error(&importer, node).errorCode);
        TEST_ASSERT_EQUAL_INT(node == 0 ? FMI3_LS_BUS_TRUE : FMI3_LS_BUS_FALSE, bus_error(&importer, node).isSender);
    }
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_ETHERNET_OP_TRANSMIT));

    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_set_error(&importer, 2));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.3));
    TEST_ASSERT_EQUAL_INT(2, importer_count(&importer, 1, FMI3_LS_BUS_ETHERNET_OP_BUS_ERROR));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 2, FMI3_LS_BUS_ETHERNET_OP_BUS_ERROR));

    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_set_error(&importer, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 2, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.4));
    TEST_ASSERT_EQUAL_INT(2, importer_count(&importer, 2, FMI3_LS_BUS_ETHERNET_OP_BUS_ERROR));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 0, FMI3_LS_BUS_ETHERNET_OP_TRANSMIT));
    importer_stop(&importer);
    return 0;
}


/* Point-to-point, full duplex: both nodes transmit at once without collision; frames of one sender follow one another
   with the inter-frame gap; a continuation mPacket has no MAC header. */
int test_ethernet_point_to_point(void) {
    importer_t importer;
    unsigned char operation[512];
    size_t size = eth_transmit(operation, 0xD5, 0, 10);         /* padded to 46 bytes: 72 bytes on the wire */
    double time;

    TEST_ASSERT_EQUAL_INT(0, start(&importer, P2P, "{test-ethernet-p2p}", 2, "100BASE-T1", 11));
    memcpy(operation + size, operation, size);
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, 2 * size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    TEST_ASSERT(importer_find(&importer, 0, FMI3_LS_BUS_ETHERNET_OP_TRANSMIT, 0, &time) != NULL);
    TEST_ASSERT(CLOSE(time, 0.1 + 72 * BYTE_100M));
    TEST_ASSERT(importer_find(&importer, 1, FMI3_LS_BUS_ETHERNET_OP_TRANSMIT, 0, &time) != NULL);
    TEST_ASSERT(CLOSE(time, 0.1 + 72 * BYTE_100M));
    TEST_ASSERT(importer_find(&importer, 1, FMI3_LS_BUS_ETHERNET_OP_TRANSMIT, 1, &time) != NULL);
    TEST_ASSERT(CLOSE(time, 0.1 + (72 + 12 + 72) * BYTE_100M));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 0, FMI3_LS_BUS_ETHERNET_OP_CONFIRM));  /* no notification */

    size = eth_transmit(operation, 0x61, 1, 50);                /* SMD-C0: 8 + 50 + 4 bytes */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.3));
    TEST_ASSERT(importer_find(&importer, 1, FMI3_LS_BUS_ETHERNET_OP_TRANSMIT, 2, &time) != NULL);
    TEST_ASSERT(CLOSE(time, 0.2 + 62 * BYTE_100M));
    TEST_ASSERT_EQUAL_INT(0, importer.errors);
    importer_stop(&importer);
    return 0;
}


/* A node that transmits before its Configuration, or that does not support the PHY of the segment. */
int test_ethernet_configuration_errors(void) {
    importer_t importer;
    unsigned char operation[256];
    const size_t size = eth_transmit(operation, 0xD5, 0, 100);

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, MULTIDROP, "{test-ethernet}", 3));
    TEST_ASSERT_EQUAL_INT(fmi3Error, importer_send(&importer, 0, operation, size));
    TEST_ASSERT(strstr(importer.last, "before sending its Configuration") != NULL);
    importer_stop(&importer);

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, MULTIDROP, "{test-ethernet}", 3));
    TEST_ASSERT_EQUAL_INT(fmi3Error, configure(&importer, 0, "100BASE-T1", 11));
    TEST_ASSERT(strstr(importer.last, "does not support the PHY 10BASE-T1S") != NULL);
    importer_stop(&importer);

    TEST_ASSERT_EQUAL_INT(0, MULTIDROP_START(&importer));
    operation[8] = 0x42;                                        /* unknown start delimiter */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 0, FMI3_LS_BUS_OP_FORMAT_ERROR));
    importer_stop(&importer);
    return 0;
}
