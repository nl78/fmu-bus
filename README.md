<img src="fmu_bus/icons/icon.svg" alt="fmu-bus" width="96" align="right">

# fmu-bus

[![CI](https://github.com/nl78/fmu-bus/actions/workflows/ci.yml/badge.svg)](https://github.com/nl78/fmu-bus/actions/workflows/ci.yml)
[![Documentation](https://github.com/nl78/fmu-bus/actions/workflows/make_doc.yml/badge.svg)](https://nl78.github.io/fmu-bus/)
[![PyPI](https://img.shields.io/pypi/v/fmu-bus)](https://pypi.org/project/fmu-bus/)

Generator of **FMI-LS-BUS Bus Simulation FMUs**. A generated FMU simulates one network (CAN, CAN FD, CAN XL, LIN,
Ethernet or FlexRay) with its timing — transmission time from the baud rate, arbitration, collisions, errors,
confirmations, status and wake-up — between the Network FMUs connected to its Bus Terminals.

- FMI 3.0 Co-Simulation, FMI-LS-BUS 1.3 (headers of `v1.3.0-rc.1` in `include/ls-bus`).
- One C runtime (`runtime/`) shared by every generated FMU; the Python package `fmu_bus` writes
  `modelDescription.xml`, the terminals and the configuration of the runtime from a JSON description of the network.

Documentation: <https://nl78.github.io/fmu-bus/>.

## Install

```
pip install fmu-bus
```

The package holds the runtime of `x86_64-windows`, `x86_64-linux` and `aarch64-darwin`.

## Build the runtime

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release
```

The tests can also run under AddressSanitizer and UndefinedBehaviorSanitizer:

```
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DFMU_BUS_SANITIZE=ON
cmake --build build-asan && ./build-asan/fmu_bus_tests
```

Then copy the runtime into the Python package, where the generator takes it:

```
cmake --install build --config Release
```

## Install the generator

```
python3 -m venv .venv
.venv/bin/pip install -e '.[test]'
.venv/bin/pytest tests/generator
```

The integration tests use the FMU Manipulation Toolbox and FMPy: `pip install -e '.[integration]'`, then `pytest`.

## Generate an FMU

```
fmu-bus description.json -o Bus.fmu
```

```json
{
  "name": "IdealCan",
  "bus": "IDEAL",
  "network": "CAN",
  "nodes": ["Node1", "Node2"]
}
```

The graphical interface edits the description, saves it and generates the FMU, with a schematic of the bus:

```
pip install 'fmu-bus[gui]'
fmu-bus-gui [description.json]
```

![fmu-bus-gui: a CAN bus with 3 nodes](docs/assets/gui.png)

## License

fmu-bus is free software, under the GNU General Public License version 3 (`LICENSE.md`, full text in `COPYING`).
The style of the graphical interface and its images come from the
[FMU Manipulation Toolbox](https://github.com/grouperenault/fmu_manipulation_toolbox), under the BSD 2-Clause License
(`fmu_bus/gui/fmu-manipulation-toolbox-LICENSE.txt`).
Each generated FMU contains the runtime of fmu-bus: it holds these licenses in `documentation/licenses/`.

It includes the headers of FMI 3.0 (`include/fmi3`) and of FMI-LS-BUS (`include/ls-bus`), under the BSD 2-Clause
License (`include/ls-bus/LICENSE.txt`, and the header of each FMI file). The FMUs of `demo/nodes/original` are the demos
of fmi-ls-bus-examples, under the BSD 2-Clause License (`demo/nodes/LICENSE.txt`).
