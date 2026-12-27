#include <stdio.h>
#include <string.h>

#include "fmi3Functions.h"
#include "fmi3LsBus.h"

#include "bus.h"
#include "importer.h"
#include "test.h"

/*
 * The runtime driven through its FMI API, as an importer does, with the ideal engine (tests/unit/data/ideal):
 * Node 1 (VR 0-3), Node2 (VR 4-7), Node3 (VR 8-11, Tx_Data of 16 bytes), error input VR 100.
 */

#define RESOURCES   TEST_DATA_DIR "/ideal/"
#define TOKEN       "{test-ideal}"

typedef struct {
    int     errors;
    int     warnings;
    char    last[1024];
} log_t;


static void log_message(fmi3InstanceEnvironment environment, fmi3Status status, fmi3String category,
                        fmi3String message) {
    log_t *log = environment;

    (void)category;
    if (status == fmi3Error)
        log->errors += 1;
    if (status == fmi3Warning)
        log->warnings += 1;
    snprintf(log->last, sizeof(log->last), "%s", message);
}


static fmi3Instance instantiate(log_t *log, const char *token, fmi3Boolean event_mode_used) {
    memset(log, 0, sizeof(*log));
    return fmi3InstantiateCoSimulation("bus", token, RESOURCES, fmi3False, fmi3False, event_mode_used, fmi3False,
                                       NULL, 0, log, log_message, NULL);
}


static int update_discrete_states(fmi3Instance instance) {
    fmi3Boolean need_update, terminate, nominals, values, next_defined;
    fmi3Float64 next;

    return fmi3UpdateDiscreteStates(instance, &need_update, &terminate, &nominals, &values, &next_defined, &next)
           != fmi3OK;
}


static int initialize(fmi3Instance instance) {
    if (fmi3EnterInitializationMode(instance, fmi3False, 0.0, 0.0, fmi3False, 0.0) != fmi3OK)
        return 1;
    if (fmi3ExitInitializationMode(instance) != fmi3OK)   /* to the Event Mode */
        return 1;
    if (update_discrete_states(instance))
        return 1;
    return fmi3EnterStepMode(instance) != fmi3OK;
}


static int step_to_event(fmi3Instance instance, double from, double to) {
    fmi3Boolean event_needed, terminate, early_return;
    fmi3Float64 last;

    if (fmi3DoStep(instance, from, to - from, fmi3True, &event_needed, &terminate, &early_return, &last) != fmi3OK)
        return 1;
    return fmi3EnterEventMode(instance) != fmi3OK;
}


/* An operation of 12 bytes: header and 4 bytes of payload. */
static void make_operation(unsigned char *buffer, fmi3UInt32 op_code, const char *payload) {
    fmi3LsBusOperationHeader header;

    header.opCode = op_code;
    header.length = 12;
    memcpy(buffer, &header, sizeof(header));
    memcpy(buffer + sizeof(header), payload, 4);
}


static int set_rx(fmi3Instance instance, fmi3ValueReference vr_clock, fmi3ValueReference vr_data,
                  const unsigned char *data, size_t size) {
    const fmi3Clock active = fmi3ClockActive;
    const fmi3Binary value = data;

    if (fmi3SetClock(instance, &vr_clock, 1, &active) != fmi3OK)
        return 1;
    return fmi3SetBinary(instance, &vr_data, 1, &size, &value, 1) != fmi3OK;
}


static int get_interval(fmi3Instance instance, fmi3ValueReference vr, double *interval,
                        fmi3IntervalQualifier *qualifier) {
    return fmi3GetIntervalDecimal(instance, &vr, 1, interval, qualifier) != fmi3OK;
}


static fmi3Status get_tx(fmi3Instance instance, fmi3ValueReference vr_clock, fmi3ValueReference vr_data,
                         fmi3Binary *data, size_t *size) {
    const fmi3Clock active = fmi3ClockActive;

    if (fmi3SetClock(instance, &vr_clock, 1, &active) != fmi3OK)
        return fmi3Error;
    return fmi3GetBinary(instance, &vr_data, 1, size, data, 1);
}


