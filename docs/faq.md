# FAQ

## The instantiation fails: "The Bus Simulation needs the Event Mode"

The importer instantiates the FMU with `eventModeUsed = false`. The `Tx_Clock`s are countdown clocks, which tick in
Event Mode only: use an importer that supports the Event Mode (FMPy: `simulate_fmu(..., use_event_mode=True)`).

## "The instantiationToken ... does not match the one of the FMU"

The `modelDescription.xml` and `resources/fmu_bus.txt` of the FMU come from two different generations: generate the
FMU again rather than editing it.

## "fmi3SetBinary ... is not allowed" or "the Rx_Data ... is set while its Rx_Clock is not active"

The importer calls a function in a state where FMI 3.0 does not allow it, or sets the `Rx_Data` before activating
its `Rx_Clock`. See the rules in [Integrate the Bus Simulation](integration-guide.md) and the table of the
[FMI interface](fmi-interface.md#states).

## Warning "the Tx_Clock of ... ticks, but no tick was announced at that time"

The importer ticks a `Tx_Clock` the FMU did not announce: it should tick it at the time given by
`fmi3GetIntervalDecimal`. The `Tx_Data` is read anyway.

## Warning "the step ends at ..., after the tick of the Tx_Clock of ..."

The importer steps past a tick announced: the operations of that tick reach the node late. Step up to the earliest
tick announced.

## "the operations to deliver to ... need ... bytes, more than the maxSize"

The operations due at the same time for a node do not fit its `Tx_Data`: raise `maxSize` in the description (the
whole bus, or the node).

## The simulation stops on "incompatible bit rates", "transmits before ..."

A Network FMU breaks a rule of the bus. Fix the Network FMU, or set the parameter `STRICT` to `false`: the rule
broken is then a warning, and the operation is answered with a `Format Error`.

## The numbers of the messages of the FMU have a decimal comma

The messages follow the locale of the importer, which the FMU never changes (FMI 3.0). The configuration of the FMU
is read with a decimal dot whatever the locale.

## May I distribute the FMUs I generate?

Yes, under terms of your choice, thanks to the exception of the runtime (`RUNTIME-EXCEPTION.md`), provided that the
runtime they contain is unmodified, or modified with its source code made available under the same license. See
[FMI interface](fmi-interface.md#licenses).
