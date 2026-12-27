# Development

## Layout

| Path | Content |
|---|---|
| `runtime/` | C runtime: FMI 3.0 entry points (`fmi3.c`), configuration (`config.c`), scheduler of deliveries and timers (`scheduler.c`), instance (`bus.c`), one engine per bus type (`engine_*.c`) |
| `include/fmi3`, `include/ls-bus` | headers of FMI 3.0 and FMI-LS-BUS `v1.3.0-rc.1`, copied, not edited |
| `fmu_bus/` | Python package: schema and checks of the description, generator, command line tool |
| `fmu_bus/gui/` | graphical interface `fmu-bus-gui` (PySide6): model of the form (`model.py`, without Qt), window, schematic, style of the FMU Manipulation Toolbox |
| `tests/unit/` | native tests (CTest), with a minimal importer (`importer.c`) |
| `tests/generator/` | tests of the generator (pytest) |
| `tests/gui/` | tests of the graphical interface (pytest-qt; only `test_model.py` without PySide6) |
| `fmu_bus/icons/` | icon of the FMUs (`icon.png`, `icon.svg`), drawn by `tools/make_icon.py` (Pillow) with the logo and favicon of the documentation (`docs/assets/`) |
| `tests/integration/` | the generated FMUs in the FMU Manipulation Toolbox (checker, container) |

## Engines

An engine implements `engine_t` (`runtime/engine.h`): `create`, `destroy`, `receive` (an operation received from a Bus
Terminal) and `timer` (a timer it set is due). It answers with `bus_deliver()` (an operation for the `Tx_Data` of a Bus
Terminal at a given time) and `bus_timer()` (wake up at a given time, through the `Tx_Clock` of a Bus Terminal).
Returning `ENGINE_FORMAT_ERROR` answers the sender with a Format Error, `ENGINE_ERROR` stops the simulation.

## Runtime configuration

The generator writes `resources/fmu_bus.txt`, read when the FMU is instantiated (lines starting with `#` are comments
but the first one):

```
# Version 1
<instantiationToken>
<bus type>
<VR of ErrorInjection, or -1>
<VR of the independent variable time, or -1>
<bus notifications: 0 or 1>
<NB parameters>, then <NAME> <VALUE> per line
<NB Boolean constants>, then <VR> <0|1> per line
<NB Bus Terminals>, then per line:
<VR Rx_Data> <VR Rx_Clock> <VR Tx_Data> <VR Tx_Clock> <VR BusNotifications> <maxSize Rx_Data> <maxSize Tx_Data> <NAME>
```

## Tests

```
ctest --test-dir build                          # native tests, and the fuzz targets on 2000 random inputs
pip install -e '.[test]' && pytest tests/generator
pip install -e '.[integration]' && pytest       # with the FMU Manipulation Toolbox and FMPy
pip install -e '.[test-gui]' && pytest tests/gui  # the graphical interface (PySide6, pytest-qt), without display
```

The integration tests check one FMU per bus type with the checker of the toolbox and with FMPy, and simulate the
networks of the [demo](demo.md): the Network FMUs of fmi-ls-bus-examples are compiled from their sources (a C compiler
is needed).

The native tests also run under AddressSanitizer and UndefinedBehaviorSanitizer:

```
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DFMU_BUS_SANITIZE=ON
cmake --build build-asan && ./build-asan/fmu_bus_tests
```

## Quality tools

```
pip install -e '.[lint]'
ruff check fmu_bus tests tools demo examples        # Python: pycodestyle, pyflakes, bugbear, pyupgrade (pyproject.toml)
mypy                                            # Python typing of fmu_bus
cmake -S . -B build-tidy -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DBUILD_TESTING=OFF
clang-tidy -p build-tidy runtime/*.c            # static analysis of the runtime (.clang-tidy)
```

Coverage of the runtime by the native tests (gcov, report by gcovr) and of the generator (pytest-cov):

```
cmake -S . -B build-cov -DCMAKE_BUILD_TYPE=Debug -DFMU_BUS_COVERAGE=ON
cmake --build build-cov && ctest --test-dir build-cov
gcovr --root . --object-directory build-cov --filter runtime/ --print-summary
pytest tests/generator --cov=fmu_bus
```

On macOS, give gcovr the gcov of LLVM: `--gcov-executable "xcrun llvm-cov gcov"`.

Fuzz targets (`tests/fuzz`): `fuzz_config` reads any `fmu_bus.txt`, `fuzz_fmi` runs any sequence of FMI calls on the
configurations of the native tests. With clang, libFuzzer binaries:

```
CC=clang cmake -S . -B build-fuzz -DFMU_BUS_SANITIZE=ON -DFMU_BUS_FUZZ=ON
cmake --build build-fuzz --target fuzz_config fuzz_fmi
./build-fuzz/fuzz_fmi -max_total_time=600
```

Without libFuzzer (Apple clang, gcc, MSVC), `fuzz_<target>_standalone -runs <N>` runs N random inputs of a fixed seed,
or the files given on its command line.

## Version

The version comes from the git tags (setuptools-scm): `V1.0` gives `1.0`, a commit after it `1.1.devN+g<commit>`. It is
written in `fmu_bus/_version.py` (not tracked) when the package is built or installed.

## Continuous integration

| Workflow | When | What |
|---|---|---|
| `ci.yml` | pull requests, pushes to `main` and `integration`, manual | runtime built and tested on `x86_64-windows`, `x86_64-linux`, `aarch64-darwin` (`build-native.yml`); native tests under the sanitizers; libFuzzer targets (one minute each); ruff, mypy, clang-tidy, coverage (artifact `coverage`); tests of the generator and of the GUI with the three runtimes, integration tests (checker of the toolbox and FMPy on every bus type, networks of the demo); sdist and wheel checked, uploaded as the `package` artifact |
| `make_doc.yml` | pushes to `main` and `integration`, pull requests on the documentation, manual | strict build of the documentation; publication to `gh-pages`: `main` at the root, `integration` in `integration/` |
| `release.yml` | tags `V*` or `v*` | check of the tag, `ci.yml`, publication to PyPI, GitHub Release |

## Documentation

```
pip install -e '.[docs]'
mkdocs serve
```

Published at <https://nl78.github.io/fmu-bus/> (stable, from `main`) and <https://nl78.github.io/fmu-bus/integration/>
(development, from `integration`).

## Release

1. Tag the commit of `main` with `V<version>`, the version being a PEP 440 version in its normalized form: `V1.0`,
   `V1.1a1`, `V1.1rc2`. A `.devN` tag is refused but `.dev0` (setuptools-scm could not version the commits after it).
   `python tools/check_release_tag.py V1.0` checks it before pushing.
2. Push the tag: `release.yml` checks it, runs the whole CI, publishes the package to PyPI, and creates the GitHub
   Release with the wheel and the sdist (a pre-release for the `a`, `b`, `rc` and `dev` tags).

Set up once:

- **GitHub Pages**: a `gh-pages` branch on GitHub, and Settings → Pages → Deploy from a branch → `gh-pages`, `/ (root)`.
- **PyPI**: a Trusted Publisher for the project `fmu-bus` (a "pending publisher" before the first release): owner `nl78`,
  repository `fmu-bus`, workflow `release.yml`, no environment.