int test_bus_instantiate(void) {
    log_t log;
    fmi3Instance instance;

    TEST_ASSERT(instantiate(&log, "{other}", fmi3True) == NULL);
    TEST_ASSERT(strstr(log.last, "instantiationToken") != NULL);
    TEST_ASSERT(instantiate(&log, TOKEN, fmi3False) == NULL);
    TEST_ASSERT(strstr(log.last, "eventModeUsed") != NULL);
    TEST_ASSERT(fmi3InstantiateModelExchange("bus", TOKEN, RESOURCES, fmi3False, fmi3False, &log, log_message) == NULL);

    instance = instantiate(&log, TOKEN, fmi3True);
    TEST_ASSERT(instance != NULL);
    TEST_ASSERT_EQUAL_INT(0, log.errors);
    {
        /* BusNotifications of the Configuration Terminals: Node 1 and Node2 have one, Node3 none */
        const fmi3ValueReference vrs[] = { 12, 13 };
        const fmi3ValueReference none = 11;
        fmi3Boolean values[2] = { fmi3False, fmi3False };

        TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3GetBoolean(instance, vrs, 2, values, 2));
        TEST_ASSERT(values[0] && values[1]);
        TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3GetBoolean(instance, &none, 1, values, 1));
        {
            const fmi3ValueReference constant = 14;     /* Boolean constant of the configuration */
            values[0] = fmi3False;
            TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3GetBoolean(instance, &constant, 1, values, 1));
            TEST_ASSERT(values[0]);
        }
    }
    fmi3FreeInstance(instance);
    return 0;
}


/* Node 1 transmits at 0.1 s: the ideal bus announces a tick at once on the Tx_Clock of the others. */
int test_bus_ideal_delivery(void) {
    log_t log;
    fmi3Instance instance = instantiate(&log, TOKEN, fmi3True);
    unsigned char operation[12];
    fmi3Binary data;
    size_t size;
    double interval;
    fmi3IntervalQualifier qualifier;

    TEST_ASSERT(instance != NULL);
    TEST_ASSERT_EQUAL_INT(0, initialize(instance));
    TEST_ASSERT_EQUAL_INT(0, step_to_event(instance, 0.0, 0.1));
    TEST_ASSERT_EQUAL_INT(0, get_interval(instance, 7, &interval, &qualifier));
    TEST_ASSERT_EQUAL_INT(fmi3IntervalNotYetKnown, qualifier);
    {
        const fmi3ValueReference vr_time = 99;             /* the independent variable */
        fmi3Float64 time = -1.0;
        TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3GetFloat64(instance, &vr_time, 1, &time, 1));
        TEST_ASSERT(time == 0.1);
    }
    make_operation(operation, 0x10, "abcd");
    TEST_ASSERT_EQUAL_INT(0, set_rx(instance, 1, 0, operation, sizeof(operation)));
    TEST_ASSERT_EQUAL_INT(0, update_discrete_states(instance));

    TEST_ASSERT_EQUAL_INT(0, get_interval(instance, 3, &interval, &qualifier));        /* not to the sender */
    TEST_ASSERT_EQUAL_INT(fmi3IntervalNotYetKnown, qualifier);
    TEST_ASSERT_EQUAL_INT(0, get_interval(instance, 7, &interval, &qualifier));
    TEST_ASSERT_EQUAL_INT(fmi3IntervalChanged, qualifier);
    TEST_ASSERT(interval == 0.0);
    TEST_ASSERT_EQUAL_INT(0, get_interval(instance, 7, &interval, &qualifier));
    TEST_ASSERT_EQUAL_INT(fmi3IntervalUnchanged, qualifier);
    TEST_ASSERT_EQUAL_INT(0, get_interval(instance, 11, &interval, &qualifier));
    TEST_ASSERT_EQUAL_INT(fmi3IntervalChanged, qualifier);

    /* Next super-dense time instant: the Tx_Clock of Node2 ticks */
    TEST_ASSERT_EQUAL_INT(fmi3OK, get_tx(instance, 7, 6, &data, &size));
    TEST_ASSERT_EQUAL_INT(sizeof(operation), size);
    TEST_ASSERT(memcmp(data, operation, size) == 0);
    TEST_ASSERT_EQUAL_INT(fmi3OK, get_tx(instance, 11, 10, &data, &size));
    TEST_ASSERT_EQUAL_INT(sizeof(operation), size);
    TEST_ASSERT_EQUAL_INT(0, update_discrete_states(instance));

    /* Delivered: nothing more to announce (Tx_Data cannot be read any more: its clock is inactive) */
    TEST_ASSERT_EQUAL_INT(0, get_interval(instance, 7, &interval, &qualifier));
    TEST_ASSERT_EQUAL_INT(fmi3IntervalNotYetKnown, qualifier);

    TEST_ASSERT_EQUAL_INT(0, log.errors);
    TEST_ASSERT_EQUAL_INT(0, log.warnings);
    fmi3FreeInstance(instance);
    return 0;
}


