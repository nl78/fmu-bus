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

## Terminals

`terminalsAndIcons/terminalsAndIcons.xml` declares one Bus Terminal (`org.fmi-ls-bus.network-terminal`, matching rule
`org.fmi-ls-bus.transceiver`) per node, with a nested Configuration Terminal for its constants. The Bus Terminals of an
Ethernet bus are grouped by an Ethernet Segment Terminal named after the FMU.

## Icon

The FMU carries the logo of fmu-bus as its icon: `terminalsAndIcons/icon.png` (256 × 256, FMI 3.0 §2.4.10).

## Licenses

The FMU contains the runtime of fmu-bus, under the GNU General Public License version 3, compiled with the headers of
FMI 3.0 and FMI-LS-BUS, under the BSD 2-Clause License. Their licenses are in `documentation/licenses/`:

| File | |
|---|---|
| `LICENSE.md` | the notice of fmu-bus (GPL version 3) |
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

Two times closer than 10⁻¹⁰ s are the same time instant.

## Errors of the simulation

`fmi3Error` stops the simulation, with a message in the category `logStatusError`, when:

- the operations due for a node exceed the `maxSize` of its `Tx_Data`, or an `Rx_Data` exceeds its `maxSize`;
- the Network FMUs break a rule of the bus that the simulation cannot go on with (incompatible bit rates, missing
  configuration...), as described with each bus.

A malformed operation (unknown op code, wrong length, invalid argument) is not an error of the simulation: the FMU
answers its sender with a `Format Error` that holds the bytes of the operation.

## Logging

| Category | Content |
|---|---|
| `logStatusError` | Errors, always sent. |
| `logStatusWarning` | Warnings, always sent: corrupt operations, ignored values, suspicious timing of the importer. |
| `logEvents` | Operations received and delivered, arbitrations, errors of the bus; sent once `fmi3SetDebugLogging` enables the category (or every category). |
