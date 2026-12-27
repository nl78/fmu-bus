# Conformance

## Standards and versions

| Standard | Version | In the FMU |
|---|---|---|
| FMI | 3.0 (headers of `include/fmi3`) | Co-Simulation, `hasEventMode="true"`, state machine of FMI 3.0.2 §2.3 and §4.2 |
| FMI-LS-BUS | 1.3.0-rc.1, the latest version (no 1.3.0 yet) | `extra/org.fmi-standard.fmi-ls-bus/fmi-ls-manifest.xml`: `fmi-ls-version="1.3.0-rc.1"`, `isBusSimulationFMU="true"` |
| MIME types (LS-BUS §5.3.4) | CAN `1.0.0`; LIN, FlexRay, Ethernet `1.0.0-rc.1` | `mimeType` of the `Rx_Data` and `Tx_Data` |

The version of LS-BUS and the MIME types are checked by the tests against the headers compiled into the runtime.

## FMI-LS-BUS

| Requirement | |
|---|---|
| Network Abstraction: `Rx_Data`/`Rx_Clock` inputs, `Tx_Data` output, `Tx_Clock` | yes: `Rx_Clock` triggered, `Tx_Clock` countdown (time-based) |
| Bus Terminals (`org.fmi-ls-bus.network-terminal`) and Configuration Terminals | yes; an Ethernet Segment Terminal groups the Bus Terminals of an Ethernet bus |
| Configuration of a Bus Simulation: `BusNotifications`, FlexRay `DeliveryOnBoundary` | `output`, `constant` |
| Bus notifications: Confirm, Bus Error, Arbitration Lost | yes, with `busNotifications` |
| Format Error for a malformed operation | yes, it holds the bytes of the operation |
| The Bus Simulation does not forward the configuration of the nodes | yes |
| Failure injection | left by LS-BUS to the Bus Simulation: `ErrorInjection` is an extension of fmu-bus |

## FMI 3.0

| Feature | |
|---|---|
| State machine | a function called in a state where it is not allowed answers `fmi3Error`; `fmi3Error` moves the FMU to *Terminated* |
| Clocked variables | set and read in Initialization Mode, or in Event Mode while their clock is active |
| Strings | UTF-8, also the resource path on Windows |
| Locale | the configuration is read with a decimal dot whatever the locale; the FMU never changes the locale of the importer |
| Not supported | Model Exchange, Scheduled Execution, FMU state, `fmi3GetIntervalFraction` (see [Limitations](limitations.md)) |

## Validation

| Check | Run by |
|---|---|
| FMPy: `validate_fmu` (XML schema of FMI 3.0 and its rules), one FMU per bus type | the integration tests |
| Checker of the FMU Manipulation Toolbox: FMI 3.0 and FMI-LS-BUS, one FMU per bus type | the integration tests |
| The networks of the [demo](demo.md): the Network FMUs of fmi-ls-bus-examples in FMU Containers of the toolbox, compared with the reference Bus Simulation of the examples | the integration tests, `demo/compare.py` |
| A master algorithm written with FMPy (`examples/fmpy_master.py`) | the integration tests |
| The native tests of each engine, under AddressSanitizer and UndefinedBehaviorSanitizer; fuzzing of the configuration and of the sequences of FMI calls | CI |