/* A truncated operation is answered by a Format Error to its sender, holding its bytes. */
int test_bus_format_error(void) {
    log_t log;
    fmi3Instance instance = instantiate(&log, TOKEN, fmi3True);
    unsigned char operation[12];
    fmi3LsBusOperationFormatError error;
    fmi3Binary data;
    size_t size;
    double interval;
    fmi3IntervalQualifier qualifier;

    TEST_ASSERT(instance != NULL);
    TEST_ASSERT_EQUAL_INT(0, initialize(instance));
    TEST_ASSERT_EQUAL_INT(0, step_to_event(instance, 0.0, 0.1));
    make_operation(operation, 0x10, "abcd");
    TEST_ASSERT_EQUAL_INT(0, set_rx(instance, 5, 4, operation, 10));      /* 10 of the 12 bytes */
    TEST_ASSERT_EQUAL_INT(0, get_interval(instance, 7, &interval, &qualifier));
    TEST_ASSERT_EQUAL_INT(fmi3IntervalChanged, qualifier);
    TEST_ASSERT_EQUAL_INT(0, get_interval(instance, 3, &interval, &qualifier));
    TEST_ASSERT_EQUAL_INT(fmi3IntervalNotYetKnown, qualifier);            /* nothing forwarded */
    TEST_ASSERT_EQUAL_INT(0, update_discrete_states(instance));

    TEST_ASSERT_EQUAL_INT(fmi3OK, get_tx(instance, 7, 6, &data, &size));
    TEST_ASSERT_EQUAL_INT(sizeof(error) + 10, size);
    memcpy(&error, data, sizeof(error));
    TEST_ASSERT_EQUAL_INT(FMI3_LS_BUS_OP_FORMAT_ERROR, error.header.opCode);
    TEST_ASSERT_EQUAL_INT(sizeof(error) + 10, error.header.length);
    TEST_ASSERT_EQUAL_INT(10, error.dataLength);
    TEST_ASSERT(memcmp(data + sizeof(error), operation, 10) == 0);
    TEST_ASSERT_EQUAL_INT(1, log.warnings);

    fmi3FreeInstance(instance);
    return 0;
}


