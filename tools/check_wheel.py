"""
Check that a wheel holds the runtime of every platform, and the licenses that the generated FMUs embed (among them
the exception of the runtime): run by `.github/workflows/ci.yml` on the built package.

    python tools/check_wheel.py dist/fmu_bus-1.0-py3-none-any.whl x86_64-windows x86_64-linux aarch64-darwin

Not shipped.
"""

import sys
import zipfile

LIBRARIES = {"windows": "fmu_bus.dll", "linux": "fmu_bus.so", "darwin": "fmu_bus.dylib"}
LICENSES = ["LICENSE.md", "COPYING", "RUNTIME-EXCEPTION.md", "fmi-ls-bus-LICENSE.txt", "fmi3-LICENSE.txt"]


def missing_runtimes(wheel: str, platforms: list) -> list:
    with zipfile.ZipFile(wheel) as archive:
        names = set(archive.namelist())
    return [platform for platform in platforms
            if f"fmu_bus/resources/{platform}/{LIBRARIES[platform.rsplit('-', 1)[-1]]}" not in names]


def missing_licenses(wheel: str) -> list:
    with zipfile.ZipFile(wheel) as archive:
        names = set(archive.namelist())
    return [name for name in LICENSES if f"fmu_bus/licenses/{name}" not in names]


def main(argv=None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) < 2:
        print("usage: check_wheel.py <wheel> <platform>...")
        return 2
    missing = missing_runtimes(argv[0], argv[1:])
    if missing:
        print(f"::error::The wheel '{argv[0]}' lacks the runtime of: {', '.join(missing)}.")
        return 1
    missing = missing_licenses(argv[0])
    if missing:
        print(f"::error::The wheel '{argv[0]}' lacks the licenses of the FMUs: {', '.join(missing)}.")
        return 1
    print(f"The wheel '{argv[0]}' holds the runtime of: {', '.join(argv[1:])}.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
