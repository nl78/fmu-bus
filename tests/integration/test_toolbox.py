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

from fmu_bus.description import load, parse
from fmu_bus.generator import generate, runtime_binaries

toolbox = pytest.importorskip("fmu_manipulation_toolbox")
fmpy = pytest.importorskip("fmpy")

if not runtime_binaries():
    pytest.skip("the runtime is not installed in the package (cmake --install)", allow_module_level=True)

TOOLBOX_DATA = Path(os.environ.get("FMU_TOOLBOX_DIR", Path(toolbox.__file__).parents[1])) / "tests" / "data"


def ideal_can(directory: Path, name="bus") -> Path:
    description = parse({"name": "IdealCan", "bus": "IDEAL", "network": "CAN", "nodes": ["Node1", "Node2"]})
    return generate(description, directory / f"{name}.fmu")


DEMO_BUSES = sorted((Path(__file__).resolve().parents[2] / "demo" / "buses").glob("*.json"))


@pytest.mark.parametrize("path", DEMO_BUSES, ids=[path.stem for path in DEMO_BUSES])
def test_checker(tmp_path, path):
    """The checker of the toolbox on one FMU per bus type, realistic and ideal."""
    fmu = generate(load(path), tmp_path / "bus.fmu")
    fmutool = Path(sys.executable).parent / ("fmutool.exe" if os.name == "nt" else "fmutool")
    result = subprocess.run([str(fmutool), "-input", str(fmu), "-check"], capture_output=True, text=True)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output
    assert "This FMU seems to be compliant with FMI-3." in output
    assert "No semantic error against the FMI-3 standard." in output
    assert "No error against FMI-LS-BUS." in output


def can_bus(directory: Path, name="bus") -> Path:
    description = parse({"name": "CanBus", "bus": "CAN", "nodes": ["Node1", "Node2"]})
    return generate(description, directory / f"{name}.fmu")


def simulate_with_can_nodes(directory: Path, monkeypatch, make_bus) -> list:
    """Container of the bus and of node1.fmu, node2.fmu of the toolbox, simulated for 2 s: the messages logged."""
    nodes = TOOLBOX_DATA / "ls-bus"
    if not (nodes / "node1.fmu").is_file():
        pytest.skip(f"no Network FMU in {nodes}")
    for node in ("node1.fmu", "node2.fmu"):
        shutil.copy(nodes / node, directory)
    make_bus(directory)
    (directory / "bus+nodes.json").write_text(json.dumps({
        "name": "bus+nodes.fmu",
        "fmu": ["bus.fmu", "node1.fmu", "node2.fmu"],
        "link": [["node1.fmu", "CanChannel", "bus.fmu", "Node1"], ["node2.fmu", "CanChannel", "bus.fmu", "Node2"]],
        "sequential": True,
        "step_size": 0.1,
    }))
    monkeypatch.chdir(directory)

    from fmu_manipulation_toolbox.assembly import Assembly
    Assembly("bus+nodes.json").make_fmu(fmi_version=3)

    messages = []
    fmpy.simulate_fmu("bus+nodes.fmu", step_size=0.1, stop_time=2, output_interval=0.1, debug_logging=True,
                      logger=lambda *args: messages.append(       # FMI 3: (environment, status, category, message)
                          (args[-3], args[-1].decode() if isinstance(args[-1], bytes) else args[-1])))
    return messages


def assert_frames_received(messages):
    log = "\n".join(message for _, message in messages)
    for sender, receiver in (("node1.fmu", "node2.fmu"), ("node2.fmu", "node1.fmu")):
        sent = log.count(f"{sender}: Transmitting CAN frame")
        assert sent > 0
        assert log.count(f"{receiver}: Received CAN frame") == sent


def test_container_can(tmp_path, monkeypatch):
    """The CAN bus between two nodes that transmit the same ID at the same time: the frames go one after the other,
    at the bit rate the nodes configure (100 kbit/s)."""
    messages = simulate_with_can_nodes(tmp_path, monkeypatch, can_bus)
    assert_frames_received(messages)
    warnings = [message for status, message in messages if status in (1, 3, 4) and message.startswith("bus.fmu: ")]
    assert warnings and all("transmit the same arbitration field (ID 0x1)" in message for message in warnings)
    log = "\n".join(message for _, message in messages)
    assert "bus.fmu: t=0.30083 s: delivery of 20 bytes to 'Node2' at 0.30083 s." in log
    assert "bus.fmu: t=0.30169 s: delivery of 20 bytes to 'Node1' at 0.30169 s." in log


@pytest.mark.parametrize("path", DEMO_BUSES, ids=[path.stem for path in DEMO_BUSES])
def test_fmpy_validates_the_fmu(tmp_path, path):
    """FMPy validates the whole FMU: modelDescription.xml against the schema of FMI 3.0, and its rules."""
    from fmpy.validation import validate_fmu

    fmu = generate(load(path), tmp_path / "bus.fmu")
    assert validate_fmu(str(fmu)) == []


@pytest.mark.parametrize("bus", ["CAN", "LIN", "ETHERNET", "FLEXRAY"])
def test_fmpy_reads_the_fmu(tmp_path, bus):
    """FMPy reads and validates the modelDescription.xml (exactly one independent variable, FMI 3.0 §2.4.7.4...)."""
    description = parse({"name": "Bus", "bus": bus, "nodes": ["Node1", "Node2", "Node3"]})
    fmu = generate(description, tmp_path / "Bus.fmu")
    model = fmpy.read_model_description(str(fmu), validate=True)
    assert model.fmiVersion == "3.0"
    assert [variable.name for variable in model.modelVariables if variable.causality == "independent"] == ["time"]


def test_container_ideal_can(tmp_path, monkeypatch):
    """Two CAN nodes linked through the ideal bus: every frame sent by one is received by the other."""
    messages = simulate_with_can_nodes(tmp_path, monkeypatch, ideal_can)
    assert_frames_received(messages)
    assert "bus.fmu: " not in "\n".join(message for status, message in messages if status in (1, 3, 4))
