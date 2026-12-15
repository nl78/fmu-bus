# fmu-bus

**fmu-bus** generates **Bus Simulation FMUs** of [FMI-LS-BUS](https://github.com/modelica/fmi-ls-bus) 1.3. A
generated FMU simulates one network between the Network FMUs (virtual ECUs) connected to its Bus Terminals, with
the timing of the bus: transmission time from the bit rate, arbitration, collisions, errors, confirmations, status
and wake-up.

| Bus | Simulated |
|---|---|
| [CAN, CAN FD, CAN XL](buses/can.md) | frame time with the exact bit stuffing, arbitration, Confirm, Arbitration Lost, Bus Error, bus-off, wake-up |
| [LIN](buses/lin.md) | Header and Response times, collisions, no response, errors, wake-up |
| [Ethernet](buses/ethernet.md) | one segment: point-to-point full duplex or multidrop with collisions and medium busy, MAC Merge mPackets |
| [FlexRay](buses/flexray.md) | static slots, dynamic segment with minislots, last is best, Cancel, conflicts, symbols |
| [Ideal bus](buses/ideal.md) | every operation forwarded at once, for tests and light simulations |

- FMI 3.0 Co-Simulation with Event Mode; the Tx clocks are `countdown` clocks: the FMU tells the importer when it
  delivers the next operations.
- One C runtime is shared by every generated FMU; the Python command `fmu-bus` writes the `modelDescription.xml`, the
  terminals, the LS-BUS manifest (`isBusSimulationFMU="true"`) and the configuration of the runtime from a JSON
  [description of the network](description.md).
- Errors can be injected during the simulation through the input `ErrorInjection`.
- A [graphical interface](gui.md), `fmu-bus-gui`, edits the description and generates the FMU.

```json
{
  "name": "Powertrain",
  "bus": "CAN",
  "parameters": {"CAN_BAUDRATE": 500000},
  "nodes": ["Engine", "Gearbox", "Dashboard"]
}
```

```
fmu-bus powertrain.json
```

Install it from PyPI:

```
pip install fmu-bus
```

The package holds the runtime of `x86_64-windows`, `x86_64-linux` and `aarch64-darwin`: every generated FMU runs on
these three platforms.

!!! note "Status"
    FMI-LS-BUS `v1.3.0-rc.1`.
