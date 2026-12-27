# Architecture

## Overview

The Python package writes the FMU from the description; the C runtime, the same for every FMU, reads its
configuration (`resources/fmu_bus.txt`) when the FMU is instantiated.

```mermaid
flowchart LR
    DB[(DBC, LDF,<br>ARXML, FIBEX)] -->|fmu-bus-import| JSON[description.json]
    GUI[fmu-bus-gui] <-->|open, save| JSON
    JSON -->|fmu-bus| GEN[generator.py]
    GUI -->|Generate FMU| GEN
    GEN --> FMU
    subgraph FMU [Bus.fmu]
        MD[modelDescription.xml]
        TI[terminalsAndIcons.xml]
        MAN[fmi-ls-manifest.xml]
        CFG[resources/fmu_bus.txt]
        BIN[binaries/&lt;platform&gt;/Bus.dll, .so, .dylib]
    end
```

| Python module | Role |
|---|---|
| `fmu_bus/buses.py` | bus types: MIME types, error input, notifications, parameters of the engines |
| `fmu_bus/description.py` | JSON schema and rules of the description, defaults |
| `fmu_bus/generator.py` | `modelDescription.xml`, terminals, manifest, configuration of the runtime, the FMU |
| `fmu_bus/importer/` | clusters of the network databases, `fmu-bus-import` |
| `fmu_bus/gui/` | `fmu-bus-gui`: model of the form (no Qt), window, schematic |

## Runtime

```mermaid
flowchart TB
    IMP[Importer] -->|FMI 3.0 calls| FMI3["fmi3.c<br>entry points, state machine"]
    FMI3 --> BUS["bus.c<br>instance, variables, processing"]
    BUS --> CONFIG["config.c<br>resources/fmu_bus.txt"]
    BUS --> SCHED["scheduler.c<br>deliveries per Bus Terminal, timers"]
    BUS -->|receive, timer| ENGINE["engine_*.c<br>IDEAL, CAN, LIN, ETHERNET, FLEXRAY"]
    ENGINE -->|bus_deliver, bus_timer| BUS
    BUS --> LOG["logger.c<br>logMessage"]
```

- `fmi3.c` checks the instance and the state of each call, and moves the FMU to *Terminated* on `fmi3Error`.
- `bus.c` holds the Bus Terminals (their Rx and Tx buffers and clocks), the time, and the engine of the bus type.
  The work is lazy: the operations received and the timers due are processed before an output is read
  (`fmi3GetIntervalDecimal`, `fmi3GetBinary` of a `Tx_Data`) or at `fmi3UpdateDiscreteStates`, so that the outputs
  always reflect the inputs already set.
- `scheduler.c` keeps one queue of deliveries per Bus Terminal (the operations to write in its `Tx_Data` at a given
  time) and one queue of timers (the times at which the engine must run). Both are sorted by time, then by order of
  insertion.
- An engine (`engine_t`, see [Engines](engines.md)) simulates the protocol: it receives the operations, and answers
  with deliveries and timers.

## States

```mermaid
stateDiagram-v2
    [*] --> Instantiated: fmi3InstantiateCoSimulation (eventModeUsed)
    Instantiated --> InitializationMode: fmi3EnterInitializationMode
    InitializationMode --> EventMode: fmi3ExitInitializationMode
    EventMode --> StepMode: fmi3EnterStepMode
    StepMode --> EventMode: fmi3EnterEventMode
    EventMode --> Terminated: fmi3Terminate
    StepMode --> Terminated: fmi3Terminate
    Terminated --> Instantiated: fmi3Reset
    Terminated --> [*]: fmi3FreeInstance
```

