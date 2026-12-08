"""The generated FMUs with the FMU Manipulation Toolbox: its checker, and its container with Network FMUs.

Needs the extra `integration` (fmu-manipulation-toolbox, fmpy) and the runtime installed in the package
(cmake --install <build dir>). The Network FMUs come from the tests of the toolbox (tests/data/ls-bus).
"""
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

from fmu_bus.description import parse
from fmu_bus.generator import generate, runtime_binaries

toolbox = pytest.importorskip("fmu_manipulation_toolbox")
fmpy = pytest.importorskip("fmpy")

if not runtime_binaries():
    pytest.skip("the runtime is not installed in the package (cmake --install)", allow_module_level=True)

TOOLBOX_DATA = Path(os.environ.get("FMU_TOOLBOX_DIR", Path(toolbox.__file__).parents[1])) / "tests" / "data"


def ideal_can(directory: Path, name="bus") -> Path:
    description = parse({"name": "IdealCan", "bus": "IDEAL", "network": "CAN", "nodes": ["Node1", "Node2"]})
    return generate(description, directory / f"{name}.fmu")


def test_checker(tmp_path):
    fmu = ideal_can(tmp_path)
    fmutool = Path(sys.executable).parent / ("fmutool.exe" if os.name == "nt" else "fmutool")
    result = subprocess.run([str(fmutool), "-input", str(fmu), "-check"], capture_output=True, text=True)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output
    assert "This FMU seems to be compliant with FMI-3." in output
    assert "No semantic error against the FMI-3 standard." in output
    assert "No error against FMI-LS-BUS." in output


def test_container_ideal_can(tmp_path, monkeypatch):
    """Two CAN nodes linked through the ideal bus: every frame sent by one is received by the other."""
    nodes = TOOLBOX_DATA / "ls-bus"
    if not (nodes / "node1.fmu").is_file():
        pytest.skip(f"no Network FMU in {nodes}")
    for node in ("node1.fmu", "node2.fmu"):
        shutil.copy(nodes / node, tmp_path)
    ideal_can(tmp_path)
    (tmp_path / "bus+nodes.json").write_text(json.dumps({
        "name": "bus+nodes.fmu",
        "fmu": ["bus.fmu", "node1.fmu", "node2.fmu"],
        "link": [["node1.fmu", "CanChannel", "bus.fmu", "Node1"], ["node2.fmu", "CanChannel", "bus.fmu", "Node2"]],
        "sequential": True,
        "step_size": 0.1,
    }))
    monkeypatch.chdir(tmp_path)

    from fmu_manipulation_toolbox.assembly import Assembly
    Assembly("bus+nodes.json").make_fmu(fmi_version=3)

    messages = []
    fmpy.simulate_fmu("bus+nodes.fmu", step_size=0.1, stop_time=2, output_interval=0.1, debug_logging=True,
                      logger=lambda *args: messages.append(       # FMI 3: (environment, status, category, message)
                          (args[-3], args[-1].decode() if isinstance(args[-1], bytes) else args[-1])))
    log = "\n".join(message for _, message in messages)
    for sender, receiver in (("node1.fmu", "node2.fmu"), ("node2.fmu", "node1.fmu")):
        sent = log.count(f"{sender}: Transmitting CAN frame")
        assert sent > 0
        assert log.count(f"{receiver}: Received CAN frame") == sent
    assert "bus.fmu: " not in "\n".join(message for status, message in messages if status in (1, 3, 4))
