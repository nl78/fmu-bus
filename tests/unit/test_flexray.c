#include <math.h>
#include <string.h>

#include "fmi3LsBusFlexRay.h"

#include "importer.h"
#include "test.h"

/*
 * FlexRay engine driven by the test importer (tests/unit/data/flexray: 3 nodes, bus notifications, delivery on the
 * slot boundary; tests/unit/data/flexray_end: delivery at the end of the frame). Cluster of the tests: macrotick 1 µs,
 * cycle 5 ms, 2 cycles per iteration, 10 static slots of 50 µs (action point 2 µs), then 100 minislots of 10 µs (action
 * point 1 µs), dynamic slot idle time 1 µs. The communication starts at 1 ms. A frame of 8 bytes takes
 * (11 + 1 + 10 · 16 + 2) bits = 17.4 µs at 10 Mbit/s, i.e. 2 minislots with the idle time.
 */

#define FR_RESOURCES    TEST_DATA_DIR "/flexray/"
#define FR_TOKEN        "{test-flexray}"
#define T_START         0.001
#define CLOSE(a, b)     (fabs((a) - (b)) < 1e-9)

static const uint8_t payload[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };


static fmi3Status configure(importer_t *importer, size_t node, fmi3UInt16 minislots) {
    fmi3LsBusFlexRayOperationConfiguration op;

    memset(&op, 0, sizeof(op));
    op.header.opCode = FMI3_LS_BUS_FLEXRAY_OP_CONFIGURATION;
    op.header.length = sizeof(op);
    op.parameterType = FMI3_LS_BUS_FLEXRAY_CONFIG_PARAM_TYPE_FLEXRAY_CONFIG;
    op.flexRayConfig.macrotickDuration = 1000;
    op.flexRayConfig.macroticksPerCycle = 5000;
    op.flexRayConfig.cycleCountMax = 1;
    op.flexRayConfig.actionPointOffset = 2;
    op.flexRayConfig.staticSlotLength = 50;
    op.flexRayConfig.numberOfStaticSlots = 10;
    op.flexRayConfig.staticPayloadLength = 32;
    op.flexRayConfig.minislotActionPointOffset = 1;
    op.flexRayConfig.numberOfMinislots = minislots;
    op.flexRayConfig.minislotLength = 10;
    op.flexRayConfig.maximumDynamicPayloadLength = 64;
    op.flexRayConfig.dynamicSlotIdleTime = 1;
    op.flexRayConfig.coldstartNode = (node == 0) ? FMI3_LS_BUS_FLEXRAY_CONFIG_PARAM_COLDSTART_NODE_TYPE_TT_D_COLDSTART_NODE
                                                 : FMI3_LS_BUS_FLEXRAY_CONFIG_PARAM_COLDSTART_NODE_TYPE_NONE;
    return importer_send(importer, node, &op, sizeof(op));
}


static fmi3Status start_communication(importer_t *importer, size_t node) {
    fmi3LsBusFlexRayOperationStartCommunication op;

    op.header.opCode = FMI3_LS_BUS_FLEXRAY_OP_START_COMMUNICATION;
    op.header.length = sizeof(op);
    op.startTime = 1000000;                         /* 1 ms */
    return importer_send(importer, node, &op, sizeof(op));
}


static size_t fr_transmit(unsigned char *buffer, fmi3LsBusFlexRayCycleId cycle, fmi3LsBusFlexRaySlotId slot,
                          uint8_t first) {
    fmi3LsBusFlexRayOperationTransmit op;

    memset(&op, 0, sizeof(op));
    op.header.opCode = FMI3_LS_BUS_FLEXRAY_OP_TRANSMIT;
    op.header.length = sizeof(op) + 8;
    op.cycleId = cycle;
    op.slotId = slot;
    op.channel = FMI3_LS_BUS_FLEXRAY_CHANNEL_A;
    op.dataLength = 8;
    memcpy(buffer, &op, sizeof(op));
    memcpy(buffer + sizeof(op), payload, 8);
    buffer[sizeof(op)] = first;
    return sizeof(op) + 8;
}


