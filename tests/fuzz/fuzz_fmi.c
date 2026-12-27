#include <stdint.h>
#include <string.h>

#include "fmi3Functions.h"
#include "fmi3LsBus.h"

/*
 * Fuzzing of the FMI API: the input is a sequence of FMI calls, allowed or not in the current state, on a Bus
 * Simulation of one of the configurations of the native tests (tests/unit/data). Rx_Data holds operations with a
 * valid header (op code and length) and random arguments. Whatever the sequence: no crash, no leak, no undefined
 * behavior (run under the sanitizers).
 */

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static const struct {
    const char  *directory;
    const char  *token;
    size_t      nb_nodes;
} configurations[] = {
    { "ideal",          "{test-ideal}",         3 },
    { "ideal_can",      "{test-ideal-can}",     3 },
    { "ideal_ethernet", "{test-ideal-ethernet}", 2 },
    { "can",            "{test-can}",           3 },
    { "can_lenient",    "{test-can-lenient}",   3 },
    { "lin",            "{test-lin}",           3 },
    { "ethernet",       "{test-ethernet}",      3 },
    { "ethernet_p2p",   "{test-ethernet-p2p}",  2 },
    { "flexray",        "{test-flexray}",       3 },
    { "flexray_end",    "{test-flexray-end}",   2 },
};

#define NB_CONFIGURATIONS   (sizeof(configurations) / sizeof(configurations[0]))

typedef struct {
    const uint8_t   *data;
    size_t          size;
    size_t          offset;
} input_t;


static unsigned next(input_t *input) {
    return (input->offset < input->size) ? input->data[input->offset++] : 0;
}


/* One operation in buffer: an op code of the ranges of LS-BUS, its length, random arguments. */
static size_t operation(input_t *input, unsigned char *buffer, size_t capacity) {
    static const fmi3UInt32 op_codes[] = { 0x01, 0x10, 0x11, 0x12, 0x20, 0x30, 0x31, 0x40, 0x41, 0x42, 0x50, 0x60 };
    fmi3LsBusOperationHeader header;
    size_t length = sizeof(header) + next(input) % 48;

    if (length > capacity)
        length = capacity;
    header.opCode = op_codes[next(input) % (sizeof(op_codes) / sizeof(op_codes[0]))];
    header.length = (fmi3LsBusOperationLength)length;
    if (next(input) % 16 == 0)
        header.length = (fmi3LsBusOperationLength)(next(input) * 7);         /* sometimes a wrong length */
    memcpy(buffer, &header, sizeof(header));
    for (size_t i = sizeof(header); i < length; i += 1)
        buffer[i] = (unsigned char)next(input);
    return length;
}


int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    input_t input = { data, size, 0 };
    const size_t which = next(&input) % NB_CONFIGURATIONS;
    const size_t nb_nodes = configurations[which].nb_nodes;
    char resources[1024];
    fmi3Instance instance;
    double time = 0.0;

    strcpy(resources, FUZZ_DATA_DIR "/");
    strcat(resources, configurations[which].directory);
    strcat(resources, "/");
    instance = fmi3InstantiateCoSimulation("fuzz", configurations[which].token, resources, fmi3False,
                                           next(&input) & 1, fmi3True, fmi3False, NULL, 0, NULL, NULL, NULL);
    if (!instance)
        return 0;

    for (unsigned calls = 0; input.offset < input.size && calls < 512; calls += 1) {
        const unsigned call = next(&input) % 12;
        const fmi3ValueReference node = (fmi3ValueReference)(next(&input) % (nb_nodes + 1));   /* +1: unknown */
        const fmi3Clock active = (next(&input) % 4) ? fmi3ClockActive : fmi3ClockInactive;
        fmi3Boolean flags[3];
        fmi3Float64 last;

        switch (call) {
        case 0: {
            const fmi3ValueReference vr = 4 * node + 1;
            fmi3SetClock(instance, &vr, 1, &active);
            break;
        }
        case 1: {
            unsigned char buffer[300];
            size_t length = 0;
            const unsigned nb = 1 + next(&input) % 4;
            const fmi3ValueReference vr = 4 * node;
            fmi3Binary value = buffer;

            for (unsigned i = 0; i < nb; i += 1)
                length += operation(&input, buffer + length, sizeof(buffer) - length);
            fmi3SetBinary(instance, &vr, 1, &length, &value, 1);
            break;
        }
        case 2: {
            fmi3Boolean need, terminate, nominals, values, defined;
            fmi3Float64 next_time;
            fmi3UpdateDiscreteStates(instance, &need, &terminate, &nominals, &values, &defined, &next_time);
            break;
        }
        case 3:
            fmi3EnterStepMode(instance);
            break;
        case 4: {
            const double step = (next(&input) + 1) * 1e-5 * (1 + next(&input) % 100);
            if (fmi3DoStep(instance, time, step, fmi3True, &flags[0], &flags[1], &flags[2], &last) == fmi3OK)
                time += step;
            break;
        }
        case 5:
            fmi3EnterEventMode(instance);
            break;
        case 6:
            for (size_t i = 0; i <= nb_nodes; i += 1) {
                const fmi3ValueReference vr = (fmi3ValueReference)(4 * i + 3);
                fmi3Float64 interval;
                fmi3IntervalQualifier qualifier;
                fmi3GetIntervalDecimal(instance, &vr, 1, &interval, &qualifier);
            }
            break;
        case 7: {
            const fmi3ValueReference vr_clock = 4 * node + 3, vr_data = 4 * node + 2;
            fmi3Binary value;
            size_t length;
            fmi3SetClock(instance, &vr_clock, 1, &active);
            fmi3GetBinary(instance, &vr_data, 1, &length, &value, 1);
            break;
        }
        case 8: {
            const fmi3ValueReference vr = 100;
            const fmi3Int32 value = (fmi3Int32)next(&input) - 8;
            fmi3SetInt32(instance, &vr, 1, &value, 1);
            break;
        }
        case 9:
            fmi3Reset(instance);
            time = 0.0;
            break;
        case 10:
            fmi3EnterInitializationMode(instance, fmi3False, 0.0, 0.0, fmi3False, 0.0);
            fmi3ExitInitializationMode(instance);
            break;
        default:
            fmi3Terminate(instance);
            break;
        }
    }
    fmi3FreeInstance(instance);
    return 0;
}
