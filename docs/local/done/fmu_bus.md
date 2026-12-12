# Plan: `fmu-bus`, a generated FMI-LS-BUS Bus Simulation FMU

**Created**: 7 December 2026 — **Status**: done (steps 1-9), Linux and Windows postponed — **Repository**: `~/Devel/fmu-bus` (local, not pushed) —
**Reference**: FMI-LS-BUS 1.3 ([`v1.3.0-rc.1`](https://github.com/modelica/fmi-ls-bus/releases/tag/v1.3.0-rc.1), then the
final 1.3.0)

## Context

The FMU Manipulation Toolbox assembles LS-BUS Network FMUs in its container and transports their bus operations
(`docs/local/ls_bus_1_3.md` of the toolbox). Every Bus Simulation FMU it uses comes from `fmi-ls-bus-examples`: those demos
transmit whole frames, do not simulate the protocols in detail (no arbitration timing, no schedule, no errors), and some
only build on Windows. The FlexRay startup of the demos stops after a few cycles, and without a reference Bus Simulation
nothing tells whether the demo or the importer is at fault.

`fmu-bus` provides a **Bus Simulation FMU** (`isBusSimulationFMU="true"`) that simulates one network with its timing
(baud rate, arbitration, collisions, errors), for the four bus types of LS-BUS 1.3. A Python generator builds the FMU
from a JSON description of the network around a single C binary, like the toolbox builds its containers.

Material available locally:

- `~/Devel/fmi-ls-bus`: specification, headers (`headers/fmi3LsBus*.h`, 2-Clause BSD). The clone is at
  `v1.3.0-alpha.1+2` (13 February 2026): to be updated to `v1.3.0-rc.1` at step 1.
- `~/Devel/fmi-ls-bus-examples`: CAN and FlexRay Network FMUs and Bus Simulations (the LIN and Ethernet demos are on the
  local branch `lin-ethernet`).
- Toolbox: `tests/data/ls-bus` (CAN, `1.0.0-beta.1`), `tests/data/ls-bus-demos` (LIN, FlexRay, Ethernet), the container
  (`fmucontainer`), `fmutool -check` (LS-BUS checker), `datalog2pcap` (native pcapng and `-lsbus` for the Wireshark
  plugin `fmi_ls_bus.lua`).

---

## Decisions (validated with the user, 2026-12-07)

| # | Subject | Decision |
|---|---|---|
| D1 | Location | Separate repository `~/Devel/fmu-bus`. The toolbox only uses it as a test or reference FMU. |
| D2 | Bus types | CAN (Classical CAN, CAN FD, CAN XL), LIN, Ethernet, FlexRay. |
| D3 | Fidelity | Full timed simulation from the first version of each bus: transmission time from the baud rate, arbitration, confirmations, errors, status and bus-off. |
| D4 | Configuration | Generated on demand: a generator writes `modelDescription.xml`, the terminals and the runtime configuration around one binary. |
| D5 | Languages | Runtime in C, generator in Python. |
| D6 | Versions | FMI 3.0 only, LS-BUS 1.3 (`v1.3.0-rc.1`, then the final 1.3.0). |
| D7 | Tx clocks | Time-based `countdown` Tx clocks: the FMU announces the time of its next delivery. The importer must handle variable communication steps (`canHandleVariableCommunicationStepSize="true"`). |
| D8 | Order of the buses | CAN, LIN, Ethernet, FlexRay. |
| D9 | Networks per FMU | One network, one bus type per generated FMU. |
| D10 | Generator interface | Python package with a command line tool that reads a JSON description and writes the FMU. |
| D11 | LS-BUS headers | Versioned copy of `headers/` of the release, with its original license (like the FMI headers of the toolbox). |
| D12 | Platforms | Windows, Linux, macOS; one FMU holds the binaries of the three platforms. No CI for now. |
| D13 | License | None for now (private repository). |
| D14 | Validation | C unit tests (CTest) of the bus engines; integration in the toolbox container with the Network FMUs of `fmi-ls-bus-examples` and `tests/data/ls-bus*`; `fmutool -check`; pcapng captures (`datalog2pcap`) compared with expected traces. |
| D15 | Errors | Both: errors that follow from the protocol are detected (LIN collisions, Ethernet `MEDIUM_BUSY`/`COLLISION` on a multidrop segment, missing CAN acknowledge when no other node is active), **and** errors injected through **one integer FMI input per network**: the error code applies to the next frame on the bus, whatever its sender. |
| D16 | Ethernet topology | Segments only (point-to-point with 2 Bus Terminals, multidrop with more), one segment per FMU. No switch in the Bus Simulation: a switch stays in a Network FMU. |
| D17 | FlexRay coldstart | No emulation of missing coldstart nodes: the startup always comes from coldstart Network FMUs. |
| D18 | Notifications | `BusNotifications` (`Confirm`, status) and wake-up/sleep are supported for every bus. |
| D19 | Plans | Plans live in `docs/local` of this repository; `CLAUDE.md` holds the rules of the toolbox. |

---

## Architecture (proposal, to be confirmed at step 1)

```
fmu-bus/
  CMakeLists.txt            runtime build, one shared library per platform
  include/fmi3/             FMI 3.0 headers (copy)
  include/ls-bus/           LS-BUS 1.3 headers (copy, D11) + LICENSE
  runtime/
    fmi3.c                  FMI 3.0 Co-Simulation entry points, Event Mode, clocks
    config.c/.h             reading of the runtime configuration (resources/)
    scheduler.c/.h          time-ordered queue of pending deliveries, next clock tick
    node.c/.h               per Bus Terminal state: Rx/Tx buffers, status, BusNotifications
    can.c lin.c ethernet.c flexray.c   one engine per bus type, behind a common interface
  fmu_bus/                  Python package: JSON schema, modelDescription.xml,
                            terminalsAndIcons.xml, LS-BUS manifest, runtime configuration, packaging
  tests/unit/               C unit tests of the engines, without FMI (CTest)
  tests/generator/          pytest of the generator
  tests/integration/        assemblies with the toolbox container, reference logs and captures
  docs/                     user documentation
```

Principles:

- The runtime is the same binary for every bus type and every number of nodes. At instantiation it reads a
  configuration file in `resources/` written by the generator (bus type, nodes, value references, defaults, value
  reference of the error input).
- Per Bus Terminal: `Rx_Data`/`Tx_Data` binaries, an input `Rx_Clock` (triggered) and an output `Tx_Clock`
  (`countdown`, D7). The FMU queues the operations it must deliver with their delivery time; the earliest one gives
  the next `countdown` interval (`fmi3GetIntervalDecimal`).
- Each engine consumes the operations received in Event Mode, updates its state, and schedules deliveries
  (`Transmit` forwarded to the receivers, `Confirm`, `Arbitration Lost`, `Bus Error`, `Wakeup`...) using the
  `fmi3LsBusUtil*.h` macros to build the operations.
- The generator never duplicates the knowledge of the runtime: the variables it declares are the ones the runtime
  configuration describes.

---

## Steps

Each step ends with its tests and a prepared commit message.

### Step 1 — Repository bootstrap

**Done.** Decisions (validated with the user, 2026-12-07): architecture confirmed, but the Python package sits at the
root (`fmu_bus/`, no `generator/` folder); package `fmu-bus`, module `fmu_bus`, command `fmu-bus`; Python >= 3.10; runtime
configuration in a plain text file read in C, like the `container.txt` of the toolbox; headers copied from local
copies: FMI 3.0 from the toolbox (`fmu_manipulation_toolbox/resources/fmi`), LS-BUS from `~/Devel/fmi-ls-bus` checked
out on the tag `v1.3.0-rc.1` (`684c3a4`, fetched from `modelica/fmi-ls-bus`). Found on the way: the LS-BUS headers use
`static_assert`, so the runtime is built as C11, not C99.

- Update `~/Devel/fmi-ls-bus` to `v1.3.0-rc.1`; copy `headers/` and its license into `include/ls-bus/`, the FMI 3.0
  headers into `include/fmi3/` (source and version to be agreed: copy from the toolbox or from `fmi-standard`).
- CMake project building one shared library on macOS, Linux and Windows (naming of `binaries/<platform>/`
  following FMI 3.0).
- Python package skeleton `fmubus` (`pyproject.toml`, entry point of the command line tool), pytest set up.
- `README.md` with the purpose and the build commands.

**To decide with the user at the start of the step**: the confirmation of the architecture above; the name of the
command (`fmubus`?); the minimum Python version; the layout of the runtime configuration file (text like the
`container.txt` of the toolbox, or JSON parsed in C).

### Step 2 — Runtime core

**Done.** Decisions (validated with the user, 2026-12-07): one countdown `Tx_Clock` per Bus Terminal; no FMU state
(`canGetAndSetFMUState` and `canSerializeFMUState` false); `maxSize` of `Tx_Data` set by the JSON description (default
2048), and an operation set that exceeds it is an error (`fmi3Error`, logged).

Implemented:

- `runtime/config.c`: `resources/fmu_bus.txt`, version 1 (token, bus type, VR of the error input, engine parameters as
  `<NAME> <VALUE>`, one line per Bus Terminal ending with its name).
- `runtime/scheduler.c`: one time-ordered queue of deliveries per Bus Terminal, one queue of engine timers, tolerance of
  1e-10 s between two times of the same instant. A timer is attached to a Bus Terminal, whose `Tx_Clock` ticks at that
  time (with an empty `Tx_Data` when nothing is due): an engine can thus make the bus enter Event Mode at the end of a
  transmission.
- `runtime/bus.c`: lazy processing before any output is read (timers due, then the operations of the `Rx_Data` set
  while their `Rx_Clock` was active); interval of the countdown `Tx_Clock` (`fmi3IntervalChanged` when the earliest
  delivery or timer differs from the announced tick, `fmi3IntervalUnchanged`, `fmi3IntervalNotYetKnown`); an announced
  tick cannot be withdrawn and may tick with an empty `Tx_Data`; corrupt operations (truncated, invalid length, or
  refused by the engine) are answered with a `Format Error` to their sender; warnings when a `Tx_Clock` ticks without
  an announced tick, or when a step goes past an announced tick.
- `runtime/engine.h`: interface of the engines (`create`, `destroy`, `receive`, `timer`), and `engine_ideal.c`, which
  forwards every operation to every other Bus Terminal at the same time.
- `runtime/fmi3.c`: the 75 functions of `fmi3Functions.h` are exported; Co-Simulation only, `eventModeUsed` required
  (the countdown clocks tick in Event Mode), the other interface types and capabilities answer `fmi3Error`.
- Native tests: scheduler, configuration (including malformed files), scenarios through the FMI API (delivery,
  Format Error, overflow of `Tx_Data`, reset).

Found on the way: an importer that ticks a `Tx_Clock` without having read its interval is reported by a warning (the
first version of the delivery test did so). Whether the ideal engine stays available in the generated FMUs (for
tests, or as a "lightweight" bus) is left to step 3.

- FMI 3.0 Co-Simulation with Event Mode (`hasEventMode`), `canHandleVariableCommunicationStepSize`, the lifecycle
  (instantiate, initialization, step, event mode, terminate, reset, free), logging through the logger callback.
- Reading of the runtime configuration; per-node buffers; scheduler of pending deliveries; `countdown` Tx clocks
  (`fmi3GetIntervalDecimal`, `fmi3GetClock`, `fmi3SetClock`), `fmi3UpdateDiscreteStates`.
- A temporary "ideal" engine that forwards every `Transmit` to every other node at the same time, to validate the
  plumbing end to end before the real engines.
- Unit tests of the scheduler (ordering, simultaneous deliveries, one tick per time instant).

**To decide with the user at the start of the step**: the layout of the clocks (one `Tx_Clock` per Bus Terminal, as
the demos do, or another one); `canGetAndSetFMUState`/`canSerializeFMUState` supported or not; the behavior when the
size of an operation exceeds the buffer of a node.

### Step 3 — Generator core

**Done.** Decisions (validated with the user, 2026-12-07/08): the JSON format below; the runtime is copied into the
package by `cmake --install <build dir>` (`fmu_bus/resources/<FMI 3.0 platform tuple>/fmu_bus.<ext>`) and the generator
embeds every platform found there; the IDEAL engine is exposed (`"bus": "IDEAL"`), its MIME type given by the key
`"network"`; `busNotifications` is set in the JSON and declared `causality="output"`, `variability="constant"` in the
Configuration Terminal of each Bus Terminal.

```json
{
  "name": "CanBus",
  "description": "Powertrain CAN",
  "bus": "CAN",
  "maxSize": 2048,
  "busNotifications": true,
  "parameters": {"CAN_BAUDRATE": 500000},
  "nodes": ["Node1", {"name": "Node2", "maxSize": 4096}]
}
```

Implemented:

- `fmu_bus/schema/description.schema.json` (checked with `jsonschema`, the only dependency of the package),
  `fmu_bus/description.py` (rules beyond the schema: `network` with IDEAL only, `busNotifications` refused for a bus
  that sends none, parameters checked against the bus type, unique node names), `fmu_bus/buses.py` (MIME types of
  LS-BUS 1.3.0-rc.1: CAN `1.0.0`, LIN, FlexRay and Ethernet `1.0.0-rc.1`; the bus types whose engine is not implemented
  yet are refused).
- `fmu_bus/generator.py`: `modelDescription.xml`, `terminalsAndIcons/terminalsAndIcons.xml`,
  `extra/org.fmi-standard.fmi-ls-bus/fmi-ls-manifest.xml` (`fmi-ls-version="1.3.0-rc.1"`,
  `isBusSimulationFMU="true"`), `resources/fmu_bus.txt`, `binaries/<platform>/<name>.<ext>`. Value references:
  `ErrorInjection` 1, then 5 per Bus Terminal from 10 (`Rx_Data`, `Rx_Clock`, `Tx_Data`, `Tx_Clock`,
  `BusNotifications`). The instantiationToken is a UUID 5 of the content of the description: the same description gives
  the same token.
- `fmu-bus <description.json> [-o <output.fmu>]`, exit codes 0 (written), 1 (invalid description or FMU not written),
  2 (command line).
- Runtime: version 1 of `fmu_bus.txt` gains the bus notifications (`0`/`1`) and the value reference of
  `BusNotifications` per Bus Terminal; `fmi3GetBoolean` answers it.
- Tests: pytest of the description and of the generated files; integration (`tests/integration`, extra
  `integration`): `fmutool -check` of the toolbox finds no error (FMI-3, semantic, LS-BUS), and the ideal CAN bus in the
  toolbox container with `node1.fmu`/`node2.fmu` of `tests/data/ls-bus` delivers every frame (6 sent, 6 received by each
  node over 2 s), with no warning of the Bus Simulation.

Found on the way: the IDEAL bus has no `ErrorInjection` input and sends no notification (`busNotifications` false).
The nodes of `tests/data/ls-bus` declare the MIME type of `1.0.0-beta.1`, the generated FMU the one of `1.0.0`: the
container connects them anyway. The binaries in `fmu_bus/resources/` are not versioned for now (step 8).

- JSON description: bus type, list of nodes (Bus Terminal names), bus-level defaults (baud rates), options.
  JSON schema shipped with the package, checked before generation with readable messages.
- Generation of `modelDescription.xml` (variables, clocks, the error input of D15, the parameters of the
  Configuration Terminal such as `BusNotifications` and `DeliveryOnBoundary`), `terminalsAndIcons/terminalsAndIcons.xml`
  (Bus Terminals with `terminalKind="org.fmi-ls-bus.network-terminal"`, MIME types of the bus), the LS-BUS manifest
  `extra/org.fmi-standard.fmi-ls-bus/fmi-ls-manifest.xml` (`isBusSimulationFMU="true"`), the runtime configuration, and packaging of
  the binaries into the `.fmu`.
- Tests: pytest of the generated files; `fmutool -check` of the toolbox passes on the generated FMU; the ideal engine
  of step 2 runs in the toolbox container with the CAN nodes of `tests/data/ls-bus`.

**To decide with the user at the start of the step**: the content of the JSON format (example to review together);
how the generator finds the binaries (built tree, or prebuilt copies stored in the package).

### Step 4 — CAN, CAN FD, CAN XL

**Done.** Decisions (validated with the user, 2026-12-08):

- Transmission time with the exact bit stuffing of the frame (CRC-15 computed for Classical CAN; fixed stuff bits of
  the CRC field of CAN FD; arbitration and data phases with BRS; CAN XL from its frame format).
- A frame sent while the bus is busy waits for the end of the frame and the intermission (3 bits), then takes part in
  the arbitration with the other waiting frames; Arbitration Lost only for the losers of an arbitration.
- Nodes that configure different baud rates: simulation error (`fmi3Error`).
- `ErrorInjection` = LS-BUS error code (1 `BIT_ERROR` to 6 `BROKEN_ERROR_FRAME`), applied once to the next frame when its
  value changes; 0 = none; other values are ignored with a warning.
- Default bit rates: `CAN_BAUDRATE` 500 kbit/s, `CAN_FD_BAUDRATE` 2 Mbit/s, `CAN_XL_BAUDRATE` 10 Mbit/s (JSON parameters).
- Default arbitration lost behavior: `BUFFER_AND_RETRANSMIT` (forced when the bus sends no notification).
- Error flags by error code: `BIT_ERROR` and `ACK_ERROR` are detected by the sender (`PRIMARY_ERROR_FLAG`), the others by
  the first other node that is not `BUS_OFF`; `Is Sender` is set for the sender only.
- After a Bus Error the frame is lost (no delivery, no Confirm): the Network FMU retransmits it if it wants to.

Implemented (`runtime/can_frame.c`, `runtime/engine_can.c`), following the sequence diagrams of the LS-BUS
Implementer's Guide (§4.1.3, read on 2026-12-08): at the end of the frame (end of EOF), the frame is delivered to the
other Bus Terminals and confirmed to its sender, and the losers that use `DISCARD_AND_NOTIFY` get their Arbitration Lost;
the next arbitration starts after the intermission. Nodes in `ERROR_PASSIVE` lose against nodes in `ERROR_ACTIVE`.
A frame that arrives in the time instant where an arbitration starts takes part in it (the arbitration is done again).
`Configuration` and `Status` are not forwarded; a `BUS_OFF` node gets no new frame onto the bus (its waiting frames
are dropped), and when no other node can acknowledge, the frame gets an `ACK_ERROR`. `Wakeup` goes to every other
node. Malformed operations (lengths, booleans, data length of the frame type, identifier range) get a Format Error.

Tests: frame lengths against an independent reference (frames as strings of bits); scenarios through a minimal test
importer (`tests/unit/importer.c`): transmission, arbitration with buffer and with discard, bus busy, arbitration done
again in the same instant, injected error used once, `ACK_ERROR` with the other nodes `BUS_OFF`, incompatible and
configured baud rates, wake-up, Format Error, bus without notifications. Integration: the CAN bus in the toolbox
container with `node1.fmu`/`node2.fmu` of `tests/data/ls-bus` (100 kbit/s configured by the nodes): every frame is
received, the second frame of the same instant follows the first after the intermission (0.30083 s, 0.30169 s); the
`datalog2pcap` capture shows the frames and Confirms at these times in Wireshark.

Limits, found on the way:
- CAN XL: the bits of the phase switching fields (ADS, DAS) are counted once, at the rate of the phase they lead to,
  and the format was modelled without ISO 11898-1:2024 at hand: to be checked against the standard. An extended
  identifier in a CAN XL frame is arbitrated as in Classical CAN.
- The error frame itself is not simulated: the Bus Error is delivered at the end of the frame and the bus is idle
  after the intermission. The suspend transmission time of `ERROR_PASSIVE` nodes is reduced to their lower priority.
- Each Bus Terminal sends its frames in their order of arrival (no internal priority among the frames of one node).
- Two nodes that transmit the same arbitration field are serialized, with a warning (the demo nodes of the toolbox
  do so).
- The MIME type of the nodes of `tests/data/ls-bus` (`1.0.0-beta.1`) differs from the one of the generated FMU (`1.0.0`):
  the toolbox container warns, and connects them.

- `Configuration`: `CAN_BAUDRATE`, `CAN_FD_BAUDRATE`, `CAN_XL_BAUDRATE`, `ARBITRATION_LOST_BEHAVIOR`; derivation of
  the controller type; default behavior when a node does not configure.
- `Transmit` (0x10, 0x11, 0x12): transmission time computed from the frame length and the baud rates (arbitration
  phase and data phase for FD with BRS and for XL); delivery to every other node after that time.
- Arbitration of simultaneous transmissions by identifier, preferring nodes in `ERROR_ACTIVE`;
  `BUFFER_AND_RETRANSMIT` (buffered, no `Arbitration Lost`) and `DISCARD_AND_NOTIFY` (`Arbitration Lost`).
- `Confirm` when `BusNotifications` is true; no confirmation when every other node is `BUS_OFF`.
- `Status` received from the nodes; no `Transmit` accepted from a `BUS_OFF` node.
- `Bus Error` to every node (`Is Sender`, `Error Flag`): protocol errors (missing acknowledge, D15) and injected errors
  (error input, D15).
- `Wakeup` distributed to every node but the initiator.
- Unit tests of each case of the sequence diagrams of the LS-BUS Implementer's Guide; integration with the CAN nodes
  of `fmi-ls-bus-examples` and `tests/data/ls-bus` in the container; capture checked with `datalog2pcap`.

**To decide with the user at the start of the step**: the model of the frame length (exact bit stuffing computed on
the frame, or worst case, or no stuffing); the default baud rates; the encoding of the error input for CAN (values →
`Bus Error` codes); the behavior when nodes configure different baud rates.

### Step 5 — LIN

**Done.** Decisions (validated with the user, 2026-12-08):

- Nominal times: Header of 34 bits (break 13, break delimiter 1, sync 10, protected identifier 10), Response of
  10·(n+1) bits (data and checksum), no inter-byte or response space.
- A `Transmit` with `Frame Part` = `HEADER|RESPONSE` (0x03), which the LIN demo of `fmi-ls-bus-examples` sends but the
  specification does not define, gets a Format Error.
- A `Transmit` before the `NODE_TYPE` of its node, or a second `LIN_COMMANDER`: simulation error (`fmi3Error`). A Header
  from a node that is not the commander too.
- `NO_RESPONSE_ERROR` to the commander when no Response starts within `LIN_NO_RESPONSE_TIMEOUT` bits after the end of the
  Header (JSON parameter, default 126 bits: 1.4 × the 90 bits of the longest Response).
- `ErrorInjection` = LIN error code (1 to 9), taken into account once when its value changes, applied to the next frame
  part of its kind (`CHECKSUM_ERROR`: Response; `FRAME_ERROR`, `PHYSICAL_BUS_ERROR`: any; the others: Header); the part in
  error is not delivered; the Bus Error goes to the nodes the table of the error codes names.
- Default bit rate `LIN_BAUDRATE` 19200 bit/s; nodes that configure different bit rates: simulation error.
- Collisions by overlap in time: two Headers, or a Header during a Response, give one `IDENTIFIER_PARITY_ERROR` with the
  ID 0 to every node; two Responses to the same Header give a `CHECKSUM_ERROR` to the commander; no part of a collision
  is delivered, and the Bus Error comes at the end of the last part.

Implemented in `runtime/engine_lin.c`: Header delivered to every other node and confirmed to the commander at its end,
then Response delivered to every other node (the commander included) and confirmed to its sender; a Response that no
Header waits for (another ID, or after the timeout) is ignored with a warning; `Wakeup` goes to every other node;
`Configuration` is not forwarded. Tests: frame, no response, collisions of Responses and of Headers, injected errors on
a Header and on a Response, configuration errors, combined frame part, wake-up.

Open point: no LIN Network FMU that follows the specification is at hand for an integration test. The LIN demo of
`tests/data/ls-bus-demos` (branch `lin-ethernet` of `fmi-ls-bus-examples`, of the user) sends whole frames with the
combined frame part and no `NODE_TYPE`: with the LIN bus of `fmu-bus` it stops at its first `Transmit`
("'Node1' transmits before configuring its NODE_TYPE"). The demo is to be fixed in `fmi-ls-bus-examples`.

- `Configuration`: `BAUDRATE`, `NODE_TYPE` (`LIN_COMMANDER`/`LIN_RESPONDER`), required before the first `Transmit`.
- `Transmit` of the Header and of the Response (`Frame Part`), timing from the baud rate; `Confirm` with
  `BusNotifications`.
- Collisions (D15): headers → `IDENTIFIER_PARITY_ERROR`, responses → `CHECKSUM_ERROR`, notified to the nodes the
  table of the error codes names; no collision resolution (forbidden by the specification). Missing response and
  injected errors through the error input.
- `Wakeup` distributed to every node but the initiator.
- Unit tests; integration with `tests/data/ls-bus-demos/lin-node.fmu` (and the demos of the branch `lin-ethernet`).

**To decide with the user at the start of the step**: the timing model of the header and of the response (break,
sync, inter-byte space); the behavior when no `NODE_TYPE` was received, or when two commanders exist; the encoding of
the error input for LIN.

### Step 6 — Ethernet

**Done.** Decisions (validated with the user, 2026-12-09):

- The PHY of the segment is the JSON parameter `ETHERNET_PHY` (default `100BASE-T1`), named as IEEE 802.3 aPhyType; its bit
  rate comes from the name (`<rate>[G]BASE-...`). At its start the Bus Simulation sends its own Configuration (this PHY,
  MDI mode NONE) to every node, in point-to-point as in multidrop; a node whose list of supported PHYs does not hold
  it: simulation error.
- Multidrop: `COLLISION` when a Transmit starts within the first `ETHERNET_COLLISION_WINDOW` bits (default 512, the slot
  time) of the frame on the medium, `MEDIUM_BUSY` later (and during the inter-frame gap).
- Point-to-point (2 Bus Terminals): full duplex, the frames of a sender follow one another with the inter-frame gap.
- `ErrorInjection` = error code + 1 (1 `UNKNOWN`, 2 `MEDIUM_BUSY`, 3 `COLLISION`), once when its value changes, for the
  next frame, which is not delivered.
- A node that transmits before sending its Configuration: simulation error.

Implemented in `runtime/engine_ethernet.c`: time on the wire = preamble and SFD (8 bytes), MAC header (14), data padded
to 46 bytes, FCS (4), then an inter-frame gap of 12 bytes; continuation, Verify and Respond mPackets have no MAC header
and no padding. At its end a frame is delivered to every other node of the segment (the nodes filter the MAC address)
and confirmed to its sender. A collision destroys both frames and gives a `COLLISION` to every node (`Is Sender` for
both senders) at once; `MEDIUM_BUSY` goes to the sender only; injected `MEDIUM_BUSY` and `COLLISION` apply when the frame
is received, `UNKNOWN` (to every node) at its end. The start delimiter (SFD, SMD-E/S/C/V/R), the fragment counter (0
but for a continuation mPacket) and the lengths are checked (Format Error). Generator: the Bus Terminals are grouped by
an Ethernet Segment Terminal named after the FMU, so the container designates them by their path (`EthBus.Node1`).
Engine order in `bus_new`: the bus is cleared before the engine is created, so that an engine can schedule deliveries
at its start.

Tests: Configuration sent at the start, frame, collision, `MEDIUM_BUSY` beyond the window and in the inter-frame gap,
injected errors, point-to-point in both directions at once and back to back, continuation mPacket, configuration
errors, unknown start delimiter. `fmutool -check` finds no error on a generated Ethernet FMU.

Open point, as for LIN: the Ethernet demo of `tests/data/ls-bus-demos` sends no Configuration; with the Ethernet bus of
`fmu-bus` it stops at its first `Transmit` ("'Node1' transmits before sending its Configuration"). The demo is to be
fixed in `fmi-ls-bus-examples`.

- One segment per FMU (D16): point-to-point with 2 Bus Terminals, multidrop beyond, grouped by a Segment Terminal
  (`org.fmi-ls-bus.ethernet-segment-terminal`).
- `Configuration`: required before transmitting; in multidrop the Bus Simulation supplies one `Configuration` to each
  node instead of forwarding.
- `Transmit`: transmission time from the configured speed; `Confirm` with `BusNotifications`; on a multidrop segment,
  `MEDIUM_BUSY` when the medium is busy and `COLLISION` when transmissions overlap (D15).
- MAC Merge sublayer: Verify/Respond, Express frames and continuation fragments forwarded with their timing.
- Injected errors through the error input; `Wakeup` for the variants that support it.
- Unit tests; integration with `tests/data/ls-bus-demos/ethernet-node.fmu`.

**To decide with the user at the start of the step**: the criterion between `MEDIUM_BUSY` and `COLLISION` (the
specification does not define the window in which a node "does not detect the ongoing transmission in time");
whether the point-to-point segment forwards the `Configuration` of the partner or supplies its own; full duplex on
point-to-point; the encoding of the error input for Ethernet.

### Step 7 — FlexRay

**Done.** Decisions (validated with the user, 2026-12-09):

- `DeliveryOnBoundary`: JSON parameter `FLEXRAY_DELIVERY_ON_BOUNDARY` (default true), declared `output`/`constant` in the
  Configuration Terminal of each node.
- Frame time from the bit rate and the coding of ISO 17458: `FLEXRAY_BAUDRATE` (default 10 Mbit/s), TSS of `FLEXRAY_TSS`
  bits (default 11), FSS, 10 bits per byte (with its BSS) for the header (5 bytes), the payload and the trailer (3), FES
  (2 bits).
- Dynamic segment: full minislot counting (an empty slot takes one minislot, a frame
  ceil((frame time + dynamic slot idle time) / minislot)); a frame that no longer fits is kept for the same cycle of the
  next iteration.
- `ErrorInjection` = mask of Error Flags, applied once when its value changes to the next frame decided; the Bus Error
  goes to the sender only for `TX_CONFLICT` alone, to every node otherwise; the frame is delivered only if the mask holds
  `VALID_FRAME`.
- A Transmit before the Start Communication: simulation error.
- `FLEXRAY_CONFIG` per node: a Transmit or a Start Communication of a node not configured is a simulation error, the
  nodes not configured yet (maybe not connected) do not block the others; the configurations must be identical but for
  the Coldstart Node, otherwise simulation error.
- Two nodes in the same slot, cycle and channel: both frames lost, `SYNTAX_ERROR` to every node, with `TX_CONFLICT` for
  the senders.
- `COLLISION_AVOIDANCE_SYMBOL`s received together: only the one with the smallest Slot ID goes.

Implemented in `runtime/engine_flexray.c`: the first Start Communication fixes T_start and goes to every other node (a
later one is ignored with a warning); a Transmit is for the next action point of its cycle and slot (valid window of the
specification), the last one of a node before the action point is used, `Cancel` withdraws it; the frames are decided
at their action point and delivered with their Confirm at the end of the slot, or of the frame. The dynamic segment of a
cycle is planned again at each new frame or Cancel; the frames already decided keep their place. A frame whose slot can
never be reached in the dynamic segment, or that is longer than the static payload or the maximum dynamic payload, gets
a Format Error. Of the COLLISION_AVOIDANCE_SYMBOLs received together the smallest Slot ID goes; later in the same time
instant a larger one is dropped and a smaller one goes too (the nodes keep the smallest, as the specification requires).
The other symbols go at once. Runtime configuration: a section of Boolean constants answers `fmi3GetBoolean` for the
`DeliveryOnBoundary` outputs (value references from 10000).

Tests: static slot, delivery at the end of the frame, last is best and Transmit after the action point (next
iteration), conflict, dynamic segment planned again when an earlier slot gets a frame, frame postponed to the next
iteration, Cancel, configuration errors, collision avoidance symbols, injected masks. `fmutool -check` finds no error on
a generated FlexRay FMU.

Open point: the FlexRay demos of `tests/data/ls-bus-demos` still use the API of 1.1.0-alpha.1: their `FLEXRAY_CONFIG`
has 35 bytes instead of the 37 of `v1.3.0-rc.1`, so the bus answers with a Format Error and stops at their first
Transmit. The open point of the toolbox plan `ls_bus_1_3.md` (startup that stops after its first cycles) cannot be
settled with `fmu-bus` until the demos are ported to the API of the RC.

Limits: the symbol window and the NIT are not simulated (symbols go at once); the frames of the static segment are not
checked against the slot ownership of the nodes beyond the conflict; channels A and B share the timing of the slot.

- `Configuration` of type `FLEXRAY_CONFIG` mandatory at the first Event Mode; compatibility check between nodes,
  refusal of the simulation on incompatibility (the Bus Simulation then does not forward these operations).
- Startup by the coldstart nodes (D17): `Symbol` `COLLISION_AVOIDANCE_SYMBOL` forwarded immediately, `Start
  Communication` with `Start Time`.
- Static segment (slots) and dynamic segment (minislots), channels A and B, `Cancel`, `Confirm`, `Bus Error`;
  `DeliveryOnBoundary` parameter of the Configuration Terminal.
- Wake-up through `Symbol` `WAKEUP_SYMBOL`; injected errors through the error input.
- Unit tests; integration with `tests/data/ls-bus-demos/flexray-node*.fmu`; feed back to the open point of the toolbox
  plan `ls_bus_1_3.md` (startup that stops after its first cycles).

**To decide with the user at the start of the step**: `DeliveryOnBoundary` fixed by the generator or a structural
parameter; the scope of the dynamic segment (minislot counting, latest transmission start); the encoding of the error
input for FlexRay.

### Step 8 — Cross-platform and robustness

**Done, for macOS only.** Decisions (validated with the user, 2026-12-09): macOS only for now, Linux and Windows are
postponed; the runtime binaries in `fmu_bus/resources/<platform>/` are not versioned; on macOS the binary of the
architecture of the machine (`aarch64-darwin`).

Done:
- Option `FMU_BUS_SANITIZE` (AddressSanitizer and UndefinedBehaviorSanitizer); the 49 native tests run clean under it.
- `-Wpedantic`; the copied headers are included as `SYSTEM` (their warnings, such as the flexible array member in a
  union of `fmi3LsBusEthernet.h`, are not ours).
- Robustness test: each engine receives 400 pseudo-random operations (known op codes with right or wrong lengths,
  random arguments), with random error injections, steps and resets; the bus must answer some of them and never crash.
  Found on the way: the first version of the test created a new instance after `fmi3Reset` instead of initializing the
  same one (`importer_reset` now does it).
- Test of `fmi3SetDebugLogging`: the events are logged only when the category `logEvents` is enabled.
- Portability read through: `libm` linked on Linux (`ceil`, `fabs`), `_CRT_SECURE_NO_WARNINGS` and `/std:c11` for MSVC,
  `__attribute__` defined away on Windows, `install(... RUNTIME ...)` for the DLL. Not compiled on Linux or Windows.
- LS-BUS 1.3.0 final: not released (checked 2026-12-09, `v1.3.0-rc.1` is the last tag).

Postponed: build and tests on Linux and Windows, FMUs with the binaries of several platforms.

- Build and run the tests on Linux and Windows; generator test producing one FMU with the three platforms.
- Reset/terminate, buffers at their limits, operations with invalid lengths (`Format Error`), logging levels.
- Update to the final LS-BUS 1.3.0 if it is released by then (headers, behaviors).

**To decide with the user at the start of the step**: how the binaries of the three platforms are gathered without
CI (D12).

### Step 9 — User documentation

**Done.** Decision (validated with the user, 2026-12-11): mkdocs, as the toolbox (theme material, without the plugins
`minify` and `mkdocstrings` it does not need). `mkdocs.yml` publishes `docs/` but `docs/local/`: home, getting started
(build, generator, exit codes, use in the toolbox container), description of the network (keys, parameters per bus),
FMI interface (variables and value references, `ErrorInjection` per bus, terminals, clocks, errors of the simulation,
logging), one page per bus (behavior, errors, limits), development (layout, engines, runtime configuration, tests).
Extra `docs` of the package; `mkdocs build --strict` passes. The README points to the documentation.

- `README.md` and `docs/`: installation, the command line tool, the JSON format with an example per bus, the FMI
  interface of the generated FMU (variables, clocks, error input and its codes, parameters), the behavior simulated for
  each bus and its limits (no Ethernet switch, no coldstart emulation), how to use it with the toolbox container.
- Move this plan to `docs/local/done`.

**To decide with the user at the start of the step**: the format of the documentation (Markdown in the repository,
or mkdocs like the toolbox).

---

## Open points

- Linux and Windows: build, tests, FMUs with the binaries of several platforms (step 8).
- LS-BUS 1.3.0 final: not released on 2026-12-09; update the headers and the MIME types when it is.
- No Network FMU that follows `v1.3.0-rc.1` is at hand for LIN, Ethernet and FlexRay: the demos of
  `tests/data/ls-bus-demos` (branch `lin-ethernet` of `fmi-ls-bus-examples`) send no `NODE_TYPE` (LIN) or `Configuration`
  (Ethernet), and the FlexRay demos use the API of 1.1.0-alpha.1. To be fixed in `fmi-ls-bus-examples`.
- CAN XL frame format to be checked against ISO 11898-1:2024.