/* Configured nodes 1 and 2 (Node3 is not), started by Node1 at 0.5 ms, in Event Mode at 0.6 ms. */
static int start(importer_t *importer, const char *resources, const char *token, size_t nb_nodes) {
    if (importer_start(importer, resources, token, nb_nodes) || configure(importer, 0, 100) != fmi3OK ||
        configure(importer, 1, 100) != fmi3OK || importer_run(importer, 0.0005) != fmi3OK ||
        start_communication(importer, 0) != fmi3OK)
        return 1;
    return importer_run(importer, 0.0006) != fmi3OK;
}


static const unsigned char *frame(const importer_t *importer, size_t node, size_t n, double *time) {
    return importer_find(importer, node, FMI3_LS_BUS_FLEXRAY_OP_TRANSMIT, n, time);
}


/* Static slot 3 of cycle 0: action point at 1.102 ms, delivered with its Confirm at the end of the slot (1.15 ms). The
   Start Communication went to the other nodes. */
int test_flexray_static_slot(void) {
    importer_t importer;
    unsigned char operation[64];
    const size_t size = fr_transmit(operation, 0, 3, 0xAA);
    double time;

    TEST_ASSERT_EQUAL_INT(0, start(&importer, FR_RESOURCES, FR_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 1, FMI3_LS_BUS_FLEXRAY_OP_START_COMMUNICATION));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 2, FMI3_LS_BUS_FLEXRAY_OP_START_COMMUNICATION));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 0, FMI3_LS_BUS_FLEXRAY_OP_START_COMMUNICATION));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.002));
    TEST_ASSERT(frame(&importer, 1, 0, &time) != NULL);
    TEST_ASSERT(CLOSE(time, T_START + 3 * 50e-6));
    TEST_ASSERT(memcmp(frame(&importer, 2, 0, NULL), operation, size) == 0);
    TEST_ASSERT(importer_find(&importer, 0, FMI3_LS_BUS_FLEXRAY_OP_CONFIRM, 0, &time) != NULL);
    TEST_ASSERT(CLOSE(time, T_START + 3 * 50e-6));
    TEST_ASSERT_EQUAL_INT(0, importer.errors);
    TEST_ASSERT_EQUAL_INT(0, importer.warnings);
    importer_stop(&importer);
    return 0;
}


/* Without DeliveryOnBoundary: at the end of the frame (action point + 17.4 µs). */
int test_flexray_delivery_at_end_of_frame(void) {
    importer_t importer;
    unsigned char operation[64];
    const size_t size = fr_transmit(operation, 0, 3, 0xAA);
    double time;

    TEST_ASSERT_EQUAL_INT(0, start(&importer, TEST_DATA_DIR "/flexray_end/", "{test-flexray-end}", 2));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.002));
    TEST_ASSERT(frame(&importer, 1, 0, &time) != NULL);
    TEST_ASSERT(CLOSE(time, T_START + 2 * 50e-6 + 2e-6 + 17.4e-6));
    importer_stop(&importer);
    return 0;
}


/* Last is best; a Transmit after the action point goes to the next iteration (10 ms later). */
int test_flexray_last_is_best(void) {
    importer_t importer;
    unsigned char first[64], second[64];
    const size_t size = fr_transmit(first, 0, 3, 0x01);
    double time;

    fr_transmit(second, 0, 3, 0x02);
    TEST_ASSERT_EQUAL_INT(0, start(&importer, FR_RESOURCES, FR_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, first, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.0007));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, second, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.00112));              /* after the action point */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, first, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.02));
    TEST_ASSERT_EQUAL_INT(2, importer_count(&importer, 1, FMI3_LS_BUS_FLEXRAY_OP_TRANSMIT));
    TEST_ASSERT(frame(&importer, 1, 0, &time)[sizeof(fmi3LsBusFlexRayOperationTransmit)] == 0x02);
    TEST_ASSERT(CLOSE(time, T_START + 3 * 50e-6));
    TEST_ASSERT(frame(&importer, 1, 1, &time)[sizeof(fmi3LsBusFlexRayOperationTransmit)] == 0x01);
    TEST_ASSERT(CLOSE(time, T_START + 0.010 + 3 * 50e-6));
    importer_stop(&importer);
    return 0;
}


