"""examples/fmpy_master.py: a master algorithm written with FMPy drives a CAN Bus Simulation FMU through FMI 3.0
(Event Mode, countdown Tx clocks), as an importer does. Needs FMPy and the runtime installed in the package."""
import sys
from pathlib import Path

import pytest

from fmu_bus.description import parse
from fmu_bus.generator import generate, runtime_binaries

pytest.importorskip("fmpy")

if not runtime_binaries():
    pytest.skip("the runtime is not installed in the package (cmake --install)", allow_module_level=True)

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "examples"))
import fmpy_master  # noqa: E402 - examples/fmpy_master.py


def test_fmpy_master(tmp_path):
    fmu = generate(parse({"name": "CanBus", "bus": "CAN", "nodes": ["Engine", "Dashboard"]}), tmp_path / "can.fmu")
    master = fmpy_master.Master(fmu)
    log = master.run(0.1)
    assert [status for status, _ in master.messages] == []              # no warning, no error

    received = [(node, frame_id) for _, node, operation, frame_id in log if operation == "CAN Transmit"]
    assert received.count(("Dashboard", 0x100)) == 9                     # 10, 20... 90 ms
    assert received.count(("Engine", 0x200)) == 3                        # 25, 50, 75 ms
    assert all(operation in ("CAN Transmit", "Confirm") for _, _, operation, _ in log)

    # At 50 ms, both transmit: 0x100 wins the arbitration, 0x200 follows after the intermission.
    confirms = {frame_id: time for time, _, operation, frame_id in log
                if operation == "Confirm" and 0.05 < time < 0.051}
    assert confirms[0x100] < confirms[0x200]
