# Changelog

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/); the versions follow
[PEP 440](https://peps.python.org/pep-0440/), from the git tags (`V<version>`).

## Unreleased

### Added

- `fmu-bus-import`: the description of a cluster of a network database (DBC, LDF, ARXML, FIBEX), extra `import`; the
  button `Import…` of the GUI.
- Parameter `STRICT` (CAN, LIN, Ethernet, FlexRay): a rule broken by a Network FMU stops the simulation, or, when
  false, is a warning and a `Format Error`.
- CLI: `--check`, `--dump-config`, `--platform`; `SOURCE_DATE_EPOCH` for reproducible FMUs; `FMU_BUS_INSTALL_DIR`.
- `examples/fmpy_master.py`: a master algorithm written with FMPy.
- Documentation: architecture and sequence diagrams, engines, Python API, import, quality tools.
- Tests: the networks of the demo and the FMPy master in the integration tests, FMPy validation and the checker of
  the toolbox on every bus type, GUI tests in CI, fuzz targets, coverage, ruff, mypy, clang-tidy.

### Changed

- License: the runtime embedded in the generated FMUs has an additional permission (`RUNTIME-EXCEPTION.md`): the
  FMUs may be conveyed under terms of one's choice.
- The FMU follows the state machine of FMI 3.0: a function called in a state where it is not allowed answers
  `fmi3Error`, and `fmi3Error` moves the FMU to *Terminated*. Clocked variables are set and read while their clock is
  active (`Tx_Data` cannot be read any more while its `Tx_Clock` is inactive).
- Tolerance of the time instants: relative above 10⁵ s.
- CAN: a `BUS_OFF` node receives no more frames nor Bus Errors. LIN: a Response during a Header collides with it.
  FlexRay: `Transmit` (last is best) and `Cancel` act on the frames waiting on an overlapping channel.
- The FMU is written atomically.

### Fixed

- CAN: use after free when the winner of an arbitration that has not started yet goes `BUS_OFF`.
- The name of the FMU was the name of the last parameter of the description.
- Reading of `fmu_bus.txt`: a NUL character, the version line, a number of entries larger than the file (allocated
  before).
- A NULL instance, and an instance whose `fmi3Reset` failed, answer `fmi3Error` without crashing.
- Windows: resource paths with non-ASCII characters.
- FlexRay: more than 64 frames in a slot; 64-bit ids.

## 0.0.1

First version: Bus Simulation FMUs of FMI-LS-BUS 1.3.0-rc.1 for CAN (CAN FD, CAN XL), LIN, Ethernet, FlexRay and an
ideal bus; generator, command line, graphical interface, demo with fmi-ls-bus-examples.
