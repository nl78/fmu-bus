# Plan: review and maturity of `fmu-bus`

**Created**: 27 December 2026 — **Status**: done (steps 1-10), on the branch `maturity` — **Repository**: `github.com/nl78/fmu-bus`

## Context

`fmu-bus` V0.0.1: C runtime (~4,400 lines, 5 engines), Python generator, CLI and GUI, 51 native tests, 69 generator
tests, CI on 3 platforms, mkdocs site. The design is clean and well commented: lazy processing of the operations, one
scheduler shared by the engines, a narrow engine interface (`engine_t`), strict parsing of the operations with
Format Error answers, sanitizers in CI.

This plan covers four topics: the code review (§1), the documentation (§2), the missing features (§3) and the
conformance to the standards (§4), then the steps (§5). Every finding has an id (R*, D-doc*, F*, S*) referenced by the
steps.

Scope of the review: `runtime/` (read in full), `fmu_bus/*.py` (read in full), `fmu_bus/gui/` (only the path that
generates the FMU), tests, CMake, CI, documentation. The GUI itself was not reviewed in depth.

---

## 1. Code review

### 1.1 Confirmed defects

| Id | Severity | Where | Defect | Evidence |
|---|---|---|---|---|
| R1 | **Critical** | `runtime/engine_can.c:473-479` | A node that sends `Status = BUS_OFF` while it has won an arbitration that starts later (during the intermission) has every frame dropped, `pending[0]` included, but `transmitting` and the `TIMER_END_OF_FRAME` remain. At the end of the frame, `end_of_frame()` reads the freed `pending[0]` and `drop_first()` decrements `count` from 0 (size_t wrap → huge `memmove`). | Reproduced under ASan: *heap-use-after-free* in `end_of_frame` → `bus_deliver` (Node1 loses the arbitration, sends BUS_OFF at the end of the first frame). |
| R2 | **High** | `fmu_bus/description.py:100` | The loop over `parameters` reuses the variable `name`: as soon as the description has parameters, the FMU gets the name of the **last parameter** (`modelName`, `modelIdentifier`, binary, file name). Also hits the GUI (`gui/model.py` calls `parse`). | `fmu-bus` on the example of `docs/index.md` (`"name": "Powertrain"`, `CAN_BAUDRATE`) writes `CAN_BAUDRATE.fmu` with `binaries/aarch64-darwin/CAN_BAUDRATE.dylib`. No test has a name together with parameters. |

### 1.2 Robustness and FMI API (from reading the code)

