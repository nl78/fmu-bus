# FMI interface

A generated FMU is an FMI 3.0 Co-Simulation FMU with `hasEventMode="true"` and
`canHandleVariableCommunicationStepSize="true"`; it cannot get or set its state. It must be instantiated with
`eventModeUsed = true`: its Tx clocks tick in Event Mode only. With FMPy, simulate with
`simulate_fmu(..., use_event_mode=True)`.

## Variables

| Variable | Value reference | Causality | Description |
|---|---|---|---|
| `time` | 0 | independent, Float64 | Simulation time: the independent variable that FMI 3.0 requires (§2.4.7.4). |

For each Bus Terminal `<node>`:

| Variable | Value reference | Causality | Description |
|---|---|---|---|
| `<node>.Rx_Data` | 10 + 5·i | input, clocked by `Rx_Clock` | Operations sent by the Network FMU. |
| `<node>.Rx_Clock` | 11 + 5·i | input, `triggered` | |
| `<node>.Tx_Data` | 12 + 5·i | output, clocked by `Tx_Clock` | Operations delivered to the Network FMU. |
| `<node>.Tx_Clock` | 13 + 5·i | input, `countdown` | Ticks when operations are due for the node. |
| `<node>.Configuration.BusNotifications` | 14 + 5·i | output, constant | `busNotifications` of the description. |
| `<node>.Configuration.DeliveryOnBoundary` | 10000 + i | output, constant | FlexRay only: `FLEXRAY_DELIVERY_ON_BOUNDARY`. |

`i` is the index of the Bus Terminal in `nodes`, from 0. The binaries have the MIME type of FMI-LS-BUS 1.3 of the bus
(`application/org.fmi-standard.fmi-ls-bus.can; version="1.0.0"` for CAN, `version="1.0.0-rc.1"` for LIN, Ethernet and
FlexRay) and the `maxSize` of the description.

For the network (but the ideal bus):

| Variable | Value reference | Causality | Description |
|---|---|---|---|
| `ErrorInjection` | 1 | input, Int32, discrete | Error applied to the next frame on the bus, whatever its sender; 0 = none. Its coding depends on the bus. |

`ErrorInjection` is taken into account once, when its value changes: to inject the same error again, set it to 0, then
to the error again.

| Bus | Value of `ErrorInjection` |
|---|---|
| CAN | Error Code of LS-BUS: 1 `BIT_ERROR` to 6 `BROKEN_ERROR_FRAME` |
| LIN | Error Code of LS-BUS: 1 `BIT_ERROR` to 9 `PHYSICAL_BUS_ERROR` |
| Ethernet | Error Code + 1: 1 `UNKNOWN`, 2 `MEDIUM_BUSY`, 3 `COLLISION` |
| FlexRay | Mask of Error Flags: 1 `VALID_FRAME`, 2 `SYNTAX_ERROR`, 4 `CONTENT_ERROR`, 8 `BOUNDARY_VIOLATION`, 16 `TX_CONFLICT` |

Other values are ignored with a warning. The effect of each error is described with its bus.

!!! note "An extension of fmu-bus"
    FMI-LS-BUS defines no variable to inject errors: it leaves the bus features of a Bus Simulation FMU, failure
    injection among them, to the Bus Simulation, which may expose its own variables. `ErrorInjection` and the coding
    of its values are specific to fmu-bus; the errors themselves reach the Network FMUs as the `Bus Error` operations
    of LS-BUS.

## Terminals

`terminalsAndIcons/terminalsAndIcons.xml` declares one Bus Terminal (`org.fmi-ls-bus.network-terminal`, matching rule
`org.fmi-ls-bus.transceiver`) per node, with a nested Configuration Terminal for its constants. The Bus Terminals of an
Ethernet bus are grouped by an Ethernet Segment Terminal named after the FMU.

## Icon

The FMU carries the logo of fmu-bus as its icon: `terminalsAndIcons/icon.png` (256 × 256, FMI 3.0 §2.4.10).

## Licenses

