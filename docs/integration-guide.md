# Integrate the Bus Simulation

This page is for those who write or configure an importer (a master algorithm) that runs a Bus Simulation FMU of
fmu-bus with Network FMUs. With the FMU Container of the FMU Manipulation Toolbox, all of this is done for you: see
[Getting started](getting-started.md#use-it-in-a-simulation).

## The rules

1. **Instantiate with Event Mode**: `fmi3InstantiateCoSimulation(..., eventModeUsed = fmi3True, ...)`. Without it, the
   instantiation fails: the `Tx_Clock`s are countdown clocks, which tick in Event Mode only.
2. **After the initialization, the FMU is in Event Mode** (`fmi3ExitInitializationMode`). Call
   `fmi3UpdateDiscreteStates` to end the first time instant.
3. **Send to the bus**: for the Bus Terminal of the sender, activate its `Rx_Clock` *then* set its `Rx_Data`
   (`fmi3SetClock`, then `fmi3SetBinary`: a clocked variable is set while its clock is active), then
   `fmi3UpdateDiscreteStates`.
4. **Read the next ticks**: after each `fmi3UpdateDiscreteStates`, call `fmi3GetIntervalDecimal` on the `Tx_Clock` of
   every Bus Terminal. `fmi3IntervalChanged` gives a new tick at *now + interval*; `fmi3IntervalUnchanged` confirms
   the one announced; `fmi3IntervalNotYetKnown` means nothing is due.
5. **Tick the clocks due**: at the time of a tick, in Event Mode, activate the `Tx_Clock` and read the `Tx_Data`: it
   holds every operation due for the node at that time (possibly none). Give it to the Network FMU, then
   `fmi3UpdateDiscreteStates`, and read the intervals again: a tick may lead to another one at the same time. Tick
   one clock per super-dense time instant.
6. **Step to the next event**: `fmi3EnterStepMode`, `fmi3DoStep` up to the earliest of the ticks announced and of the
   next transmission of a Network FMU, then `fmi3EnterEventMode`. A step that ends after a tick announced is logged
   as a warning: the operations would arrive late.

Each Network FMU connected to the bus also has its own clocks: its `Tx_Clock` (triggered or time-based) tells when
it transmits; its `Rx_Clock` is activated when the bus delivers to it.

## A master algorithm with FMPy

`examples/fmpy_master.py` implements these rules with FMPy, with two nodes simulated by the script itself (Engine
sends 0x100 every 10 ms, Dashboard 0x200 every 25 ms):

```
pip install fmpy
python examples/fmpy_master.py
```

```
0.010110 s  Engine     Confirm          0x100
0.010110 s  Dashboard  CAN Transmit     0x100
...
0.050108 s  Engine     Confirm          0x100
0.050108 s  Dashboard  CAN Transmit     0x100
0.050224 s  Dashboard  Confirm          0x200
0.050224 s  Engine     CAN Transmit     0x200
```

At 50 ms both nodes transmit: 0x100 wins the arbitration, 0x200 follows after the intermission. The loop of the
script, in Event Mode at `time`:

```python
for node, frame_id, period in TRAFFIC:                  # the nodes transmit
    if next_transmit[node] <= time + 1e-12:
        self.send(node, can_transmit(frame_id, data))   # Rx_Clock, Rx_Data, fmi3UpdateDiscreteStates
        next_transmit[node] += period
self.read_intervals(time)                               # fmi3GetIntervalDecimal of every Tx_Clock
while (due := [node for node, tick in self.announced.items() if tick <= time + 1e-12]):
    self.tick(due[0], time)                             # Tx_Clock, Tx_Data, fmi3UpdateDiscreteStates
    self.read_intervals(time)

following = min([stop, *next_transmit.values(), *self.announced.values()])
self.fmu.enterStepMode()
self.fmu.doStep(time, following - time)
self.fmu.enterEventMode()
```

The whole sequence of calls is drawn in [Architecture](architecture.md#an-operation-through-the-bus).

## Checks

- `fmu-bus <description> --check` checks a description; `fmutool -input bus.fmu -check` the FMU.
- `fmi3SetDebugLogging` with the category `logEvents` logs every operation received and delivered by the bus.
- A function called in a state where FMI 3.0 does not allow it answers `fmi3Error` with its reason in the log: see
  [FMI interface](fmi-interface.md#states).