/* Two operations of 12 bytes for Node3 in the same tick do not fit in its Tx_Data of 16 bytes. */
int test_bus_tx_overflow(void) {
    log_t log;
    fmi3Instance instance = instantiate(&log, TOKEN, fmi3True);
    unsigned char operations[24];
    fmi3Binary data;
    size_t size;

    TEST_ASSERT(instance != NULL);
    TEST_ASSERT_EQUAL_INT(0, initialize(instance));
    TEST_ASSERT_EQUAL_INT(0, step_to_event(instance, 0.0, 0.1));
    make_operation(operations, 0x10, "abcd");
    make_operation(operations + 12, 0x10, "efgh");
    TEST_ASSERT_EQUAL_INT(0, set_rx(instance, 1, 0, operations, sizeof(operations)));
    TEST_ASSERT_EQUAL_INT(0, update_discrete_states(instance));

    TEST_ASSERT_EQUAL_INT(fmi3OK, get_tx(instance, 7, 6, &data, &size));
    TEST_ASSERT_EQUAL_INT(24, size);
    TEST_ASSERT_EQUAL_INT(fmi3Error, get_tx(instance, 11, 10, &data, &size));
    TEST_ASSERT(strstr(log.last, "maxSize 16") != NULL);

    fmi3FreeInstance(instance);
    return 0;
}


/* The events are logged only once fmi3SetDebugLogging enabled the category logEvents (or every category). */
int test_bus_debug_logging(void) {
    log_t log;
    fmi3Instance instance = instantiate(&log, TOKEN, fmi3True);
    unsigned char operation[12];
    const fmi3String events = "logEvents";
    const fmi3String errors = "logStatusError";
    int messages;

    TEST_ASSERT(instance != NULL);
    TEST_ASSERT_EQUAL_INT(0, initialize(instance));
    TEST_ASSERT_EQUAL_INT(0, step_to_event(instance, 0.0, 0.1));
    make_operation(operation, 0x10, "abcd");
    memset(log.last, 0, sizeof(log.last));
    TEST_ASSERT_EQUAL_INT(0, set_rx(instance, 1, 0, operation, sizeof(operation)));
    TEST_ASSERT_EQUAL_INT(0, update_discrete_states(instance));
    TEST_ASSERT(log.last[0] == '\0');                                       /* nothing logged */

    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3SetDebugLogging(instance, fmi3True, 1, &errors));
    TEST_ASSERT_EQUAL_INT(0, set_rx(instance, 1, 0, operation, sizeof(operation)));
    TEST_ASSERT_EQUAL_INT(0, update_discrete_states(instance));
    TEST_ASSERT(log.last[0] == '\0');                                       /* logEvents not enabled */

    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3SetDebugLogging(instance, fmi3True, 1, &events));
    TEST_ASSERT_EQUAL_INT(0, set_rx(instance, 1, 0, operation, sizeof(operation)));
    TEST_ASSERT_EQUAL_INT(0, update_discrete_states(instance));
    TEST_ASSERT(strstr(log.last, "received from 'Node 1'") != NULL || strstr(log.last, "delivery") != NULL);

    messages = log.errors + log.warnings;
    TEST_ASSERT_EQUAL_INT(0, messages);
    fmi3FreeInstance(instance);
    return 0;
}


int test_bus_reset(void) {
    log_t log;
    fmi3Instance instance = instantiate(&log, TOKEN, fmi3True);
    unsigned char operation[12];
    const fmi3ValueReference vr_error = 100;
    fmi3Int32 value = 3;
    double interval;
    fmi3IntervalQualifier qualifier;

    TEST_ASSERT(instance != NULL);
    TEST_ASSERT_EQUAL_INT(0, initialize(instance));
    TEST_ASSERT_EQUAL_INT(0, step_to_event(instance, 0.0, 0.1));
    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3SetInt32(instance, &vr_error, 1, &value, 1));
    make_operation(operation, 0x10, "abcd");
    TEST_ASSERT_EQUAL_INT(0, set_rx(instance, 1, 0, operation, sizeof(operation)));
    TEST_ASSERT_EQUAL_INT(0, update_discrete_states(instance));

    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3Reset(instance));
    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3GetInt32(instance, &vr_error, 1, &value, 1));
    TEST_ASSERT_EQUAL_INT(0, value);
    TEST_ASSERT_EQUAL_INT(0, initialize(instance));
    TEST_ASSERT_EQUAL_INT(0, step_to_event(instance, 0.0, 0.1));
    TEST_ASSERT_EQUAL_INT(0, get_interval(instance, 7, &interval, &qualifier));
    TEST_ASSERT_EQUAL_INT(fmi3IntervalNotYetKnown, qualifier);       /* the pending delivery is gone */

    fmi3FreeInstance(instance);
    return 0;
}


