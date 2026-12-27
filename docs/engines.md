# Engines

An engine simulates one bus type. It implements `engine_t` (`runtime/engine.h`), and talks to the instance only
through the services of `runtime/bus.h`.

## Interface

```c
typedef struct engine_s {
    const char          *name;      /* bus type, as written in resources/fmu_bus.txt */
    engine_status_t     (*create)(struct bus_s *bus, void **state);
    void                (*destroy)(void *state);
    engine_status_t     (*receive)(struct bus_s *bus, void *state, size_t node, const unsigned char *operation,
                                   size_t size);
    engine_status_t     (*timer)(struct bus_s *bus, void *state, size_t node, long long id);
} engine_t;
```

| Function | Called | Does |
|---|---|---|
| `create` | at the instantiation and at each `fmi3Reset` | reads its parameters, allocates its state (`*state`, freed by `destroy` even when `create` fails), may deliver operations at the start (the Ethernet `Configuration`) |
| `destroy` | at `fmi3FreeInstance` and `fmi3Reset` | frees its state |
| `receive` | for each operation of an `Rx_Data` set while its `Rx_Clock` is active, in Event Mode, at the current time | one operation: its header is valid (`length` ≥ 8 and within the `Rx_Data`), its content is not checked yet |
| `timer` | when a timer it set is due | the work of that time: end of a frame, action point... |

| Status | Effect |
|---|---|
| `ENGINE_OK` | |
| `ENGINE_FORMAT_ERROR` | the bus answers the sender with a `Format Error` that holds the operation |
| `ENGINE_ERROR` | the call answers `fmi3Error`: the simulation stops |

The operation given to `receive` is valid during the call only: an engine copies what it keeps.

## Services of the bus

| Service | |
|---|---|
| `bus_deliver(bus, node, time, operation, size)` | an operation for the `Tx_Data` of `node` at `time` (≥ now); copied |
| `bus_timer(bus, node, time, id)` | call `timer(…, node, id)` at `time`; the `Tx_Clock` of `node` ticks then, to wake the importer up |
| `bus_cancel_timer(bus, id)` | remove every timer of this `id` |
| `bus_parameter_double(bus, name, default, &value)` | a parameter of `fmu_bus.txt` (decimal dot, whatever the locale) |
| `bus_rule_broken(bus, format, ...)` | a rule broken by a Network FMU: `ENGINE_ERROR` with an error, or, with `STRICT = 0`, `ENGINE_FORMAT_ERROR` with a warning |
| `bus_time`, `bus_nb_nodes`, `bus_node_name`, `bus_logger`, `bus_error_input`, `bus_notifications` | the current time, the Bus Terminals, the logger, `ErrorInjection`, `busNotifications` |

Logging: `LOGGER_ERROR`, `LOGGER_WARNING` (always sent) and `LOGGER_EVENT` (with `logEvents` only), with a
`const logger_t *logger = bus_logger(bus);` in scope.

## Invariants of the scheduler

- Two times closer than `scheduler_tolerance()` (10⁻¹⁰ s, or 10⁻¹⁵ of the time above 10⁵ s) are the same time
  instant. Compare times with `scheduler_is_due()`, never with `==`.
- Deliveries and timers are sorted by time, then by order of insertion: the operations of a node at the same time are
  concatenated in its `Tx_Data` in the order they were delivered. They must fit its `maxSize`, or the call answers
  `fmi3Error`.
- At each processing, the timers due run first, then the operations received (by order of Bus Terminal).
- The earliest delivery or timer of a node is announced on its `Tx_Clock`; an announced tick is never withdrawn (it
  may come with an empty `Tx_Data`). A timer must be set on the node whose `Tx_Clock` should wake the importer up.

Timer ids, per engine:

| Engine | Ids |
|---|---|
| CAN | 1: end of frame |
| LIN | 1: end of Header, 2: end of Response, 3: no Response |
| Ethernet | 100 + index of the sender: end of frame (point-to-point); 100: end of frame (multidrop) |
| FlexRay | 1: collision avoidance symbol; 1000 + id of the entry: action point of a frame |

## Add an engine

1. `runtime/engine_<bus>.c`: the functions and `const engine_t engine_<bus> = { "<BUS>", ... };`, declared in
   `runtime/engine.h`, listed in `engines[]` of `runtime/engine.c` and in `FMU_BUS_SOURCES` of `CMakeLists.txt`.
2. `fmu_bus/buses.py`: the `BusType` (error input, notifications, parameters with their defaults) and the MIME type;
   the bus type in the enum `bus` of `fmu_bus/schema/description.schema.json`.
3. Native tests: a configuration `tests/unit/data/<bus>/fmu_bus.txt`, `tests/unit/test_<bus>.c` driven by the test
   importer (`tests/unit/importer.h`), registered in `tests/unit/test.h`, `tests/unit/test_main.c` and
   `CMakeLists.txt`; the configuration in the list of `tests/fuzz/fuzz_fmi.c`.
4. Documentation: `docs/buses/<bus>.md` (in `mkdocs.yml`), its parameters in `docs/description.md` (checked by
   `tests/generator/test_buses.py`), the table of `docs/index.md`.

A skeleton, that forwards every operation at once:

```c
#include <stdlib.h>

#include "bus.h"
#include "engine.h"

typedef struct {
    double              rate;
} example_t;


static engine_status_t example_create(bus_t *bus, void **state) {
    example_t *example = calloc(1, sizeof(*example));

    *state = example;
    if (!example)
        return ENGINE_ERROR;
    return bus_parameter_double(bus, "EXAMPLE_BAUDRATE", 1e6, &example->rate) ? ENGINE_ERROR : ENGINE_OK;
}


static void example_destroy(void *state) {
    free(state);
}


static engine_status_t example_receive(bus_t *bus, void *state, size_t node, const unsigned char *operation,
                                       size_t size) {
    (void)state;
    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        if (i != node && bus_deliver(bus, i, bus_time(bus), operation, size))
            return ENGINE_ERROR;
    }
    return ENGINE_OK;
}


static engine_status_t example_timer(bus_t *bus, void *state, size_t node, long long id) {
    (void)bus; (void)state; (void)node; (void)id;
    return ENGINE_OK;
}


const engine_t engine_example = {
    "EXAMPLE",
    example_create,
    example_destroy,
    example_receive,
    example_timer,
};
```

## Update the headers of FMI-LS-BUS

1. Copy the headers of the new release into `include/ls-bus` (not edited), and write its tag in
   `include/ls-bus/VERSION`.
2. `fmu_bus/buses.py`: `LS_BUS_VERSION` and `MIME_TYPES`, from the specification; the table of the MIME types of the
   specification in `tests/generator/test_buses.py`, which checks both.
3. Build and run every test, the demo (`demo/compare.py`), and update the status in `docs/index.md`.

## Debugging

- `fmi3SetDebugLogging` with the category `logEvents` (FMPy: `debug_logging=True`) logs the operations received and
  delivered, the arbitrations and the errors of the bus.
- `./build/fmu_bus_tests <name>` runs one native test; the sanitizers build (`-DFMU_BUS_SANITIZE=ON`) finds the
  memory errors; the fuzz targets (`tests/fuzz`) run any operation and any sequence of FMI calls.
