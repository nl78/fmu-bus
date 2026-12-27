#include <math.h>
#include <string.h>

#include "fmi3LsBusCan.h"

#include "can_frame.h"
#include "importer.h"
#include "test.h"

/*
 * CAN engine driven by the test importer (tests/unit/data/can: 3 Bus Terminals, bus notifications, 500 kbit/s).
 */

#define CAN_RESOURCES   TEST_DATA_DIR "/can/"
#define CAN_TOKEN       "{test-can}"
#define RATE            500000.0
#define BIT             (1.0 / RATE)
#define CLOSE(a, b)     (fabs((a) - (b)) < 1e-9)

static const uint8_t payload[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };


static size_t cc_transmit(unsigned char *buffer, uint32_t id, const uint8_t *data, uint16_t length) {
    fmi3LsBusCanOperationCanTransmit op;

    op.header.opCode = FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT;
    op.header.length = (fmi3LsBusOperationLength)(sizeof(op) + length);
    op.id = id;
    op.ide = FMI3_LS_BUS_FALSE;
    op.rtr = FMI3_LS_BUS_FALSE;
    op.dataLength = length;
    memcpy(buffer, &op, sizeof(op));
    memcpy(buffer + sizeof(op), data, length);
    return sizeof(op) + length;
}


static double duration(uint32_t id, const uint8_t *data, size_t length) {
    can_frame_t frame;
    can_frame_bits_t bits;

    memset(&frame, 0, sizeof(frame));
    frame.type = CAN_FRAME_CC;
    frame.id = id;
    frame.data = data;
    frame.data_length = length;
    can_frame_bits(&frame, &bits);
    return bits.nominal * BIT;
}


static uint32_t id_of(const unsigned char *operation) {
    fmi3LsBusCanOperationConfirm op;     /* every operation with an ID starts with it */

    memcpy(&op, operation, sizeof(op));
    return op.id;
}


/* Node1 transmits: at the end of the frame, Node2 and Node3 receive it and Node1 gets its Confirm. */
int test_can_transmission(void) {
    importer_t importer;
    unsigned char operation[64];
    const size_t size = cc_transmit(operation, 0x123, payload, 8);
    const unsigned char *received;
    double time;

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, CAN_RESOURCES, CAN_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));

    for (size_t node = 1; node < 3; node += 1) {
        received = importer_find(&importer, node, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT, 0, &time);
        TEST_ASSERT(received != NULL);
        TEST_ASSERT(memcmp(received, operation, size) == 0);
        TEST_ASSERT(CLOSE(time, 0.1 + duration(0x123, payload, 8)));
    }
    received = importer_find(&importer, 0, FMI3_LS_BUS_CAN_OP_CONFIRM, 0, &time);
    TEST_ASSERT(received != NULL);
    TEST_ASSERT_EQUAL_INT(0x123, id_of(received));
    TEST_ASSERT(CLOSE(time, 0.1 + duration(0x123, payload, 8)));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 0, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT));
    TEST_ASSERT_EQUAL_INT(0, importer.errors);
    TEST_ASSERT_EQUAL_INT(0, importer.warnings);
    importer_stop(&importer);
    return 0;
}


/* Two frames at the same time: 0x100 wins, 0x200 is buffered and sent after the intermission. */
static int arbitration(bool discard) {
    importer_t importer;
    unsigned char low[64], high[64];
    const size_t size_low = cc_transmit(low, 0x200, payload, 8);
    const size_t size_high = cc_transmit(high, 0x100, payload, 8);
    const double end_high = 0.1 + duration(0x100, payload, 8);
    const double end_low = end_high + 3 * BIT + duration(0x200, payload, 8);
    double time;

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, CAN_RESOURCES, CAN_TOKEN, 3));
    if (discard) {
        const unsigned char configuration[] = { 0x40, 0, 0, 0, 10, 0, 0, 0,
                                                FMI3_LS_BUS_CAN_CONFIG_PARAM_TYPE_ARBITRATION_LOST_BEHAVIOR,
                                                FMI3_LS_BUS_CAN_CONFIG_PARAM_ARBITRATION_LOST_BEHAVIOR_DISCARD_AND_NOTIFY };
        TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, configuration, sizeof(configuration)));
    }
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, low, size_low));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, high, size_high));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));

    TEST_ASSERT(importer_find(&importer, 0, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT, 0, &time) != NULL);
    TEST_ASSERT(CLOSE(time, end_high));
    TEST_ASSERT(importer_find(&importer, 1, FMI3_LS_BUS_CAN_OP_CONFIRM, 0, &time) != NULL);
    TEST_ASSERT(CLOSE(time, end_high));
    if (discard) {
        const unsigned char *lost = importer_find(&importer, 0, FMI3_LS_BUS_CAN_OP_ARBITRATION_LOST, 0, &time);
        TEST_ASSERT(lost != NULL);
        TEST_ASSERT_EQUAL_INT(0x200, id_of(lost));
        TEST_ASSERT(CLOSE(time, end_high));
        TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT));
        TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 0, FMI3_LS_BUS_CAN_OP_CONFIRM));
    } else {
        TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 0, FMI3_LS_BUS_CAN_OP_ARBITRATION_LOST));
        TEST_ASSERT(importer_find(&importer, 1, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT, 0, &time) != NULL);
        TEST_ASSERT(CLOSE(time, end_low));
        TEST_ASSERT(importer_find(&importer, 0, FMI3_LS_BUS_CAN_OP_CONFIRM, 0, &time) != NULL);
        TEST_ASSERT(CLOSE(time, end_low));
    }
    TEST_ASSERT_EQUAL_INT(2 - discard, importer_count(&importer, 2, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT));
    TEST_ASSERT_EQUAL_INT(0, importer.errors);
    importer_stop(&importer);
    return 0;
}