/* A function called in a state where FMI 3.0 does not allow it answers fmi3Error, and the FMU is Terminated: only
   fmi3Reset brings it back. */
int test_bus_state_machine(void) {
    log_t log;
    fmi3Instance instance = instantiate(&log, TOKEN, fmi3True);
    const fmi3ValueReference vr_rx_clock = 1, vr_rx_data = 0, vr_tx_data = 2, vr_error = 100;
    const fmi3Clock active = fmi3ClockActive;
    const unsigned char bytes[12] = { 0 };
    const fmi3Binary value = bytes;
    const size_t size = sizeof(bytes);
    const fmi3Int32 error = 1;
    fmi3Binary data;
    size_t data_size;
    double interval;
    fmi3IntervalQualifier qualifier;

    TEST_ASSERT(instance != NULL);
    /* Instantiated: no clock, no step, no Exit Initialization */
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3SetClock(instance, &vr_rx_clock, 1, &active));
    TEST_ASSERT(strstr(log.last, "fmi3SetClock is not allowed in Instantiated") != NULL);
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3EnterStepMode(instance));      /* Terminated */
    TEST_ASSERT(strstr(log.last, "not allowed in Terminated") != NULL);
    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3Reset(instance));

    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3SetInt32(instance, &vr_error, 1, &error, 1));   /* start value */
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3ExitInitializationMode(instance));
    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3Reset(instance));

    /* Step Mode: no clock, no interval, no clocked variable, no discrete input (Event Mode is used) */
    TEST_ASSERT_EQUAL_INT(0, initialize(instance));
    TEST_ASSERT_EQUAL_INT(fmi3Error, get_interval(instance, 3, &interval, &qualifier) ? fmi3Error : fmi3OK);
    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3Reset(instance));
    TEST_ASSERT_EQUAL_INT(0, initialize(instance));
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3SetInt32(instance, &vr_error, 1, &error, 1));
    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3Reset(instance));
    TEST_ASSERT_EQUAL_INT(0, initialize(instance));
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3GetBinary(instance, &vr_tx_data, 1, &data_size, &data, 1));
    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3Reset(instance));

    /* Event Mode: a clocked variable needs its clock */
    TEST_ASSERT_EQUAL_INT(0, initialize(instance));
    TEST_ASSERT_EQUAL_INT(0, step_to_event(instance, 0.0, 0.1));
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3SetBinary(instance, &vr_rx_data, 1, &size, &value, 1));
    TEST_ASSERT(strstr(log.last, "Rx_Clock is not active") != NULL);
    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3Reset(instance));
    TEST_ASSERT_EQUAL_INT(0, initialize(instance));
    TEST_ASSERT_EQUAL_INT(0, step_to_event(instance, 0.0, 0.1));
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3GetBinary(instance, &vr_tx_data, 1, &data_size, &data, 1));
    TEST_ASSERT(strstr(log.last, "Tx_Clock is not active") != NULL);
    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3Reset(instance));

    /* Terminate: from Event Mode or Step Mode; then getters only */
    TEST_ASSERT_EQUAL_INT(0, initialize(instance));
    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3Terminate(instance));
    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3GetInt32(instance, &vr_error, 1, (fmi3Int32 *)&error, 1));
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3Terminate(instance));
    fmi3FreeInstance(instance);
    return 0;
}


