#include <stdint.h>
#include <string.h>

#include "fmi3LsBus.h"

#include "importer.h"
#include "test.h"

/*
 * Every engine receives pseudo-random operations, well-formed or not, from random nodes at random times, with resets
 * in between: the runtime must answer without crashing (run under AddressSanitizer with FMU_BUS_SANITIZE). A simulation
 * error stops the instance, which is started again.
 */

static uint32_t state = 12345;

static uint32_t next(void) {
    state = state * 1103515245u + 12345u;
    return (state >> 8) & 0xFFFFFF;
}


/* An operation of the bus type: a known op code with the right total length, or random bytes. */
static size_t random_operation(unsigned char *buffer, size_t capacity) {
    static const fmi3UInt32 codes[] = { 0x01, 0x10, 0x11, 0x12, 0x20, 0x30, 0x31, 0x40, 0x41, 0x42, 0x50, 0x99 };
    const size_t size = 8 + next() % 64;
    fmi3LsBusOperationHeader header;

    for (size_t i = 0; i < size && i < capacity; i += 1)
        buffer[i] = (unsigned char)next();
    header.opCode = codes[next() % (sizeof(codes) / sizeof(codes[0]))];
    header.length = (next() % 8 == 0) ? (fmi3LsBusOperationLength)next() : (fmi3LsBusOperationLength)size;
    memcpy(buffer, &header, sizeof(header));
    /* booleans and small enumerations at the start of the arguments most of the time */
    for (size_t i = 8; i < size && i < 16; i += 1) {
        if (next() % 2)
            buffer[i] = (unsigned char)(next() % 4);
    }
    return size;
}


static int fuzz(const char *resources, const char *token, size_t nb_nodes) {
    importer_t importer;
    unsigned char operation[128];
    size_t ticks = 0;

    if (importer_start(&importer, resources, token, nb_nodes))
        return 1;
    for (int i = 0; i < 400; i += 1) {
        const size_t node = next() % nb_nodes;
        const size_t size = random_operation(operation, sizeof(operation));
        fmi3Status status = importer_send(&importer, node, operation, size);

        if (status == fmi3OK && next() % 3 == 0)
            status = importer_set_error(&importer, (int)(next() % 40) - 4);
        if (status == fmi3OK)
            status = importer_run(&importer, importer.time + (next() % 1000) * 1e-6);
        if (status == fmi3OK && next() % 50 == 0)
            status = importer_reset(&importer) ? fmi3Error : fmi3OK;
        if (status != fmi3OK) {
            for (size_t n = 0; n < nb_nodes; n += 1)
                ticks += importer.nb_ticks[n];
            importer_stop(&importer);
            if (importer_start(&importer, resources, token, nb_nodes))
                return 1;
        }
    }
    for (size_t n = 0; n < nb_nodes; n += 1)
        ticks += importer.nb_ticks[n];
    fmi3Terminate(importer.instance);
    importer_stop(&importer);
    return ticks == 0;          /* the bus answered at least some operations */
}


int test_robustness_random_operations(void) {
    TEST_ASSERT_EQUAL_INT(0, fuzz(TEST_DATA_DIR "/ideal/", "{test-ideal}", 3));
    TEST_ASSERT_EQUAL_INT(0, fuzz(TEST_DATA_DIR "/can/", "{test-can}", 3));
    TEST_ASSERT_EQUAL_INT(0, fuzz(TEST_DATA_DIR "/lin/", "{test-lin}", 3));
    TEST_ASSERT_EQUAL_INT(0, fuzz(TEST_DATA_DIR "/ethernet/", "{test-ethernet}", 3));
    TEST_ASSERT_EQUAL_INT(0, fuzz(TEST_DATA_DIR "/ethernet_p2p/", "{test-ethernet-p2p}", 2));
    TEST_ASSERT_EQUAL_INT(0, fuzz(TEST_DATA_DIR "/flexray/", "{test-flexray}", 3));
    return 0;
}