int test_can_arbitration_buffer(void) {
    return arbitration(false);
}


int test_can_arbitration_discard(void) {
    return arbitration(true);
}


/* A frame sent while the bus is busy waits for the end of the frame and the intermission. */
int test_can_bus_busy(void) {
    importer_t importer;
    unsigned char first[64], second[64];
    const size_t size_first = cc_transmit(first, 0x300, payload, 8);
    const size_t size_second = cc_transmit(second, 0x001, payload, 8);
    const double end_first = 0.1 + duration(0x300, payload, 8);
    double time;

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, CAN_RESOURCES, CAN_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, first, size_first));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1 + 50 * BIT));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, second, size_second));     /* higher priority */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));

    TEST_ASSERT(importer_find(&importer, 2, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT, 0, &time) != NULL);
    TEST_ASSERT(CLOSE(time, end_first));
    TEST_ASSERT(importer_find(&importer, 2, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT, 1, &time) != NULL);
    TEST_ASSERT(CLOSE(time, end_first + 3 * BIT + duration(0x001, payload, 8)));
    importer_stop(&importer);
    return 0;
}


/* A frame of higher priority sent later in the time instant where an arbitration starts wins it. */
int test_can_arbitration_same_instant(void) {
    importer_t importer;
    unsigned char low[64], high[64];
    const size_t size_low = cc_transmit(low, 0x200, payload, 8);
    const size_t size_high = cc_transmit(high, 0x100, payload, 8);
    double time;

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, CAN_RESOURCES, CAN_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, low, size_low));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1));      /* Node1 announces its end of frame */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, high, size_high));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));

    TEST_ASSERT(importer_find(&importer, 2, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT, 0, &time) != NULL);
    TEST_ASSERT_EQUAL_INT(0x100, id_of(importer_find(&importer, 2, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT, 0, NULL)));
    TEST_ASSERT(CLOSE(time, 0.1 + duration(0x100, payload, 8)));
    TEST_ASSERT_EQUAL_INT(0x200, id_of(importer_find(&importer, 2, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT, 1, NULL)));
    importer_stop(&importer);
    return 0;
}


/* ErrorInjection = CRC_ERROR: the next frame gets a Bus Error, detected first by Node2; the value is used once. */
int test_can_injected_error(void) {
    importer_t importer;
    unsigned char operation[64];
    const size_t size = cc_transmit(operation, 0x123, payload, 8);
    fmi3LsBusCanOperationBusError error;
    const unsigned char *received;

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, CAN_RESOURCES, CAN_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_set_error(&importer, FMI3_LS_BUS_CAN_BUSERROR_PARAM_ERROR_CODE_CRC_ERROR));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.3));

    for (size_t node = 0; node < 3; node += 1) {
        received = importer_find(&importer, node, FMI3_LS_BUS_CAN_OP_BUS_ERROR, 0, NULL);
        TEST_ASSERT(received != NULL);
        memcpy(&error, received, sizeof(error));
        TEST_ASSERT_EQUAL_INT(0x123, error.id);
        TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_CAN_BUSERROR_PARAM_ERROR_CODE_CRC_ERROR, error.errorCode);
        TEST_ASSERT_EQUAL_INT(node == 0 ? FMI3_LS_BUS_TRUE : FMI3_LS_BUS_FALSE, error.isSender);
        TEST_ASSERT_EQUAL_INT(node == 1 ? FMI3_LS_BUS_CAN_BUSERROR_PARAM_ERROR_FLAG_PRIMARY_ERROR_FLAG
                                        : FMI3_LS_BUS_CAN_BUSERROR_PARAM_ERROR_FLAG_SECONDARY_ERROR_FLAG,
                              error.errorFlag);
        TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, node, FMI3_LS_BUS_CAN_OP_BUS_ERROR));
    }
    /* the frame in error is lost, the second one goes through */
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 1, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 0, FMI3_LS_BUS_CAN_OP_CONFIRM));
    importer_stop(&importer);
    return 0;
}