static size_t fr_transmit_on(unsigned char *buffer, fmi3LsBusFlexRaySlotId slot, uint8_t first,
                             fmi3LsBusFlexRayChannel channel) {
    fmi3LsBusFlexRayOperationTransmit op;
    const size_t size = fr_transmit(buffer, 0, slot, first);

    memcpy(&op, buffer, sizeof(op));
    op.channel = channel;
    memcpy(buffer, &op, sizeof(op));
    return size;
}


/* Frames of a node on channels A and B are distinct; a Transmit replaces, and a Cancel withdraws, the frames waiting
   on a channel that overlaps its own. */
int test_flexray_channels(void) {
    importer_t importer;
    unsigned char a[64], b[64], ab[64];
    size_t size;
    fmi3LsBusFlexRayOperationCancel cancel;

    cancel.header.opCode = FMI3_LS_BUS_FLEXRAY_OP_CANCEL;
    cancel.header.length = sizeof(cancel);
    cancel.cycleId = 0;
    cancel.slotId = 3;
    cancel.channel = FMI3_LS_BUS_FLEXRAY_CHANNEL_B;

    TEST_ASSERT_EQUAL_INT(0, start(&importer, FR_RESOURCES, FR_TOKEN, 3));
    size = fr_transmit_on(a, 3, 0x01, FMI3_LS_BUS_FLEXRAY_CHANNEL_A);
    fr_transmit_on(b, 3, 0x02, FMI3_LS_BUS_FLEXRAY_CHANNEL_B);
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, a, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, b, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.002));
    TEST_ASSERT_EQUAL_INT(2, importer_count(&importer, 1, FMI3_LS_BUS_FLEXRAY_OP_TRANSMIT));      /* A and B */

    fr_transmit_on(ab, 3, 0x05, FMI3_LS_BUS_FLEXRAY_CHANNEL_A | FMI3_LS_BUS_FLEXRAY_CHANNEL_B);
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, a, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, b, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, ab, size));                        /* replaces both */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.012));
    TEST_ASSERT_EQUAL_INT(3, importer_count(&importer, 1, FMI3_LS_BUS_FLEXRAY_OP_TRANSMIT));
    TEST_ASSERT(frame(&importer, 1, 2, NULL)[sizeof(fmi3LsBusFlexRayOperationTransmit)] == 0x05);

    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, ab, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, &cancel, sizeof(cancel)));         /* B overlaps A|B */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.03));
    TEST_ASSERT_EQUAL_INT(3, importer_count(&importer, 1, FMI3_LS_BUS_FLEXRAY_OP_TRANSMIT));
    TEST_ASSERT_EQUAL_INT(0, importer.warnings);
    importer_stop(&importer);
    return 0;
}


/* Two nodes in the same slot and channel: SYNTAX_ERROR to every node, TX_CONFLICT for the senders. */
int test_flexray_conflict(void) {
    importer_t importer;
    unsigned char operation[64];
    const size_t size = fr_transmit(operation, 0, 3, 0xAA);
    fmi3LsBusFlexRayOperationBusError error;

    TEST_ASSERT_EQUAL_INT(0, start(&importer, FR_RESOURCES, FR_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.002));
    for (size_t node = 0; node < 3; node += 1) {
        memcpy(&error, importer_find(&importer, node, FMI3_LS_BUS_FLEXRAY_OP_BUS_ERROR, 0, NULL), sizeof(error));
        TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_FLEXRAY_BUSERROR_PARAM_SYNTAX_ERROR |
                              (node < 2 ? FMI3_LS_BUS_FLEXRAY_BUSERROR_PARAM_TX_CONFLICT : 0), error.errorFlags);
        TEST_ASSERT_EQUAL_INT(3, error.segmentIndicator);
    }
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 2, FMI3_LS_BUS_FLEXRAY_OP_TRANSMIT));
    importer_stop(&importer);
    return 0;
}