The FMU contains the runtime of fmu-bus, under the GNU General Public License version 3 with the *fmu-bus runtime
exception*, compiled with the headers of FMI 3.0 and FMI-LS-BUS, under the BSD 2-Clause License. The exception lets
you convey the generated FMUs, and the works that contain or use them, under terms of your choice, provided that their
runtime is unmodified, or modified with its source code made available under the same license (GPL version 3 with
the exception). The generator and the graphical interface remain under the GPL version 3 only.

The licenses are in `documentation/licenses/`:

| File | |
|---|---|
| `LICENSE.md` | the notice of fmu-bus (GPL version 3) |
| `RUNTIME-EXCEPTION.md` | the additional permission of the runtime |
| `COPYING` | the full text of the GNU General Public License version 3 |
| `fmi-ls-bus-LICENSE.txt` | the license of FMI-LS-BUS |
| `fmi3-LICENSE.txt` | the license of the headers of FMI 3.0 |

## Clocks and time

The FMU announces the next tick of each `Tx_Clock` with `fmi3GetIntervalDecimal`:

- `fmi3IntervalChanged` when the earliest delivery for the node differs from the tick it announced,
- `fmi3IntervalUnchanged` when the tick was announced,
- `fmi3IntervalNotYetKnown` when nothing is due for the node.

An announced tick is never withdrawn: it may come with an empty `Tx_Data`. The FMU also makes a node tick to wake up
at the end of a transmission. When the importer activates a `Tx_Clock`, `Tx_Data` holds every operation due at that
time. The operations of an `Rx_Data` are handled when it is set while its `Rx_Clock` is active, before any output is
read.

Two times closer than 10⁻¹⁰ s, or than 10⁻¹⁵ of the time above 10⁵ s, are the same time instant.

## States

The FMU follows the state machine of FMI 3.0 (§2.3, §4.2): a function called in a state where it is not allowed
answers `fmi3Error` with a message, and a function that answers `fmi3Error` moves the FMU to *Terminated*, where only
`fmi3Reset`, `fmi3FreeInstance`, `fmi3SetDebugLogging` and the getters remain allowed.

| Function | Allowed in |
|---|---|
| `fmi3EnterInitializationMode` | Instantiated |
| `fmi3ExitInitializationMode` | Initialization Mode (to the Event Mode) |
| `fmi3EnterStepMode`, `fmi3UpdateDiscreteStates`, `fmi3SetClock`, `fmi3GetClock` | Event Mode |
| `fmi3EnterEventMode`, `fmi3DoStep` (step size > 0) | Step Mode |
| `fmi3GetIntervalDecimal` | Initialization Mode, Event Mode |
| `fmi3Terminate` | Event Mode, Step Mode |
| `fmi3SetInt32` (`ErrorInjection`) | Instantiated, Initialization Mode, Event Mode |
| `fmi3SetBinary` (`Rx_Data`) | Initialization Mode, Event Mode while its `Rx_Clock` is active |
| `fmi3GetBinary` (`Rx_Data`, `Tx_Data`) | Initialization Mode, Event Mode while its clock is active |
| other getters | every state |

The importer activates the `Rx_Clock` before it sets the `Rx_Data` (FMI 3.0 §2.2.8.3: a clocked variable is set and
read while its clock is active).

## Errors of the simulation

`fmi3Error` stops the simulation, with a message in the category `logStatusError`, when:

- the operations due for a node exceed the `maxSize` of its `Tx_Data`, or an `Rx_Data` exceeds its `maxSize`;
- a function is called in a state where it is not allowed (above);
- the Network FMUs break a rule of the bus (incompatible bit rates, missing configuration...), as described with each
  bus, unless the parameter `STRICT` of the description is `false`: the rule broken is then a warning, and the
  operation is answered with a `Format Error`.

A malformed operation (unknown op code, wrong length, invalid argument) is not an error of the simulation: the FMU
answers its sender with a `Format Error` that holds the bytes of the operation.

## Logging

| Category | Content |
|---|---|
| `logStatusError` | Errors, always sent. |
| `logStatusWarning` | Warnings, always sent: corrupt operations, ignored values, suspicious timing of the importer. |
| `logEvents` | Operations received and delivered, arbitrations, errors of the bus; sent once `fmi3SetDebugLogging` enables the category (or every category). |