/* No other node can acknowledge: ACK_ERROR, detected by the sender. */
int test_can_ack_error(void) {
    importer_t importer;
    unsigned char operation[64];
    const size_t size = cc_transmit(operation, 0x123, payload, 8);
    const unsigned char bus_off[] = { 0x41, 0, 0, 0, 9, 0, 0, 0, FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_BUS_OFF };
    fmi3LsBusCanOperationBusError error;

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, CAN_RESOURCES, CAN_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, bus_off, sizeof(bus_off)));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 2, bus_off, sizeof(bus_off)));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, operation, size));     /* BUS_OFF: ignored */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));

    memcpy(&error, importer_find(&importer, 0, FMI3_LS_BUS_CAN_OP_BUS_ERROR, 0, NULL), sizeof(error));
    TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_CAN_BUSERROR_PARAM_ERROR_CODE_ACK_ERROR, error.errorCode);
    TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_CAN_BUSERROR_PARAM_ERROR_FLAG_PRIMARY_ERROR_FLAG, error.errorFlag);
    TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_TRUE, error.isSender);
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 0, FMI3_LS_BUS_CAN_OP_CONFIRM));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 2, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT));
    TEST_ASSERT_EQUAL_INT(1, importer.warnings);          /* the transmission of Node2 while BUS_OFF */
    importer_stop(&importer);
    return 0;
}


/* The winner of an arbitration that starts after the intermission goes BUS_OFF before it starts: the arbitration is
   done again without its frame. */
int test_can_bus_off_before_arbitration(void) {
    importer_t importer;
    unsigned char first[64], second[64], third[64];
    const size_t size1 = cc_transmit(first, 0x100, payload, 1);
    const size_t size2 = cc_transmit(second, 0x200, payload, 1);
    const size_t size3 = cc_transmit(third, 0x300, payload, 1);
    const unsigned char bus_off[] = { 0x41, 0, 0, 0, 9, 0, 0, 0, FMI3_LS_BUS_CAN_STATUS_PARAM_STATUS_KIND_BUS_OFF };
    const double end = 0.1 + duration(0x100, payload, 1);
    const unsigned char *received;
    double time;

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, CAN_RESOURCES, CAN_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_stage(&importer, 0, first, size1));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_stage(&importer, 1, second, size2));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 2, third, size3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, end));     /* Node2 won the next arbitration */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, bus_off, sizeof(bus_off)));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));

    TEST_ASSERT_EQUAL_INT(0, importer.errors);
    /* Node1 gets the frame of Node3 only, at the end of the arbitration done again; the frame of Node2 is lost */
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 0, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT));
    received = importer_find(&importer, 0, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT, 0, &time);
    TEST_ASSERT_EQUAL_INT(0x300, id_of(received));
    TEST_ASSERT(CLOSE(time, end + CAN_INTERMISSION_BITS * BIT + duration(0x300, payload, 1)));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 2, FMI3_LS_BUS_CAN_OP_CONFIRM));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_CAN_OP_CONFIRM));
    /* BUS_OFF, Node2 gets no more frames: only the one before */
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 1, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT));
    importer_stop(&importer);
    return 0;
}


/* Two nodes configure different baud rates: the simulation stops. */
int test_can_incompatible_baudrates(void) {
    importer_t importer;
    unsigned char configuration[] = { 0x40, 0, 0, 0, 13, 0, 0, 0, FMI3_LS_BUS_CAN_CONFIG_PARAM_TYPE_CAN_BAUDRATE,
                                      0, 0, 0, 0 };
    fmi3LsBusCanBaudrate baudrate = 250000;

    memcpy(configuration + 9, &baudrate, sizeof(baudrate));
    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, CAN_RESOURCES, CAN_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, configuration, sizeof(configuration)));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, configuration, sizeof(configuration)));
    baudrate = 500000;
    memcpy(configuration + 9, &baudrate, sizeof(baudrate));
    TEST_ASSERT_EQUAL_INT(fmi3Error, importer_send(&importer, 2, configuration, sizeof(configuration)));
    TEST_ASSERT(strstr(importer.last, "incompatible") != NULL);
    importer_stop(&importer);
    return 0;
}