| Id | Severity | Where | Finding |
|---|---|---|---|
| R3 | Medium | `bus.c:345` | `bus_reset()`: if `engine->create()` fails, `engine_state` stays NULL (or half built) and the next calls run the engine on it (NULL dereference). The instance should be marked as unusable and every call should answer `fmi3Error`. |
| R4 | Medium | `fmi3.c` | No check of the FMI 3.0 state machine: `fmi3SetBinary`/`fmi3SetClock` are accepted in Step Mode or before initialization, `fmi3GetIntervalDecimal` outside the Event Mode, etc. `bus->mode` is kept but only `fmi3DoStep` checks it. FMI 3.0 requires `fmi3Error` for a function called in a state where it is not allowed. |
| R5 | Medium | `fmi3.c:47`, getters | `fmi3SetDebugLogging` and every getter and setter dereference `instance` without checking it for NULL (an importer calling them after a failed instantiation crashes). |
| R6 | Medium | `config.c:263` | `fopen()` of `resourcePath` (UTF-8 in FMI 3.0): fails on Windows for a path with non-ASCII characters (needs `_wfopen` after conversion). |
| R7 | Medium | `scheduler.h:15` | Absolute tolerance of 1e-10 s: at t ≈ 10⁶ s (11.6 days) it is below one ULP of a double; at long simulation times the "same time instant" tests degrade. Options: a relative tolerance, or an integer time base (ticks) with `fmi3GetIntervalFraction`. |
| R8 | Low | `engine_lin.c:326-337` | A Response that starts while a Header is on the bus is ignored ("no Header waits for it") instead of colliding, whereas a Header during a Response collides; the documentation says "a Header and a Response" collide. |
| R9 | Low | `engine_can.c:531`, `engine_ethernet.c:490` | `destroy()` finds the end of the array of nodes by a sentinel (`status != 0`, `idle >= 0`). With a negative start time, `idle` may be negative: the loop stops early (leak). Store the number of nodes instead. |
| R10 | Low | `engine_flexray.c:315` | `decide()` keeps at most 64 frames of a slot in `group[64]`, silently. |
| R11 | Low | `engine_flexray.c:475` | `next_id` (signed `int`) and `TIMER_ENTRY + id` overflow after ~2·10⁹ Transmits (undefined behavior; ~30 h of simulation at 20,000 frames/s). |
| R12 | Low | `engine_flexray.c:535` | Cancel needs the exact channel, whereas "last is best" replaces a frame whatever its channel. |
| R13 | Low | `engine_can.c` | Frames are delivered to the BUS_OFF nodes. (A CAN XL Transmit with `ide = 1` is accepted: not a defect, the CAN XL Transmit of LS-BUS has an `ide` field, and `docs/buses/can.md` documents it.) |
| R14 | Low | `engine_lin.c:389` | `commander` is not reset when the commander later configures itself as a responder. |
| R15 | Low | `bus.c:120` | The data of a Format Error is limited to `0xFFFF - sizeof(header)` bytes, whereas `dataLength` (UInt16) allows 0xFFFF. |
| R16 | Info | engines | Policy: a rule broken by a Network FMU (rate mismatch, Transmit before Configuration, two LIN commanders...) stops the whole simulation (`ENGINE_ERROR`). A "strict / lenient" mode (warning + Format Error) would be more convenient for integration work. **Decision D6.** |

### 1.3 Generator, build, packaging

| Id | Severity | Finding |
|---|---|---|
| R17 | Low | `generate()` writes the zip in place: a failure leaves a partial FMU. Write to a temporary file, then rename. |
| R18 | Low | FMUs are not reproducible (zip timestamps, `generationDateAndTime`): support `SOURCE_DATE_EPOCH`. |
| R19 | Low | `CMakeLists.txt`: `install()` writes into the source tree (`fmu_bus/resources/`). Acceptable as a developer convenience, but should be overridable (`FMU_BUS_INSTALL_DIR`). |
| R20 | Info | `parse()` loads the schema twice; `Parameter.type` is a Python type checked by hand next to the JSON schema (two sources of truth for the parameters: `buses.py` and `description.schema.json`). |

### 1.4 Tests and quality tooling

| Id | Finding |
|---|---|
| R21 | Regression tests missing for R1 and R2 (no test with `name` + `parameters`, none with BUS_OFF during the intermission). |
| R22 | The integration checker runs on the IDEAL CAN FMU only: neither the CAN, LIN, Ethernet and FlexRay FMUs nor `fmpy.validate` are checked. |
| R23 | The container test is skipped in CI (Network FMUs of the toolbox not available), whereas `demo/nodes/original/` already holds the BSD-licensed FMUs of fmi-ls-bus-examples. |
| R24 | GUI tests are not run in CI (`pytest-qt` / PySide6 not installed: only `test_model.py` runs). |
| R25 | No coverage measurement (gcov/llvm-cov, pytest-cov), no static analysis (clang-tidy, cppcheck), no Python linting/typing (ruff, mypy), no formatting configuration (`.clang-format`). |
| R26 | `robustness_random_operations` fuzzes the operations; the parser of `fmu_bus.txt` and the FMI call sequences are not fuzzed (libFuzzer target possible). |

---

## 2. Documentation

The user documentation is complete and precise (one page per bus, FMI interface, description, GUI, demo, development).
Missing:

| Id | Gap | Proposal |
|---|---|---|
| D-doc1 | No diagram | Enable Mermaid in mkdocs (`pymdownx.superfences` custom fence). Diagrams: architecture (generator → FMU → `fmi3.c` → `bus.c` → scheduler → engines), FMI state machine of the Bus Simulation FMU, and **sequence diagrams**: instantiation and initialization; Rx path (Rx_Data/Rx_Clock → `fmi3UpdateDiscreteStates`); Tx path (`fmi3GetIntervalDecimal` → countdown → Tx_Clock → `fmi3GetBinary`); per bus: CAN arbitration + Confirm/Arbitration Lost, LIN Header/Response/No Response, Ethernet collision/medium busy, FlexRay static/dynamic slot. |
| D-doc2 | Thin developer documentation | A "Developer guide" section: architecture and data flow, scheduler invariants (order by (time, seq), tolerance), timer id conventions per engine, ownership of the memory of the operations, **how to add an engine** (step by step, with a skeleton), versioning of `fmu_bus.txt`, how to update the FMI and LS-BUS headers, debugging with `logEvents` and the sanitizers, coding conventions. |
| D-doc3 | No reference of the Python API | `mkdocstrings` page for `fmu_bus.description` and `fmu_bus.generator` (`parse`, `load`, `generate`), with an example of use from Python. |
| D-doc4 | Examples | An `examples/` directory: one description per bus (realistic values), and a **Python importer** script (FMPy) that drives the Bus Simulation with its countdown clocks, the reference for integrators; tutorial page "Integrate the Bus Simulation in your master algorithm". |
| D-doc5 | Model fidelity | A "Limitations and assumptions" page that gathers what each engine does not simulate (§3), so that users know the validity domain; plus the results of `demo/compare.py` as a validation page. |
| D-doc6 | Project files | `CHANGELOG.md` (Keep a Changelog), `CONTRIBUTING.md`, issue and pull request templates; `SECURITY.md` if wanted. |
| D-doc7 | Conformance | A "Conformance" page: FMI 3.0 and LS-BUS features supported / not supported, versions of the headers and MIME types, validators passed (§4). |
| D-doc8 | Troubleshooting | FAQ: `eventModeUsed`, warnings "no tick announced", maxSize, token mismatch, rate conflicts. |

---

## 3. Missing features (backlog, to be prioritized: decision D7)

### FMI / runtime

| Id | Feature | Value |
|---|---|---|
| F1 | `fmi3GetFMUState` / `fmi3SetFMUState` / serialization | Rollback and iterative masters; some importers need it. |
| F2 | Engine parameters as FMI parameters (`causality="parameter"`, fixed/tunable) instead of values frozen at generation | One FMU reusable with several bit rates; more standard. |
| F3 | Bus statistics as outputs: bus load, frames, errors per node | Observability without parsing the Tx_Data. |
| F4 | Trace of the traffic written by the FMU (PCAP-NG, or ASC/BLF for CAN) | Analysis in Wireshark / usual tools. |
| F5 | Targeted error injection: per node, per ID, at scheduled times, bit error rate, from the description | Today one global Int32 input, applied to the next frame. |
| F6 | Exact time: `fmi3GetIntervalFraction` and an integer time base | Fixes R7, bit-exact timing. |
| F7 | More platforms: `aarch64-linux`, `x86_64-darwin` (or universal macOS binary) | Linux ARM runners, Intel Macs. |

### Per bus (fidelity)

| Id | Bus | Feature |
|---|---|---|
| F8 | CAN | Automatic retransmission after an error, error frames with their duration, TEC/REC counters and the ERROR_PASSIVE / BUS_OFF states computed by the bus. |
| F9 | LIN | Response space and inter-byte space, checksum and PID parity check, sleep (go-to-sleep command). |
| F10 | Ethernet | CSMA/CD backoff and retransmission, 10BASE-T1S PLCA (IEEE 802.3cg), VLAN tag, several segments with a switch. |
| F11 | FlexRay | Separate timing of channels A and B, symbol window and NIT, startup / clock synchronization (at least the warnings). |

