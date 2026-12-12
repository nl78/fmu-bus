# Getting started

## Install

```
pip install fmu-bus
```

The package holds the runtime of every supported platform (`x86_64-windows`, `x86_64-linux`, `aarch64-darwin`). To
work on the sources, build the runtime and install the package from the clone, as below.

## Build the runtime

The runtime is a C11 shared library, built with CMake 3.16 or later.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release
```

Then copy it into the Python package, where the generator takes it:

```
cmake --install build --config Release
```

The library lands in `fmu_bus/resources/<platform>/fmu_bus.<ext>`, `<platform>` being the platform tuple of FMI 3.0
(for instance `aarch64-darwin`). The generator embeds every platform found there into the FMU: a local build holds the
runtime of its own platform only.

## Install the generator from the sources

Python 3.10 or later; its only dependency is `jsonschema`.

```
python3 -m venv .venv
.venv/bin/pip install -e .
```

## Generate an FMU

```
fmu-bus <description.json> [-o <output.fmu>]
```

Without `-o`, the FMU is written as `<name>.fmu` in the current directory.

| Exit code | Meaning |
|---|---|
| 0 | FMU written |
| 1 | invalid description, or FMU not written (for instance no runtime in the package) |
| 2 | invalid command line |

An invalid description is reported with the location of each error:

```
fmu-bus: invalid description 'bus.json':
nodes/1: 'Node 2' is not valid under any of the given schemas
```

## Use it in a simulation

Connect each Network FMU to one Bus Terminal of the Bus Simulation: its `Tx_Data`/`Tx_Clock` to the `Rx_Data`/`Rx_Clock`
of the Bus Terminal, and the other way round. The importer must support FMI 3.0 clocks, the Event Mode and variable
communication steps.

With the container of the [FMU Manipulation Toolbox](https://github.com/grouperenault/fmu_manipulation_toolbox), the
terminals are linked by name:

```json
{
  "name": "network.fmu",
  "fmu": ["bus.fmu", "node1.fmu", "node2.fmu"],
  "link": [
    ["node1.fmu", "CanChannel", "bus.fmu", "Node1"],
    ["node2.fmu", "CanChannel", "bus.fmu", "Node2"]
  ],
  "step_size": 0.1
}
```

```
fmucontainer -container network.json -fmi 3
```

!!! tip
    The Bus Terminals of an Ethernet bus are grouped in a Segment Terminal named after the FMU: the container designates
    them by their path, for instance `EthBus.Node1`.

`fmutool -input bus.fmu -check` checks the generated FMU against FMI 3.0 and FMI-LS-BUS.