/* Dynamic segment (from 1.5 ms): slot 11 of Node1 takes 2 minislots, slot 12 is empty (1 minislot), slot 13 of Node2
   starts at 1.53 ms. Node2 sends first, then Node1: the action point of slot 13 moves. */
int test_flexray_dynamic_segment(void) {
    importer_t importer;
    unsigned char operation[64];
    size_t size;
    double time;

    TEST_ASSERT_EQUAL_INT(0, start(&importer, FR_RESOURCES, FR_TOKEN, 3));
    size = fr_transmit(operation, 0, 13, 0x13);
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.0014));
    size = fr_transmit(operation, 0, 11, 0x11);
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.002));

    TEST_ASSERT(frame(&importer, 2, 0, &time) != NULL);
    TEST_ASSERT(frame(&importer, 2, 0, NULL)[sizeof(fmi3LsBusFlexRayOperationTransmit)] == 0x11);
    TEST_ASSERT(CLOSE(time, 0.0015 + 20e-6));
    TEST_ASSERT(frame(&importer, 2, 1, &time) != NULL);
    TEST_ASSERT(frame(&importer, 2, 1, NULL)[sizeof(fmi3LsBusFlexRayOperationTransmit)] == 0x13);
    TEST_ASSERT(CLOSE(time, 0.0015 + 30e-6 + 20e-6));
    TEST_ASSERT(importer_find(&importer, 1, FMI3_LS_BUS_FLEXRAY_OP_CONFIRM, 0, &time) != NULL);
    TEST_ASSERT(CLOSE(time, 0.0015 + 50e-6));
    TEST_ASSERT_EQUAL_INT(0, importer.errors);
    importer_stop(&importer);
    return 0;
}


/* A dynamic frame that no longer fits in the segment (4 minislots here) waits for the next iteration. */
int test_flexray_dynamic_postponed(void) {
    importer_t importer;
    unsigned char operation[64];
    size_t size;
    double time;

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, FR_RESOURCES, FR_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, configure(&importer, 0, 4));
    TEST_ASSERT_EQUAL_INT(fmi3OK, configure(&importer, 1, 4));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.0005));
    TEST_ASSERT_EQUAL_INT(fmi3OK, start_communication(&importer, 0));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.0006));
    size = fr_transmit(operation, 0, 11, 0x11);
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    size = fr_transmit(operation, 0, 12, 0x12);                 /* minislots 3-4: fits */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, operation, size));
    size = fr_transmit(operation, 0, 13, 0x13);                 /* alone, slot 13 would fit in minislots 3-4 */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.02));
    TEST_ASSERT(frame(&importer, 2, 2, &time) != NULL);
    TEST_ASSERT(frame(&importer, 2, 2, NULL)[sizeof(fmi3LsBusFlexRayOperationTransmit)] == 0x13);
    TEST_ASSERT(CLOSE(time, 0.0015 + 0.010 + 10e-6 + 10e-6 + 20e-6));     /* next iteration: 11, 12 empty, 13 */
    importer_stop(&importer);
    return 0;
}


/* Cancel, and the errors of configuration: Transmit before the configuration, before the start, different
   configurations. */
int test_flexray_cancel_and_errors(void) {
    importer_t importer;
    unsigned char operation[64];
    const size_t size = fr_transmit(operation, 0, 3, 0xAA);
    fmi3LsBusFlexRayOperationCancel cancel;

    cancel.header.opCode = FMI3_LS_BUS_FLEXRAY_OP_CANCEL;
    cancel.header.length = sizeof(cancel);
    cancel.cycleId = 0;
    cancel.slotId = 3;
    cancel.channel = FMI3_LS_BUS_FLEXRAY_CHANNEL_A;
    TEST_ASSERT_EQUAL_INT(0, start(&importer, FR_RESOURCES, FR_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.0007));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, &cancel, sizeof(cancel)));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.002));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_FLEXRAY_OP_TRANSMIT));
    TEST_ASSERT_EQUAL_INT(fmi3Error, importer_send(&importer, 2, operation, size));
    TEST_ASSERT(strstr(importer.last, "before its FLEXRAY_CONFIG") != NULL);
    importer_stop(&importer);

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, FR_RESOURCES, FR_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, configure(&importer, 0, 100));
    TEST_ASSERT_EQUAL_INT(fmi3Error, importer_send(&importer, 0, operation, size));
    TEST_ASSERT(strstr(importer.last, "before the Start Communication") != NULL);
    importer_stop(&importer);

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, FR_RESOURCES, FR_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, configure(&importer, 0, 100));
    TEST_ASSERT_EQUAL_INT(fmi3Error, configure(&importer, 1, 50));
    TEST_ASSERT(strstr(importer.last, "differs from the one of the cluster") != NULL);
    importer_stop(&importer);
    return 0;
}