### Tooling

| Id | Feature |
|---|---|
| F12 | Generation of the description from network databases: DBC (CAN), LDF (LIN), FIBEX / ARXML (FlexRay, Ethernet). |
| F13 | CLI: `--check` (validate without writing), `--platform` (choose the binaries), `--dump-config`. |

---

## 4. Conformance to the standards

| Id | Standard | Status | Action |
|---|---|---|---|
| S1 | FMI-LS-BUS 1.3 | Headers `v1.3.0-rc.1`, manifest `fmi-ls-version="1.3.0-rc.1"`, MIME types CAN `1.0.0`, LIN/Ethernet/FlexRay `1.0.0-rc.1`. | Follow the final 1.3.0: update the headers, the manifest and the MIME versions together (one constant), and check them in a test against the headers. |
| S2 | FMI-LS-BUS | `ErrorInjection` and the encoding of its values are an extension of fmu-bus, not part of LS-BUS. | Document it as a vendor extension; check whether LS-BUS 1.3 defines a mechanism. |
| S3 | FMI 3.0 state machine | Not enforced (R4). | Table of the allowed functions per state, `fmi3Error` otherwise, tests. |
| S4 | FMI 3.0 modelDescription | Accepted by the checker of the toolbox (IDEAL CAN only). | Validate every bus type with FMPy (`validate_fmu`), the FMI 3.0 XSD and, when possible, `fmusim` of the Reference FMUs; check the `ModelStructure` (`InitialUnknown` of the clocked outputs). |
| S5 | FMI 3.0 strings | UTF-8 paths on Windows (R6). | Fix and test with a non-ASCII path. |
| S6 | Interoperability | Tested in the FMU Container of the toolbox and against the reference Bus Simulation (demo). | Run the demo FMUs in CI; test with at least one other importer (FMPy master script of D-doc4; others: decision D8). |
| S7 | ISO 11898-1 (CAN) | Exact bit stuffing for CC/FD; CAN XL approximated (ADS/DAS); no automatic retransmission (F8). | List in the "Limitations" page. |
| S8 | ISO 17987 (LIN), IEEE 802.3, ISO 17458 (FlexRay) | Nominal times; see F9-F11. | List in the "Limitations" page. |
| S9 | Python packaging | PEP 517/621/639, setuptools-scm, Trusted Publishing: good. | Add `ruff` + `mypy` (R25). |
| S10 | Licensing | Runtime GPL-3.0-only, embedded in every generated FMU: every FMU distributed by a user is under the GPL. | **Decision D5**: keep it, or a runtime exception / LGPL / BSD for `runtime/`. |

---

## 5. Steps

Decisions (validated with the user, 2026-12-27):

| # | Subject | Decision |
|---|---|---|
| D1 | Order of the phases | Fixes → quality → conformance → documentation → features. |
| D2 | State machine (R4) | Strict: `fmi3Error` with a message in `logStatusError`. |
| D3 | Time base (R7) | Relative tolerance (F6, integer time base, not retained). |
| D4 | Network FMUs in CI (R23) | Compiled in CI from the sources of fmi-ls-bus-examples (`demo/build.py`). |
| D5 | License of the runtime (S10) | B: GPL-3.0 with an exception (Bison-style) for the runtime embedded in the generated FMUs, which may be distributed under terms of the user's choice; modifications of the runtime stay GPL (comparison in §6). |
| D6 | Broken rules of the Network FMUs (R16) | Parameter `STRICT`: stop the simulation by default (as today), lenient mode (warning + Format Error) on option. |
| D7 | Features (§3) | Tooling only: F12 (import of network databases) and F13 (CLI). F1-F11 stay in the backlog, not planned. Scope of F12: D9. |
| D8 | Importers (S6) | FMPy master script (example and CI test). |
| D9 | Scope of F12 | DBC (CAN), LDF (LIN), ARXML (AUTOSAR: CAN, LIN, FlexRay, Ethernet), FIBEX (FlexRay); the parsing libraries in an optional extra `fmu-bus[import]`, the core keeps `jsonschema` only. |

