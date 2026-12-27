#include <math.h>
#include <string.h>

#include "fmi3LsBusLin.h"

#include "importer.h"
#include "test.h"

/*
 * LIN engine driven by the test importer (tests/unit/data/lin: Commander, Responder1, Responder2, bus notifications,
 * 19200 bit/s by default).
 */

#define LIN_RESOURCES   TEST_DATA_DIR "/lin/"
#define LIN_TOKEN       "{test-lin}"
#define BIT             (1.0 / 19200.0)
#define HEADER          (34 * BIT)
#define CLOSE(a, b)     (fabs((a) - (b)) < 1e-9)

static const uint8_t payload[4] = { 1, 2, 3, 4 };


static size_t lin_transmit(unsigned char *buffer, fmi3LsBusLinFramePart part, fmi3LsBusLinID id,
                           const uint8_t *data, uint8_t length) {
    fmi3LsBusLinOperationTransmit op;

    op.header.opCode = FMI3_LS_BUS_LIN_OP_TRANSMIT;
    op.header.length = (fmi3LsBusOperationLength)(sizeof(op) + length);
    op.framePart = part;
    op.id = id;
    op.checksumType = FMI3_LS_BUS_LIN_CHECKSUM_TYPE_ENHANCED_CHECKSUM;
    op.dataLength = length;
    memcpy(buffer, &op, sizeof(op));
    if (length)
        memcpy(buffer + sizeof(op), data, length);
    return sizeof(op) + length;
}


static fmi3Status node_type(importer_t *importer, size_t node, fmi3LsBusLinNodeType type) {
    const unsigned char operation[] = { 0x40, 0, 0, 0, 10, 0, 0, 0, FMI3_LS_BUS_LIN_CONFIG_PARAMETER_TYPE_NODE_TYPE,
                                        type };
    return importer_send(importer, node, operation, sizeof(operation));
}


static int start(importer_t *importer) {
    if (importer_start(importer, LIN_RESOURCES, LIN_TOKEN, 3) ||
        node_type(importer, 0, FMI3_LS_BUS_LIN_NODE_TYPE_LIN_COMMANDER) != fmi3OK ||
        node_type(importer, 1, FMI3_LS_BUS_LIN_NODE_TYPE_LIN_RESPONDER) != fmi3OK ||
        node_type(importer, 2, FMI3_LS_BUS_LIN_NODE_TYPE_LIN_RESPONDER) != fmi3OK)
        return 1;
    return importer_run(importer, 0.1) != fmi3OK;
}


static fmi3LsBusLinOperationBusError bus_error(const importer_t *importer, size_t node, double *time) {
    fmi3LsBusLinOperationBusError error;
    const unsigned char *operation = importer_find(importer, node, FMI3_LS_BUS_LIN_OP_BUS_ERROR, 0, time);

    memset(&error, 0, sizeof(error));
    if (operation)
        memcpy(&error, operation, sizeof(error));
    return error;
}


/* Header of the commander, then Response of Responder1. */
int test_lin_frame(void) {
    importer_t importer;
    unsigned char header[32], response[32];
    const size_t header_size = lin_transmit(header, FMI3_LS_BUS_LIN_FRAME_PART_HEADER, 5, NULL, 0);
    const size_t response_size = lin_transmit(response, FMI3_LS_BUS_LIN_FRAME_PART_RESPONSE, 5, payload, 4);
    const double end_header = 0.1 + HEADER;
    const double end_response = end_header + 50 * BIT;
    double time;

    TEST_ASSERT_EQUAL_INT(0, start(&importer));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, header, header_size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, end_header));
    for (size_t node = 1; node < 3; node += 1) {
        TEST_ASSERT(importer_find(&importer, node, FMI3_LS_BUS_LIN_OP_TRANSMIT, 0, &time) != NULL);
        TEST_ASSERT(CLOSE(time, end_header));
    }
    TEST_ASSERT(importer_find(&importer, 0, FMI3_LS_BUS_LIN_OP_CONFIRM, 0, &time) != NULL);
    TEST_ASSERT(CLOSE(time, end_header));

    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, response, response_size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    TEST_ASSERT(importer_find(&importer, 0, FMI3_LS_BUS_LIN_OP_TRANSMIT, 0, &time) != NULL);
    TEST_ASSERT(CLOSE(time, end_response));
    TEST_ASSERT(memcmp(importer_find(&importer, 2, FMI3_LS_BUS_LIN_OP_TRANSMIT, 1, &time), response,
                       response_size) == 0);
    TEST_ASSERT(importer_find(&importer, 1, FMI3_LS_BUS_LIN_OP_CONFIRM, 0, &time) != NULL);
    TEST_ASSERT(CLOSE(time, end_response));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 0, FMI3_LS_BUS_LIN_OP_BUS_ERROR));     /* no timeout */
    TEST_ASSERT_EQUAL_INT(0, importer.errors);
    TEST_ASSERT_EQUAL_INT(0, importer.warnings);
    importer_stop(&importer);
    return 0;
}


