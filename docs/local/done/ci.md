# Plan: continuous integration, documentation and release of `fmu-bus`

**Created**: 12 December 2026 — **Status**: done (steps 1-5) — **Repository**: `github.com/nl78/fmu-bus`

## Context

`fmu-bus` has no CI: the runtime is built and tested on macOS only, its binaries are not versioned
(`fmu_bus/resources/*/` is ignored), and the version is fixed in `pyproject.toml` (0.1.0). The generator embeds every
platform found in `fmu_bus/resources/`: one Python wheel holding the binaries of every platform generates FMUs for all
of them, as the wheel of the FMU Manipulation Toolbox does.

The workflows follow the ones of the toolbox (`.github/workflows/build-native.yml`, `ci.yml`, `make_doc.yml`,
`release.yml`, `tools/check_release_tag.py`).

## Decisions (validated with the user, 2026-12-12)

| # | Subject | Decision |
|---|---|---|
| D1 | Platforms | `x86_64-windows` (windows-latest), `x86_64-linux` (ubuntu-22.04), `aarch64-darwin` (macos-latest). |
| D2 | Version | setuptools-scm from the git tags (`V1.0` → `1.0`), the tag checked before publication (`tools/check_release_tag.py` of the toolbox). |
| D3 | Documentation | `gh-pages`: stable from `main` at the root, development from `integration` in `integration/`, as the toolbox; strict build on the pull requests. |
| D4 | Integration tests in CI | The checker of the toolbox only (from PyPI); the container test is skipped, without the Network FMUs of the toolbox. |
| D5 | Release | Tags `V*`/`v*`: check of the tag, the whole CI, publication to PyPI by Trusted Publishing (OIDC), GitHub Release with the wheel and the sdist. |

## Steps

Each step ends with a prepared commit message. Nothing is pushed: the user pushes.

### Step 1 — Version from the git tags

**Done.** Without any tag, the version is `0.1.devN+g<commit>`; `fmu-bus --version` and the `generationTool` of the
FMUs show it.

- `pyproject.toml`: `setuptools-scm` in the build requirements, `dynamic = ["version"]`, `version_file =
  "fmu_bus/_version.py"` (ignored by git); `fmu_bus/__init__.py` reads it, with a fallback when the package is not
  installed.
- `tools/check_release_tag.py` from the toolbox (PEP 440, normalized form, no `.devN` but `.dev0`, setuptools-scm gives
  the version to the tagged commit), with its tests in `tests/tools/`.

### Step 2 — CI: native builds and tests on the three platforms, package

**Done**, checked locally only (the workflows run once the user pushes). Found on the way: the checks of LS-BUS of the
toolbox arrived in 2.1a1, whereas pip takes 2.0 by default: the extra `integration` asks for
`fmu-manipulation-toolbox>=2.1a1`. `install()` needs a destination for the import library of the DLL on Windows: it goes
to the build directory. `tools/check_wheel.py` checks the runtimes held by the wheel. The runtime was never compiled with
MSVC or gcc before this CI.

- `.github/workflows/build-native.yml` (reusable): configure, build, CTest, `cmake --install` into
  `fmu_bus/resources/<platform>/`, tests of the generator with the binary of the platform, artifact of the binary.
- `.github/workflows/ci.yml` (pull requests, `main`, `integration`, manual, `workflow_call`): matrix of D1; a job with
  AddressSanitizer and UndefinedBehaviorSanitizer on Linux; a job on Linux (Python 3.10 and 3.14) that gathers the three
  binaries, runs the tests of the generator and the integration test of the checker (D4), builds the sdist and the
  wheel, checks them (`twine check`, the three binaries in the wheel) and uploads the `package` artifact.

### Step 3 — Documentation

**Done.** Site `https://nl78.github.io/fmu-bus/` (integration in `integration/`); both channels build with `--strict`.
Both deployments wait for the strict build. The deployments fetch the `gh-pages` branch: it must exist on GitHub.

- `mkdocs.yml`: `site_url`, `repo_url`, `edit_uri` from the `DOC_*` variables, as the toolbox.
- `.github/workflows/make_doc.yml`: strict build on the pull requests, deployment of `main` and `integration` to
  `gh-pages` (D3).
- Branch `integration` created locally from `main` (to be pushed by the user).

### Step 4 — Release

**Done.** Unlike the toolbox, the `ci` job needs no `contents: write` (no coverage badge).

- `.github/workflows/release.yml`: check of the tag, CI through `workflow_call`, publication to PyPI (Trusted Publishing,
  `pypa/gh-action-pypi-publish`), GitHub Release (`gh release create`, pre-release for `a`, `b`, `rc`, `dev` tags).
- Actions to be done by the user on GitHub and PyPI (listed in the documentation): Pages from the `gh-pages` branch,
  the `gh-pages` branch created, the Trusted Publisher of PyPI for `nl78/fmu-bus`, workflow `release.yml`.

### Step 5 — User documentation

**Done.** `docs/development.md` (version, CI, documentation, release procedure and the settings to make once on GitHub
and PyPI), `docs/index.md` and `docs/getting-started.md` (installation from PyPI, platforms), README (badges,
installation). The branches `integration` and `gh-pages` (empty, with `.nojekyll`) are created locally, to be pushed by
the user.

- `docs/development.md`: CI, documentation channels, release procedure (tag format, Trusted Publisher); README:
  installation from PyPI, badges; the platforms of the home page.
- Move this plan to `docs/local/done`.