Each step ends with a prepared commit message. Nothing is pushed: the user pushes.

### Step 1 — Fix the confirmed defects (R1, R2, R21)

**Done.**

- R1: in `receive_status`, when the dropped frames include the one that won an arbitration (`can->sender == node`
  and not on the wire yet), cancel `TIMER_END_OF_FRAME`, reset `transmitting` and arbitrate again; `end_of_frame()`
  checks `count > 0`. Native test: BUS_OFF of the winner during the intermission, under the sanitizers.
- R2: rename the loop variable; tests in `tests/generator` (name + parameters, CLI output file name) and
  `tests/gui/test_model.py`.

Commit: `Fix use-after-free of CAN BUS_OFF during the intermission, and FMU name taken from the last parameter`

### Step 2 — Robustness of the runtime (R3, R5, R6, R8-R15)

**Done.** The Windows branch of `config_fopen()` is compiled and tested by the CI only (not on macOS).

- NULL instance checks; instance marked unusable after a failed `fmi3Reset`.
- `_wfopen` on Windows for UTF-8 paths, tested with a non-ASCII resource directory.
- Engines: number of nodes stored (no sentinel), FlexRay group without a fixed limit and 64-bit ids, Transmit and
  Cancel on overlapping channels (R12, decided 2026-12-27), BUS_OFF nodes receiving nothing (R13, decided 2026-12-27), LIN Response during a Header, LIN commander reset, Format
  Error limit.
- One native test per fix.

Commit: `Runtime: robustness of the FMI entry points, Windows UTF-8 paths and edge cases of the engines`

### Step 3 — FMI 3.0 state machine (R4, S3), relative tolerance (R7), parameter STRICT (R16)

**Done.** The allowed calls come from the lists of FMI 3.0.2 (§2.3, §4.2); a function answering `fmi3Error` moves
the FMU to Terminated (§2.3.1). Two native tests read `Tx_Data` or called `fmi3GetIntervalDecimal` where FMI 3.0 does
not allow it: corrected. `demo/compare.py` gives the same results as before (toolbox container, fmi-ls-bus-examples).

- Table of the allowed functions per mode in `fmi3.c`; `fmi3Error` with a message (D2).
- Relative tolerance of the scheduler (D3), tested at large times.
- Parameter `STRICT` of every engine (D6): lenient mode answers a broken rule with a warning and a Format Error.
- Native tests of forbidden sequences.

Commit: `FMI 3.0 state machine, relative time tolerance, parameter STRICT of the engines`

### Step 4 — Quality tooling (R22-R26)

**Done**, checked locally only: the CI jobs run once pushed (the libFuzzer job could not run here: Apple clang has no
libFuzzer; its targets ran with the standalone driver under the sanitizers). Not added: `.clang-format` (the style of
the code, aligned declarations and comments, is not reproducible without reformatting every file) and cppcheck (not
installable from PyPI; clang-tidy covers the static analysis). Found on the way: a read before the line buffer in the
reader of `fmu_bus.txt` for a NUL character (fuzzer), `joinpath()` with two arguments not portable to Python 3.10
(mypy), a GUI test not updated at step 3 (the GUI tests did not run), and the locale of the user set by `QApplication`
in the process of the tests (the messages of the runtime follow the locale of the host: kept, decided 2026-12-27).
Coverage of the runtime by the native tests: 84 % of the lines, 66 % of the branches.

- CI: checker of the toolbox and `fmpy.validate` on one FMU per bus type; container simulations with the Network FMUs of
  fmi-ls-bus-examples compiled in CI (D4); GUI tests with `pytest-qt` (offscreen); coverage (llvm-cov + pytest-cov, report as an
  artifact); `clang-tidy`/`cppcheck`, `ruff`, `mypy`; `.clang-format`.
- libFuzzer target for `config_read` and for the sequences of FMI calls (run locally, short run in CI).

