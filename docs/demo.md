# Demo with fmi-ls-bus-examples

The same two Network FMUs of the FMI-LS-BUS examples ([fmi-ls-bus-examples](https://github.com/modelica/fmi-ls-bus-examples)) 
are simulated with four buses, in an FMU Container of the toolbox:

| Bus | |
|---|---|
| **reference** | the Bus Simulation of the ls-bus-examples |
| **ideal** | the [ideal bus](buses/ideal.md) of fmu-bus |
| **realistic** | the bus of fmu-bus of the network: [CAN](buses/can.md), [LIN](buses/lin.md), [Ethernet](buses/ethernet.md), [FlexRay](buses/flexray.md) |
| **realistic, fixed nodes** | the same bus, with the nodes fixed to follow FMI-LS-BUS 1.3.0-rc.1 (see [Try the demo](getting-started.md#try-the-demo)) |

```
python demo/compare.py                  # every bus; or: python demo/compare.py can flexray
```

The script has the prerequisites of the [demo](getting-started.md#try-the-demo): fmu-bus installed with
`.[integration]`, its runtime installed (`cmake --install build`) and a C compiler. It builds the nodes and the buses
itself (it runs `demo/build.py --no-simulate` first), so the demo need not be run before.

It writes the tables below in `demo/build/comparison.md`, and for each simulation its container, datalog and log in
`demo/build/comparison/`. The operations delivered by the bus are read from the datalog of the container (as
`datalog2pcap` does: one operation per activation of the `Tx_Clock`), the frames received from the logs of the nodes.

Columns: *Frames received by the nodes*: as the nodes log them; *Transmit delivered*, *Confirm*, *Configuration
delivered*: operations written by the bus in the `Tx_Data` of the nodes; *First deliveries*: times of the first two
`Transmit` delivered; *Bus warnings*: warnings logged by the bus.

Results on macOS (arm64), 12 December 2026.

## CAN

Both nodes send a frame with the ID 1 at 0.3, 0.6... 1.8 s and configure 100 kbit/s.

| Bus | Simulation | Frames received by the nodes | Transmit delivered | Confirm | Configuration delivered | First deliveries (s) | Bus warnings |
|---|---|---|---|---|---|---|---|
| reference | ok | 12 | 12 | 12 | 0 | 0.30048, 0.30096 | 0 |
| ideal | ok | 12 | 12 | 0 | 0 | 0.3, 0.3 | 0 |
| realistic | ok | 12 | 12 | 12 | 0 | 0.30083, 0.30169 | 6 |

- The three buses deliver the same frames. The reference and the realistic bus serialize the two frames sent at the same
  time and confirm them; the ideal bus delivers both at once, without confirmation.
- The frame times differ: the reference counts 44 bits plus the number of bytes of data (48 for a frame of 4 bytes:
  0.48 ms); the realistic bus counts the bits of the frame with its stuff bits (83 bits: 0.83 ms) and the intermission
  before the second frame.
- The realistic bus warns that both nodes send the same arbitration field (ID 1) at the same time.

## LIN

Both nodes (example) send a whole frame (Header and Response in one operation) with the ID 1 at 0.3, 0.6... 1.8 s.
The fixed nodes are a Commander, which sends the Header, and a Responder, which sends the Response.

| Bus | Simulation | Frames received by the nodes | Transmit delivered | Confirm | Configuration delivered | First deliveries (s) | Bus warnings |
|---|---|---|---|---|---|---|---|
| reference | ok | 12 | 12 | 12 | 0 | 0.304375, 0.30875 | 0 |
| ideal | ok | 12 | 12 | 0 | 0 | 0.3, 0.3 | 0 |
| realistic | error: t=0.3 s: 'Node1' transmits before configuring its NODE_TYPE. | 0 | 0 | 0 | 0 | - | 0 |
| realistic, fixed nodes | ok | 12 | 12 | 12 | 0 | 0.301771, 0.304604 | 0 |

- The reference and the ideal bus accept the whole frames of the example nodes, which FMI-LS-BUS does not define; the
  realistic bus refuses them, as it refuses a node without `NODE_TYPE`.
- With the fixed nodes, the 6 Headers and the 6 Responses are delivered and confirmed: the Header at 0.3 + 34 bits at
  19200 bit/s (0.301771 s), the Response after the step of the Responder (1 ms) and its 50 bits (0.304604 s).

## Ethernet

Both nodes send a frame of 46 bytes at 0.3, 0.6... 1.8 s.

| Bus | Simulation | Frames received by the nodes | Transmit delivered | Confirm | Configuration delivered | First deliveries (s) | Bus warnings |
|---|---|---|---|---|---|---|---|
| reference | ok | 12 | 12 | 12 | 0 | 0.300006, 0.300012 | 0 |
| ideal | ok | 12 | 12 | 0 | 2 | 0.3, 0.3 | 0 |
| realistic | error: t=0.3 s: 'Node1' transmits before sending its Configuration. | 0 | 0 | 0 | 2 | - | 0 |
| realistic, fixed nodes | ok | 12 | 12 | 12 | 2 | 0.300006, 0.300006 | 0 |

- The ideal and the realistic bus send their own `Configuration` to each node at their start (2 delivered).
- The realistic bus refuses a node that transmits before its `Configuration`.
- With the fixed nodes, the times match the reference (72 bytes at 100 Mbit/s: 5.76 µs, shown rounded to the
  microsecond), but the two frames of the point-to-point segment go at the same time (full duplex), whereas the
  reference sends them one after the other.

## FlexRay

The two nodes start the cluster (collision avoidance symbol, Start Communication), then exchange frames in their
static and dynamic slots for 50 ms.

| Bus | Simulation | Frames received by the nodes | Transmit delivered | Confirm | Configuration delivered | First deliveries (s) | Bus warnings |
|---|---|---|---|---|---|---|---|
| reference | ok | 108 | 108 | 108 | 0 | 0.0121, 0.01221 | 0 |
| ideal | ok | 108 | 109 | 0 | 0 | 0.012, 0.0122 | 0 |
| realistic | error: t=0.012 s: 'Node1' sends a Start Communication before its FLEXRAY_CONFIG. | 0 | 0 | 0 | 0 | - | 3 |
| realistic, fixed nodes | ok | 108 | 108 | 108 | 0 | 0.0121, 0.01221 | 0 |

- The realistic bus with the fixed nodes gives the same deliveries as the reference, at the same times (end of the
  slot, `DeliveryOnBoundary`), with the same confirmations.
- The ideal bus delivers the frames when the nodes send them, a slot earlier, without confirmation; it delivers one
  frame more, sent at the last instant (0.05 s), which the reference delivers at the end of its slot, after the end of
  the simulation.
- The example nodes use the API of 1.1.0-alpha.1: their `FLEXRAY_CONFIG` (35 bytes instead of 37) gets a Format Error
  (the 3 warnings), then the realistic bus refuses their Start Communication.

## Summary

- **Ideal bus**: the nodes receive the same frames as with the reference, at once, without confirmation. It takes the
  example nodes as they are.
- **Realistic bus**: with nodes that follow FMI-LS-BUS 1.3.0-rc.1, it delivers and confirms the frames as the reference
  does, with its own timing (CAN: bit stuffing; Ethernet: full duplex point-to-point; LIN: Header and Response); for
  FlexRay the deliveries are the same as the ones of the reference. It refuses the example nodes LIN, Ethernet and
  FlexRay, which do not follow the specification.