/* Two COLLISION_AVOIDANCE_SYMBOLs at once: only the one with the smallest Slot ID goes. */
int test_flexray_collision_avoidance_symbol(void) {
    importer_t importer;
    fmi3LsBusFlexRayOperationSymbol symbol;
    const unsigned char *received;

    memset(&symbol, 0, sizeof(symbol));
    symbol.header.opCode = FMI3_LS_BUS_FLEXRAY_OP_SYMBOL;
    symbol.header.length = sizeof(symbol);
    symbol.channel = FMI3_LS_BUS_FLEXRAY_CHANNEL_A | FMI3_LS_BUS_FLEXRAY_CHANNEL_B;
    symbol.type = FMI3_LS_BUS_FLEXRAY_SYMBOL_COLLISION_AVOIDANCE_SYMBOL;
    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, FR_RESOURCES, FR_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.0005));
    symbol.slotId = 5;
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_stage(&importer, 0, &symbol, sizeof(symbol)));
    symbol.slotId = 3;
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 1, &symbol, sizeof(symbol)));
    symbol.slotId = 4;                              /* later in the time instant, with a larger Slot ID: dropped */
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 2, &symbol, sizeof(symbol)));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.001));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_FLEXRAY_OP_SYMBOL));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 2, FMI3_LS_BUS_FLEXRAY_OP_SYMBOL));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 0, FMI3_LS_BUS_FLEXRAY_OP_SYMBOL));
    received = importer_find(&importer, 0, FMI3_LS_BUS_FLEXRAY_OP_SYMBOL, 0, NULL);
    TEST_ASSERT(received != NULL);
    memcpy(&symbol, received, sizeof(symbol));
    TEST_ASSERT_EQUAL_INT(3, symbol.slotId);
    importer_stop(&importer);
    return 0;
}


/* Injected masks: CONTENT_ERROR alone (not delivered), then VALID_FRAME | CONTENT_ERROR (delivered, with the error). */
int test_flexray_injected_errors(void) {
    importer_t importer;
    unsigned char operation[64];
    const size_t size = fr_transmit(operation, 0, 3, 0xAA);
    fmi3LsBusFlexRayOperationBusError error;

    TEST_ASSERT_EQUAL_INT(0, start(&importer, FR_RESOURCES, FR_TOKEN, 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_set_error(&importer, FMI3_LS_BUS_FLEXRAY_BUSERROR_PARAM_CONTENT_ERROR));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.002));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 1, FMI3_LS_BUS_FLEXRAY_OP_TRANSMIT));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 0, FMI3_LS_BUS_FLEXRAY_OP_BUS_ERROR));
    TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, 0, FMI3_LS_BUS_FLEXRAY_OP_CONFIRM));

    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_set_error(&importer, FMI3_LS_BUS_FLEXRAY_BUSERROR_PARAM_VALID_FRAME |
                                                                FMI3_LS_BUS_FLEXRAY_BUSERROR_PARAM_CONTENT_ERROR));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, size));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.02));
    TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, 1, FMI3_LS_BUS_FLEXRAY_OP_TRANSMIT));
    memcpy(&error, importer_find(&importer, 2, FMI3_LS_BUS_FLEXRAY_OP_BUS_ERROR, 1, NULL), sizeof(error));
    TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_FLEXRAY_BUSERROR_PARAM_VALID_FRAME |
                          FMI3_LS_BUS_FLEXRAY_BUSERROR_PARAM_CONTENT_ERROR, error.errorFlags);
    importer_stop(&importer);
    return 0;
}