Commit: `CI: validation of every bus type, container tests, GUI tests, coverage and static analysis`

### Step 5 — Generator and packaging (R17-R20, F13)

**Done.** R20: the schema is read once; the parameters have a single source, `buses.py` (the schema does not
list them), whose defaults are checked against `docs/description.md` by a test.

- Atomic write, `SOURCE_DATE_EPOCH`, overridable install directory, one source of truth for the parameters.
- CLI (F13): `--check`, `--dump-config`, `--platform`.

Commit: `Generator: atomic and reproducible FMUs, CLI --check, --dump-config and --platform`

### Step 6 — Conformance (S1, S2, S4, S6)

**Done.** Checked against the specification of FMI-LS-BUS v1.3.0-rc.1 (the latest tag, 4 November 2026; no final
1.3.0 yet): MIME types (§5.3.4), manifest (`fmi-ls-version="1.3.0-rc.1"`, `isBusSimulationFMU`), configuration
variables of a Bus Simulation (`output`, `constant`), countdown Tx clocks; LS-BUS defines no error injection, which
it leaves to the Bus Simulation. The XSD of FMI 3.0 is checked by `fmpy.validate_fmu` (step 4); the
`InitialUnknown` question is not settled by the validators, which all accept the `ModelStructure`. The FMPy master
script is `examples/fmpy_master.py` (documented at step 10).

- One constant for the LS-BUS version, MIME versions checked against the headers; update to LS-BUS 1.3.0 when
  released.
- XSD and `ModelStructure` checks; FMPy master script used as an interoperability test.
- `ErrorInjection` documented as an extension.

Commit: `Conformance: LS-BUS versions in one place, validation of the modelDescription, FMPy importer test`

### Step 7 — Import of network databases (F12)

Decided at the start of the step (2026-12-27): command `fmu-bus-import` that writes a description (the CLI of
`fmu-bus` unchanged); `--cluster` needed when the database has several clusters; Import in the GUI. Libraries, one
per format: canmatrix (DBC), ldfparser (LDF), autosar-data (ARXML, every cluster), the standard library (FIBEX):
canmatrix alone reads neither the LIN, FlexRay and Ethernet clusters of ARXML nor the FlexRay of FIBEX, and loses
the nodes of a LDF that publish no frame.

- 7a. **Done.** Package `fmu_bus/importer`, command `fmu-bus-import`, DBC.
- 7b. **Done.** LDF.
- 7c. **Done.** FIBEX.
- 7d. **Done.** ARXML; its test file is written by `tests/importer/data/make_arxml.py` (autosar-data), so that it
  follows the schema of AUTOSAR.
- 7e. **Done.** Import in the GUI (button `Import…`).

Extra `import` in `pyproject.toml`; the choice of the library of each format (cantools, canmatrix, ldfparser...)
is proposed to the user at the start of its sub-step. One sub-step per format, in this order: DBC, LDF, FIBEX, ARXML: description (`nodes`, bit rates, parameters) generated from the database,
CLI option and GUI import, tests with sample files, documentation page; one commit message per sub-step.

### Step 8 — License of the runtime (D5)

**Done.** Text of the exception validated by the user (2026-12-27): the FMUs may be conveyed under terms of one's
choice, with the runtime unmodified or modified with its source code made available under GPL-3.0 with the
exception. SPDX accepts no custom exception after `WITH`: the expression is
`GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception`.

- Text of the exception (Bison-style: the runtime embedded in an FMU generated by fmu-bus may be distributed under
  terms of your choice; a modified runtime may keep or remove it), proposed to the user before it is written.
- `LICENSE.md`, headers of the files of `runtime/`, `fmu_bus/licenses/` (copied into the FMUs), `pyproject.toml`
  (`license` expression with the exception), check by `tools/check_wheel.py` that the FMUs hold it.

Commit: `License: GPL-3.0 with an exception for the runtime embedded in the generated FMUs`

### Step 9 — Developer documentation (D-doc1-D-doc3, D-doc6)

