"""The check of the runtimes held by the wheel (`tools/check_wheel.py`)."""
import importlib.util
import sys
import zipfile
from pathlib import Path

_spec = importlib.util.spec_from_file_location(
    "check_wheel", Path(__file__).resolve().parents[2] / "tools" / "check_wheel.py")
check_wheel = importlib.util.module_from_spec(_spec)
sys.modules["check_wheel"] = check_wheel
_spec.loader.exec_module(check_wheel)


def test_missing_runtimes(tmp_path):
    wheel = tmp_path / "fmu_bus-1.0-py3-none-any.whl"
    with zipfile.ZipFile(wheel, "w") as archive:
        archive.writestr("fmu_bus/resources/x86_64-linux/fmu_bus.so", b"")
        archive.writestr("fmu_bus/resources/aarch64-darwin/fmu_bus.dylib", b"")
        for name in check_wheel.LICENSES:
            archive.writestr(f"fmu_bus/licenses/{name}", b"")
    assert check_wheel.missing_runtimes(str(wheel), ["x86_64-linux", "aarch64-darwin", "x86_64-windows"]) == \
        ["x86_64-windows"]
    assert check_wheel.main([str(wheel), "x86_64-linux"]) == 0
    assert check_wheel.main([str(wheel), "x86_64-windows"]) == 1


def test_missing_licenses(tmp_path):
    wheel = tmp_path / "fmu_bus-1.0-py3-none-any.whl"
    with zipfile.ZipFile(wheel, "w") as archive:
        archive.writestr("fmu_bus/resources/x86_64-linux/fmu_bus.so", b"")
        archive.writestr("fmu_bus/licenses/LICENSE.md", b"")
    assert "RUNTIME-EXCEPTION.md" in check_wheel.missing_licenses(str(wheel))
    assert check_wheel.main([str(wheel), "x86_64-linux"]) == 1
