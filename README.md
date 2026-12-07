# fmu-bus

Generator of **FMI-LS-BUS Bus Simulation FMUs**. A generated FMU simulates one network (CAN, CAN FD, CAN XL, LIN,
Ethernet or FlexRay) with its timing — transmission time from the baud rate, arbitration, collisions, errors,
confirmations, status and wake-up — between the Network FMUs connected to its Bus Terminals.

- FMI 3.0 Co-Simulation, FMI-LS-BUS 1.3 (headers of `v1.3.0-rc.1` in `include/ls-bus`).
- One C runtime (`runtime/`) shared by every generated FMU; the Python package `fmu_bus` writes
  `modelDescription.xml`, the terminals and the configuration of the runtime from a JSON description of the network.

Status: under development, see `docs/local/fmu_bus.md`.

## Build the runtime

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release
```

## Install the generator

```
python3 -m venv .venv
.venv/bin/pip install -e '.[test]'
.venv/bin/pytest
.venv/bin/fmu-bus --version
```