/* No Response: NO_RESPONSE_ERROR to the commander after the timeout (126 bits). */
int test_lin_no_response(void) {
    importer_t importer;
    unsigned char header[32];
    const size_t size = lin_transmit(header, FMI3_LS_BUS_LIN_FRAME_PART_HEADER, 7, NULL, 0);
    fmi3LsBusLinOperationBusError error;
    double time;

    TEST_ASSERT_EQUAL_INT(0, start(&importer));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, header, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    error = bus_error(&importer, 0, &time);
    TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_LIN_BUS_ERROR_CODE_NO_RESPONSE_ERROR, error.errorCode);
    TEST_ASSERT_EQUAL_INT(7, error.id);
    TEST_ASSERT(CLOSE(time, 0.1 + HEADER + 126 * BIT));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_LIN_OP_BUS_ERROR));
    importer_stop(&importer);
    return 0;
}


/* Both responders answer: CHECKSUM_ERROR to the commander, the Responses are not delivered. */
int test_lin_response_collision(void) {
    importer_t importer;
    unsigned char header[32], response[32];
    const size_t header_size = lin_transmit(header, FMI3_LS_BUS_LIN_FRAME_PART_HEADER, 5, NULL, 0);
    const size_t response_size = lin_transmit(response, FMI3_LS_BUS_LIN_FRAME_PART_RESPONSE, 5, payload, 4);

    TEST_ASSERT_EQUAL_INT(0, start(&importer));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, header, header_size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1 + HEADER));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, response, response_size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 2, response, response_size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_LIN_BUS_ERROR_CODE_CHECKSUM_ERROR, bus_error(&importer, 0, NULL).errorCode);
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_LIN_OP_BUS_ERROR));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 0, FMI3_LS_BUS_LIN_OP_TRANSMIT));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_LIN_OP_CONFIRM));
    importer_stop(&importer);
    return 0;
}


/* Two overlapping Headers: IDENTIFIER_PARITY_ERROR with the ID 0 to every node. */
int test_lin_header_collision(void) {
    importer_t importer;
    unsigned char header[32];
    const size_t size = lin_transmit(header, FMI3_LS_BUS_LIN_FRAME_PART_HEADER, 5, NULL, 0);
    fmi3LsBusLinOperationBusError error;
    double time;

    TEST_ASSERT_EQUAL_INT(0, start(&importer));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, header, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1 + 10 * BIT));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, header, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    for (size_t node = 0; node < 3; node += 1) {
        error = bus_error(&importer, node, &time);
        TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_LIN_BUS_ERROR_CODE_IDENTIFIER_PARITY_ERROR, error.errorCode);
        TEST_ASSERT_EQUAL_INT(0, error.id);
        TEST_ASSERT(CLOSE(time, 0.1 + 10 * BIT + HEADER));
        TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, node, FMI3_LS_BUS_LIN_OP_BUS_ERROR));
    }
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_LIN_OP_TRANSMIT));
    importer_stop(&importer);
    return 0;
}


/* A Response that starts while the Header is on the bus collides with it: one IDENTIFIER_PARITY_ERROR to every node,
   at the end of the Response. */
int test_lin_response_during_header(void) {
    importer_t importer;
    unsigned char header[32], response[32];
    const size_t header_size = lin_transmit(header, FMI3_LS_BUS_LIN_FRAME_PART_HEADER, 5, NULL, 0);
    const size_t response_size = lin_transmit(response, FMI3_LS_BUS_LIN_FRAME_PART_RESPONSE, 5, payload, 4);
    fmi3LsBusLinOperationBusError error;
    double time;

    TEST_ASSERT_EQUAL_INT(0, start(&importer));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, header, header_size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1 + 10 * BIT));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, response, response_size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    for (size_t node = 0; node < 3; node += 1) {
        error = bus_error(&importer, node, &time);
        TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_LIN_BUS_ERROR_CODE_IDENTIFIER_PARITY_ERROR, error.errorCode);
        TEST_ASSERT(CLOSE(time, 0.1 + 10 * BIT + 50 * BIT));
        TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, node, FMI3_LS_BUS_LIN_OP_BUS_ERROR));
        TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, node, FMI3_LS_BUS_LIN_OP_TRANSMIT));
    }
    TEST_ASSERT_EQUAL_INT(0, importer.warnings);
    importer_stop(&importer);
    return 0;
}