Every state goes back to *Instantiated* with `fmi3Reset`, and to *Terminated* when a function answers `fmi3Error`.
The functions allowed in each state are listed in [FMI interface](fmi-interface.md#states).

## An operation through the bus

Node A transmits, the bus delivers to node B. The importer ticks each clock in a super-dense time instant of its own,
ended by `fmi3UpdateDiscreteStates`.

```mermaid
sequenceDiagram
    autonumber
    participant A as Network FMU A
    participant I as Importer
    participant B as Bus Simulation (fmu-bus)
    participant N as Network FMU B

    Note over I: Event Mode at t
    I->>A: fmi3GetBinary(Tx_Data) (its Tx_Clock ticks)
    A-->>I: Transmit
    I->>B: fmi3SetClock(A.Rx_Clock), fmi3SetBinary(A.Rx_Data, Transmit)
    I->>B: fmi3UpdateDiscreteStates
    Note over B: the engine receives the Transmit,<br>schedules its end of frame (timer)
    I->>B: fmi3GetIntervalDecimal(A.Tx_Clock, B.Tx_Clock)
    B-->>I: A: d, fmi3IntervalChanged (the timer wakes the bus up)
    I->>B: fmi3EnterStepMode, fmi3DoStep(t, d), fmi3EnterEventMode
    Note over I: Event Mode at t + d
    I->>B: fmi3SetClock(A.Tx_Clock), fmi3GetBinary(A.Tx_Data)
    Note over B: end of frame: Transmit for B,<br>Confirm for A
    B-->>I: Confirm
    I->>B: fmi3UpdateDiscreteStates
    I->>B: fmi3GetIntervalDecimal(B.Tx_Clock)
    B-->>I: 0, fmi3IntervalChanged
    I->>B: fmi3SetClock(B.Tx_Clock), fmi3GetBinary(B.Tx_Data)
    B-->>I: Transmit
    I->>N: fmi3SetClock(Rx_Clock), fmi3SetBinary(Rx_Data, Transmit)
    I->>B: fmi3UpdateDiscreteStates
```

`examples/fmpy_master.py` is a master algorithm that makes these calls with FMPy.

## CAN: arbitration

Two nodes transmit at the same time: the lowest arbitration field wins; the other frame waits for the end of the
first one and the intermission (3 bits).

```mermaid
sequenceDiagram
    participant N1 as Node1
    participant B as CAN bus
    participant N2 as Node2
    N1->>B: Transmit ID 0x100 (t)
    N2->>B: Transmit ID 0x200 (t)
    Note over B: arbitration at t: 0x100 wins<br>end of frame at t + d1
    B->>N2: Transmit 0x100 (t + d1)
    B->>N1: Confirm 0x100 (t + d1)
    Note over B: intermission, then 0x200<br>end of frame at t + d1 + 3 bits + d2
    B->>N1: Transmit 0x200
    B->>N2: Confirm 0x200
```

With `DISCARD_AND_NOTIFY`, the loser gets an `Arbitration Lost` at the end of the frame, and its frame is dropped. An
error injected, or no node to acknowledge, gives a `Bus Error` to every node in place of the delivery.

## LIN: Header and Response

```mermaid
sequenceDiagram
    participant C as Commander
    participant B as LIN bus
    participant R as Responder
    C->>B: Transmit Header ID 5 (t)
    Note over B: 34 bits
    B->>R: Header ID 5
    B->>C: Confirm ID 5
    Note over B: waits for the Response<br>(LIN_NO_RESPONSE_TIMEOUT)
    R->>B: Transmit Response ID 5
    Note over B: 10 bits per byte and checksum
    B->>C: Response ID 5
    B->>R: Confirm ID 5
```

Without a Response within the timeout, the commander gets a `NO_RESPONSE_ERROR`. Two parts on the bus at the same
time collide: neither is delivered.

## Ethernet: multidrop segment

```mermaid
sequenceDiagram
    participant N1 as Node1
    participant B as Ethernet segment
    participant N2 as Node2
    participant N3 as Node3
    N1->>B: Transmit (t)
    N2->>B: Transmit (t + 100 ns, in the collision window)
    B->>N1: Bus Error COLLISION
    B->>N2: Bus Error COLLISION
    B->>N3: Bus Error COLLISION
    N3->>B: Transmit (after the inter-frame gap)
    Note over B: preamble, header, data, FCS
    B->>N1: Transmit
    B->>N2: Transmit
    B->>N3: Confirm
```

With two Bus Terminals, the segment is point-to-point and full duplex: each direction is independent, without
collision.

## FlexRay: static slot

```mermaid
sequenceDiagram
    participant N1 as Node1
    participant B as FlexRay bus
    participant N2 as Node2
    N1->>B: Configuration (FLEXRAY_CONFIG)
    N2->>B: Configuration (FLEXRAY_CONFIG)
    N1->>B: Start Communication (T_start)
    B->>N2: Start Communication
    N1->>B: Transmit cycle 0, slot 3
    N1->>B: Transmit cycle 0, slot 3 (last is best)
    Note over B: action point of slot 3: the frame is decided
    Note over B: end of the slot (DeliveryOnBoundary)
    B->>N2: Transmit cycle 0, slot 3
    B->>N1: Confirm cycle 0, slot 3
```

Two nodes in the same slot and channel conflict: `SYNTAX_ERROR` to every node, with `TX_CONFLICT` for their senders.
In the dynamic segment, the frames are placed in the minislots at each new frame or `Cancel`.