**Done.** The Mermaid diagrams are checked by the strict build of mkdocs only: no renderer of Mermaid here.

- Mermaid in `mkdocs.yml`; architecture, state machine and sequence diagrams (generic and per bus).
- Developer guide (architecture, scheduler invariants, adding an engine with a skeleton, headers update, debugging).
- Python API reference (`mkdocstrings`); `CHANGELOG.md`, `CONTRIBUTING.md`, GitHub templates.

Commit: `Documentation: architecture and sequence diagrams, developer guide, Python API, changelog`

### Step 10 — User documentation (D-doc4, D-doc5, D-doc7, D-doc8)

**Done.** The validation results stay in `docs/demo.md` (`demo/compare.py`), referenced by the page Conformance
rather than copied.

- `examples/` (one description per bus, FMPy importer script) and the tutorial "Integrate the Bus Simulation".
- Pages "Limitations and assumptions", "Conformance", "Validation" (results of `demo/compare.py`), FAQ.
- License (D5) explained in the README and in `docs/index.md`.
- Update of `index.md`, `getting-started.md`, the pages of the buses and the README for every change of steps 1-8.

Commit: `User documentation: examples, integration tutorial, limitations, conformance and FAQ`

---

## 6. License of the runtime (input for D5)

Every generated FMU contains the compiled runtime (`binaries/`), the XML files written by the generator, and the
licenses. The XML files are output of the generator, not code of fmu-bus: the question is the license of the runtime
**binary**, and of the FMUs or containers it is distributed with. Not legal advice.

| | A. GPL-3.0-only (today) | B. GPL-3.0 + generated-FMU exception (Bison-style) | C. Generator GPL, runtime LGPL-3.0 | D. Generator GPL, runtime MPL-2.0 | E. Generator GPL, runtime BSD-2/MIT |
|---|---|---|---|---|---|
| Use the generator, generate FMUs | free | free | free | free | free |
| Distribute an unmodified generated FMU | GPL applies to the FMU: provide the sources of the runtime (or a written offer), GPL notice | free, keep the notices; the exception removes the GPL obligations for the FMU | provide the sources of the runtime (or offer), LGPL notice | say where the sources of the runtime are (link to the repository is enough), MPL notice | keep the copyright notice only |
| Distribute it in a container or a co-simulation with proprietary FMUs (same process) | risk: may be seen as a combined work, the whole under GPL | free | free: dynamic library, replaceable by the user | free | free |
| **Modify the runtime**, use it in-house | free, no publication | free | free | free | free |
| **Modify the runtime**, distribute FMUs with it | publish the modified sources under GPL | as A for the modified runtime; the exception stays only if the modifier keeps it (it may be removed) | publish the modified runtime sources under LGPL | publish the modified **files** under MPL (other files free) | free, no publication |
| Proprietary fork of the runtime | no | no (modifications stay GPL, the exception covers the use of the output) | no | only for new files, the modified files stay MPL | yes |
| Modify the generator and distribute it | GPL | GPL | GPL | GPL | GPL |
| Compatible with the BSD headers of FMI / LS-BUS and the toolbox style | yes | yes | yes | yes | yes |
| Typical precedent | — | Bison (parser skeleton), GCC Runtime Library Exception | glibc, Qt | Firefox | FMI Reference FMUs, fmi-ls-bus examples (BSD) |
| Acceptance by industrial users | low: FMUs often distributed to suppliers / customers | high | medium (legal review of LGPL often needed) | medium to high | highest |

Notes:
- B needs the text of the exception (e.g. "the runtime embedded in an FMU generated by fmu-bus may be distributed under
  terms of your choice"), written in `LICENSE.md` and in the headers of `runtime/`.
- Changing the license needs the agreement of every copyright holder of `runtime/` (today: the author only).
- With C, D and E, the generator stays GPL; the source tree then has two licenses (`runtime/` and the rest), declared
  in `pyproject.toml` (`license = "GPL-3.0-only AND <runtime license>"`) and in the headers of the files.