/* Injected errors: SYNCH_FIELD_ERROR applies to the next Header (to the responders), CHECKSUM_ERROR to the next
   Response (to the commander). */
int test_lin_injected_errors(void) {
    importer_t importer;
    unsigned char header[32], response[32];
    const size_t header_size = lin_transmit(header, FMI3_LS_BUS_LIN_FRAME_PART_HEADER, 5, NULL, 0);
    const size_t response_size = lin_transmit(response, FMI3_LS_BUS_LIN_FRAME_PART_RESPONSE, 5, payload, 4);

    TEST_ASSERT_EQUAL_INT(0, start(&importer));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_set_error(&importer, FMI3_LS_BUS_LIN_BUS_ERROR_CODE_SYNCH_FIELD_ERROR));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, header, header_size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_LIN_BUS_ERROR_CODE_SYNCH_FIELD_ERROR, bus_error(&importer, 1, NULL).errorCode);
    TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_LIN_BUS_ERROR_CODE_SYNCH_FIELD_ERROR, bus_error(&importer, 2, NULL).errorCode);
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 0, FMI3_LS_BUS_LIN_OP_BUS_ERROR));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_LIN_OP_TRANSMIT));      /* not delivered */

    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_set_error(&importer, FMI3_LS_BUS_LIN_BUS_ERROR_CODE_CHECKSUM_ERROR));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, header, header_size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2 + HEADER));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 1, FMI3_LS_BUS_LIN_OP_TRANSMIT));      /* the Header passes */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, response, response_size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.3));
    TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_LIN_BUS_ERROR_CODE_CHECKSUM_ERROR, bus_error(&importer, 0, NULL).errorCode);
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 0, FMI3_LS_BUS_LIN_OP_TRANSMIT));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_LIN_OP_CONFIRM));
    importer_stop(&importer);
    return 0;
}


/* Configuration errors: no NODE_TYPE, two commanders; a combined frame part gets a Format Error. */
int test_lin_configuration_errors(void) {
    importer_t importer;
    unsigned char header[32];
    size_t size = lin_transmit(header, FMI3_LS_BUS_LIN_FRAME_PART_HEADER, 5, NULL, 0);

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, LIN_RESOURCES, LIN_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3Error, importer_send(&importer, 0, header, size));
    TEST_ASSERT(strstr(importer.last, "NODE_TYPE") != NULL);
    importer_stop(&importer);

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, LIN_RESOURCES, LIN_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, node_type(&importer, 0, FMI3_LS_BUS_LIN_NODE_TYPE_LIN_COMMANDER));
    TEST_ASSERT_EQUAL_INT(fmi3Error, node_type(&importer, 1, FMI3_LS_BUS_LIN_NODE_TYPE_LIN_COMMANDER));
    TEST_ASSERT(strstr(importer.last, "both LIN_COMMANDER") != NULL);
    importer_stop(&importer);

    TEST_ASSERT_EQUAL_INT(0, start(&importer));
    size = lin_transmit(header, FMI3_LS_BUS_LIN_FRAME_PART_HEADER | FMI3_LS_BUS_LIN_FRAME_PART_RESPONSE, 5, payload,
                        4);
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, header, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 0, FMI3_LS_BUS_OP_FORMAT_ERROR));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_LIN_OP_TRANSMIT));
    importer_stop(&importer);
    return 0;
}


int test_lin_wakeup(void) {
    importer_t importer;
    const unsigned char wakeup[] = { 0x41, 0, 0, 0, 8, 0, 0, 0 };

    TEST_ASSERT_EQUAL_INT(0, start(&importer));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 2, wakeup, sizeof(wakeup)));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 0, FMI3_LS_BUS_LIN_OP_WAKEUP));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 1, FMI3_LS_BUS_LIN_OP_WAKEUP));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 2, FMI3_LS_BUS_LIN_OP_WAKEUP));
    importer_stop(&importer);
    return 0;
}
