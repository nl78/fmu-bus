# Contributing to fmu-bus

## Set up

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build && cmake --install build
python3 -m venv .venv
.venv/bin/pip install -e '.[test,test-gui,integration,import,lint,docs]'
```

## Before a pull request

```
ctest --test-dir build                                  # native tests and fuzz targets
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DFMU_BUS_SANITIZE=ON && cmake --build build-asan
ctest --test-dir build-asan                             # under the sanitizers
pytest                                                  # generator, import, GUI, integration
ruff check fmu_bus tests tools demo examples && mypy
mkdocs build --strict
```

The quality tools, the coverage and the fuzzing are described in `docs/development.md`.

## Conventions

- English for the code, the comments, the documentation and the commit messages.
- C11, no warning with `-Wall -Wextra -Wpedantic` nor with `/W4`; lines of 120 characters; the style of the
  surrounding code. Python: `ruff` and `mypy` clean.
- Each change comes with its tests and its documentation (user documentation in `docs/`, `CHANGELOG.md`).
- A change of behavior of a bus follows FMI 3.0 and FMI-LS-BUS: the section of the specification is cited in the
  code or the documentation.
- Larger changes are planned first, in `docs/local/` (one file per plan, its decisions validated before the work,
  one commit per step); a plan fully implemented moves to `docs/local/done/`.
- Commit messages: a first line that says what changes (no period), a blank line, then the details.

## Branches

- `main`: the stable version, documentation at <https://nl78.github.io/fmu-bus/>.
- `integration`: the next version, documentation in `integration/`.
- Feature branches from `main`, merged into `integration`, then into `main`.

## License

By contributing, you agree that your contributions are licensed under the GPL version 3 (`LICENSE.md`), with the
additional permission of `RUNTIME-EXCEPTION.md` for the runtime (`runtime/`).