/* STRICT = 0: a broken rule is a warning, the operation is answered with a Format Error, the simulation goes on. */
int test_can_lenient(void) {
    importer_t importer;
    unsigned char configuration[] = { 0x40, 0, 0, 0, 13, 0, 0, 0, FMI3_LS_BUS_CAN_CONFIG_PARAM_TYPE_CAN_BAUDRATE,
                                      0, 0, 0, 0 };
    fmi3LsBusCanBaudrate baudrate = 250000;
    unsigned char operation[64];
    const size_t size = cc_transmit(operation, 0x123, payload, 8);

    memcpy(configuration + 9, &baudrate, sizeof(baudrate));
    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, TEST_DATA_DIR "/can_lenient/", "{test-can-lenient}", 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, configuration, sizeof(configuration)));
    baudrate = 500000;
    memcpy(configuration + 9, &baudrate, sizeof(baudrate));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 2, configuration, sizeof(configuration)));
    TEST_ASSERT_EQUAL_INT(2, importer.warnings);          /* the broken rule, and the operation answered */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1));
    TEST_ASSERT_EQUAL_INT(0, importer.errors);
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 2, FMI3_LS_BUS_OP_FORMAT_ERROR));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 1, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT));   /* at 250 kbit/s */
    importer_stop(&importer);
    return 0;
}


/* A configured baud rate replaces the default one. */
int test_can_configured_baudrate(void) {
    importer_t importer;
    unsigned char configuration[] = { 0x40, 0, 0, 0, 13, 0, 0, 0, FMI3_LS_BUS_CAN_CONFIG_PARAM_TYPE_CAN_BAUDRATE,
                                      0, 0, 0, 0 };
    const fmi3LsBusCanBaudrate baudrate = 125000;
    unsigned char operation[64];
    const size_t size = cc_transmit(operation, 0x123, payload, 8);
    double time;

    memcpy(configuration + 9, &baudrate, sizeof(baudrate));
    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, CAN_RESOURCES, CAN_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, configuration, sizeof(configuration)));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    TEST_ASSERT(importer_find(&importer, 1, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT, 0, &time) != NULL);
    TEST_ASSERT(CLOSE(time, 0.1 + duration(0x123, payload, 8) * RATE / baudrate));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_CAN_OP_CONFIGURATION));  /* not forwarded */
    importer_stop(&importer);
    return 0;
}


/* Wakeup goes to every node but its sender; a malformed frame gets a Format Error. */
int test_can_wakeup_and_format_error(void) {
    importer_t importer;
    const unsigned char wakeup[] = { 0x42, 0, 0, 0, 8, 0, 0, 0 };
    unsigned char operation[64];
    fmi3LsBusCanOperationCanTransmit op;

    cc_transmit(operation, 0x123, payload, 8);
    memcpy(&op, operation, sizeof(op));
    op.dataLength = 9;                                      /* 9 bytes in a Classical CAN frame */
    op.header.length = sizeof(op) + 9;
    memcpy(operation, &op, sizeof(op));

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, CAN_RESOURCES, CAN_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, wakeup, sizeof(wakeup)));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, operation, sizeof(op) + 9));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 0, FMI3_LS_BUS_CAN_OP_WAKEUP));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 1, FMI3_LS_BUS_CAN_OP_WAKEUP));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 2, FMI3_LS_BUS_CAN_OP_WAKEUP));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 1, FMI3_LS_BUS_OP_FORMAT_ERROR));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 2, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT));
    importer_stop(&importer);
    return 0;
}


/* Without bus notifications: no Confirm, and no Bus Error even for an injected error. */
int test_can_without_notifications(void) {
    importer_t importer;
    unsigned char operation[64];
    const size_t size = cc_transmit(operation, 0x123, payload, 8);

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, TEST_DATA_DIR "/can_quiet/", "{test-can-quiet}", 2));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.2));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 1, FMI3_LS_BUS_CAN_OP_CAN_TRANSMIT));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 0, FMI3_LS_BUS_CAN_OP_CONFIRM));
    importer_stop(&importer);
    return 0;
}
