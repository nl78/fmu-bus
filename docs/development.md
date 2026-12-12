# Development

## Layout

| Path | Content |
|---|---|
| `runtime/` | C runtime: FMI 3.0 entry points (`fmi3.c`), configuration (`config.c`), scheduler of deliveries and timers (`scheduler.c`), instance (`bus.c`), one engine per bus type (`engine_*.c`) |
| `include/fmi3`, `include/ls-bus` | headers of FMI 3.0 and FMI-LS-BUS `v1.3.0-rc.1`, copied, not edited |
| `fmu_bus/` | Python package: schema and checks of the description, generator, command line tool |
| `tests/unit/` | native tests (CTest), with a minimal importer (`importer.c`) |
| `tests/generator/` | tests of the generator (pytest) |
| `tests/integration/` | the generated FMUs in the FMU Manipulation Toolbox (checker, container) |

## Engines

An engine implements `engine_t` (`runtime/engine.h`): `create`, `destroy`, `receive` (an operation received from a Bus
Terminal) and `timer` (a timer it set is due). It answers with `bus_deliver()` (an operation for the `Tx_Data` of a Bus
Terminal at a given time) and `bus_timer()` (wake up at a given time, through the `Tx_Clock` of a Bus Terminal).
Returning `ENGINE_FORMAT_ERROR` answers the sender with a Format Error, `ENGINE_ERROR` stops the simulation.

## Runtime configuration

The generator writes `resources/fmu_bus.txt`, read when the FMU is instantiated (lines starting with `#` are comments
but the first one):

```
# Version 1
<instantiationToken>
<bus type>
<VR of ErrorInjection, or -1>
<bus notifications: 0 or 1>
<NB parameters>, then <NAME> <VALUE> per line
<NB Boolean constants>, then <VR> <0|1> per line
<NB Bus Terminals>, then per line:
<VR Rx_Data> <VR Rx_Clock> <VR Tx_Data> <VR Tx_Clock> <VR BusNotifications> <maxSize Rx_Data> <maxSize Tx_Data> <NAME>
```

## Tests

```
ctest --test-dir build                          # native tests
pip install -e '.[test]' && pytest tests/generator
pip install -e '.[integration]' && pytest       # with the FMU Manipulation Toolbox and FMPy
```

The native tests also run under AddressSanitizer and UndefinedBehaviorSanitizer:

```
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DFMU_BUS_SANITIZE=ON
cmake --build build-asan && ./build-asan/fmu_bus_tests
```

## Documentation

```
pip install -e '.[docs]'
mkdocs serve
```