/* A NULL instance answers fmi3Error, without crashing. */
int test_bus_null_instance(void) {
    const fmi3ValueReference vr = 0;
    fmi3Float64 value;
    fmi3Boolean flag;
    fmi3Float64 time;
    const fmi3Clock clock = fmi3True;

    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3SetDebugLogging(NULL, fmi3True, 0, NULL));
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3EnterInitializationMode(NULL, fmi3False, 0.0, 0.0, fmi3False, 0.0));
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3GetFloat64(NULL, &vr, 1, &value, 1));
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3GetUInt8(NULL, &vr, 1, NULL, 1));
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3SetClock(NULL, &vr, 1, &clock));
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3DoStep(NULL, 0.0, 0.1, fmi3True, &flag, &flag, &flag, &time));
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3Terminate(NULL));
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3Reset(NULL));
    fmi3FreeInstance(NULL);
    return 0;
}


/* An instance whose engine could not be created again by fmi3Reset answers fmi3Error, until a fmi3Reset succeeds. */
int test_bus_unusable_instance(void) {
    log_t log;
    fmi3Instance instance = instantiate(&log, TOKEN, fmi3True);
    const fmi3ValueReference vr_error = 100;
    fmi3Int32 value;

    TEST_ASSERT(instance != NULL);
    ((bus_t *)instance)->unusable = true;               /* as after a failed fmi3Reset */
    TEST_ASSERT_EQUAL_INT(fmi3Error, fmi3GetInt32(instance, &vr_error, 1, &value, 1));
    TEST_ASSERT(strstr(log.last, "unusable") != NULL);
    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3Reset(instance));
    TEST_ASSERT_EQUAL_INT(fmi3OK, fmi3GetInt32(instance, &vr_error, 1, &value, 1));
    fmi3FreeInstance(instance);
    return 0;
}


/* The ideal bus of a CAN network keeps the Configuration and the Status of the nodes, and forwards the frames. */
int test_bus_ideal_keeps_the_configuration(void) {
    importer_t importer;
    const unsigned char configuration[] = { 0x40, 0, 0, 0, 13, 0, 0, 0, 0x01, 0x20, 0xA1, 0x07, 0x00 };
    const unsigned char status[] = { 0x41, 0, 0, 0, 9, 0, 0, 0, 0x01 };
    unsigned char operation[12];

    make_operation(operation, 0x10, "abcd");
    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, TEST_DATA_DIR "/ideal_can/", "{test-ideal-can}", 3));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, configuration, sizeof(configuration)));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, status, sizeof(status)));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, operation, sizeof(operation)));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1));
    for (size_t node = 1; node < 3; node += 1) {
        TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, node, 0x40));
        TEST_ASSERT_EQUAL_INT(0, importer_count(&importer, node, 0x41));
        TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, node, 0x10));
    }
    TEST_ASSERT_EQUAL_INT(0, importer.errors);
    importer_stop(&importer);
    return 0;
}


/* The ideal bus of an Ethernet network sends its own Configuration at its start and keeps the ones of the nodes. */
int test_bus_ideal_ethernet_configuration(void) {
    importer_t importer;
    const unsigned char configuration[] = { 0x40, 0, 0, 0, 23, 0, 0, 0, 0x00, 0x00, 11, 0,
                                            '1', '0', '0', 'B', 'A', 'S', 'E', '-', 'T', '1', 0 };
    const unsigned char *received;

    TEST_ASSERT_EQUAL_INT(0, importer_start(&importer, TEST_DATA_DIR "/ideal_ethernet/", "{test-ideal-ethernet}", 2));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_send(&importer, 0, configuration, sizeof(configuration)));
    TEST_ASSERT_EQUAL_INT(fmi3OK, importer_run(&importer, 0.1));
    for (size_t node = 0; node < 2; node += 1) {
        TEST_ASSERT_EQUAL_INT(1, importer_count(&importer, node, 0x40));      /* the one of the bus only */
        received = importer_find(&importer, node, 0x40, 0, NULL);
        TEST_ASSERT(strcmp((const char *)received + 12, "10BASE-T1S") == 0);
    }
    importer_stop(&importer);
    return 0;
}
