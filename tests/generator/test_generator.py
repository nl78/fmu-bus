import os
import zipfile
from datetime import datetime, timezone
from pathlib import Path
from xml.etree import ElementTree as ET

import pytest

from fmu_bus.cli import main
from fmu_bus.description import parse
from fmu_bus.generator import (LICENSES_PATH, MANIFEST_PATH, GeneratorError, generate, instantiation_token,
                               runtime_binaries, runtime_configuration)

DATE = datetime(2026, 12, 8, tzinfo=timezone.utc)
LS = "{http://fmi-standard.org/fmi-ls-manifest}"
ROOT = Path(__file__).resolve().parents[2]


@pytest.fixture
def binaries(tmp_path):
    """A fake runtime for two platforms, and a directory that is not a platform."""
    directory = tmp_path / "resources"
    for platform, name in (("aarch64-darwin", "fmu_bus.dylib"), ("x86_64-windows", "fmu_bus.dll")):
        (directory / platform).mkdir(parents=True)
        (directory / platform / name).write_bytes(b"library")
    (directory / "fmi").mkdir()
    return directory


def description(**changes):
    data = {"name": "Bus", "description": "Test bus", "bus": "IDEAL", "network": "LIN",
            "nodes": ["Node1", {"name": "Node2", "maxSize": 100}]}
    data.update(changes)
    return parse(data)


def test_runtime_binaries(binaries):
    assert sorted(runtime_binaries(binaries)) == ["aarch64-darwin", "x86_64-windows"]


def test_fmu_content(tmp_path, binaries):
    fmu = generate(description(), tmp_path / "Bus.fmu", binaries, DATE)
    with zipfile.ZipFile(fmu) as archive:
        assert sorted(archive.namelist()) == [
            "binaries/aarch64-darwin/Bus.dylib",
            "binaries/x86_64-windows/Bus.dll",
            f"{LICENSES_PATH}/COPYING",
            f"{LICENSES_PATH}/LICENSE.md",
            f"{LICENSES_PATH}/RUNTIME-EXCEPTION.md",
            f"{LICENSES_PATH}/fmi-ls-bus-LICENSE.txt",
            f"{LICENSES_PATH}/fmi3-LICENSE.txt",
            MANIFEST_PATH,
            "modelDescription.xml",
            "resources/fmu_bus.txt",
            "terminalsAndIcons/icon.png",
            "terminalsAndIcons/terminalsAndIcons.xml",
        ]
        assert archive.read("terminalsAndIcons/icon.png").startswith(b"\x89PNG")
        assert archive.read(f"{LICENSES_PATH}/COPYING") == (ROOT / "COPYING").read_bytes()
        md = ET.fromstring(archive.read("modelDescription.xml"))
        terminals = ET.fromstring(archive.read("terminalsAndIcons/terminalsAndIcons.xml"))
        manifest = ET.fromstring(archive.read(MANIFEST_PATH))
        config = archive.read("resources/fmu_bus.txt").decode()

    assert md.get("instantiationToken") == instantiation_token(description())
    assert md.get("generationDateAndTime") == "2026-12-08T00:00:00Z"
    cs = md.find("CoSimulation")
    assert cs.get("modelIdentifier") == "Bus"
    assert cs.get("hasEventMode") == "true"
    assert cs.get("canHandleVariableCommunicationStepSize") == "true"

    variables = {variable.get("name"): variable for variable in md.find("ModelVariables")}
    assert "ErrorInjection" not in variables                    # the IDEAL bus has no error input
    independent = [v for v in variables.values() if v.get("causality") == "independent"]
    assert [(v.tag, v.get("name"), v.get("valueReference"), v.get("start")) for v in independent] == \
        [("Float64", "time", "0", None)]
    assert variables["Node2.Rx_Data"].get("maxSize") == "100"
    assert variables["Node2.Rx_Data"].get("mimeType") == \
        'application/org.fmi-standard.fmi-ls-bus.lin; version="1.0.0-rc.1"'
    assert variables["Node1.Tx_Data"].get("clocks") == variables["Node1.Tx_Clock"].get("valueReference")
    assert variables["Node1.Rx_Data"].get("clocks") == variables["Node1.Rx_Clock"].get("valueReference")
    assert variables["Node1.Tx_Clock"].get("intervalVariability") == "countdown"
    assert variables["Node1.Rx_Clock"].get("intervalVariability") == "triggered"
    assert variables["Node1.Configuration.BusNotifications"].get("start") == "false"
    outputs = [output.get("valueReference") for output in md.find("ModelStructure")]
    assert outputs == sorted((v.get("valueReference") for v in variables.values() if v.get("causality") == "output"),
                             key=int)

    names = [terminal.get("name") for terminal in terminals.find("Terminals")]
    assert names == ["Node1", "Node2"]
    members = {member.get("memberName") for member in terminals.find("Terminals")[0].iter("TerminalMemberVariable")}
    assert members == {"Rx_Clock", "Rx_Data", "Tx_Clock", "Tx_Data", "BusNotifications"}

    assert manifest.get("isBusSimulationFMU") == "true"
    assert manifest.get(f"{LS}fmi-ls-version") == "1.3.0-rc.1"

    assert config.splitlines()[2] == md.get("instantiationToken")
    assert config.splitlines()[-1] == "15 16 17 18 19 100 100 Node2"


def test_licenses_are_copies():
    """The licenses of the package (embedded in the FMUs) are the ones of the repository."""
    licenses = ROOT / "fmu_bus" / "licenses"
    assert (licenses / "LICENSE.md").read_bytes() == (ROOT / "LICENSE.md").read_bytes()
    assert (licenses / "COPYING").read_bytes() == (ROOT / "COPYING").read_bytes()
    assert (licenses / "RUNTIME-EXCEPTION.md").read_bytes() == (ROOT / "RUNTIME-EXCEPTION.md").read_bytes()
    assert (licenses / "fmi-ls-bus-LICENSE.txt").read_bytes() == (ROOT / "include/ls-bus/LICENSE.txt").read_bytes()
    assert (licenses / "fmi3-LICENSE.txt").read_text() in (ROOT / "include/fmi3/fmi3Functions.h").read_text()


def test_runtime_configuration():
    lines = runtime_configuration(description(), "{token}").decode().splitlines()
    data = [line for line in lines if not line.startswith("#")]
    assert data == ["{token}", "IDEAL", "-1", "0", "0", "1", "NETWORK LIN", "0", "2", "10 11 12 13 14 2048 2048 Node1",
                    "15 16 17 18 19 100 100 Node2"]


def test_token_follows_the_content():
    assert instantiation_token(description()) == instantiation_token(description())
    assert instantiation_token(description()) != instantiation_token(description(network="CAN"))


def test_no_binaries(tmp_path):
    with pytest.raises(GeneratorError, match="no runtime library"):
        generate(description(), tmp_path / "Bus.fmu", tmp_path / "nothing")


def test_cli(tmp_path, capsys):
    (tmp_path / "bus.json").write_text('{"name": "Bus", "bus": "IDEAL", "network": "CAN", "nodes": ["A"]}')
    (tmp_path / "bad.json").write_text('{"name": "Bus", "bus": "IDEAL", "nodes": ["A"]}')

    assert main([str(tmp_path / "bad.json")]) == 1
    assert "the IDEAL bus needs the network" in capsys.readouterr().err

    output = tmp_path / "out.fmu"
    if not runtime_binaries():
        pytest.skip("the runtime is not installed in the package (cmake --install)")
    assert main([str(tmp_path / "bus.json"), "-o", str(output)]) == 0
    assert output.is_file()


def test_can_configuration():
    can = parse({"name": "Can", "bus": "CAN", "parameters": {"CAN_BAUDRATE": 250000}, "nodes": ["A"]})
    data = [line for line in runtime_configuration(can, "{t}").decode().splitlines() if not line.startswith("#")]
    assert data == ["{t}", "CAN", "1", "0", "1", "1", "CAN_BAUDRATE 250000", "0", "1", "10 11 12 13 14 2048 2048 A"]


def test_ethernet_segment_terminal(tmp_path, binaries):
    fmu = generate(parse({"name": "Eth", "bus": "ETHERNET", "nodes": ["A", "B", "C"]}), tmp_path / "Eth.fmu", binaries)
    with zipfile.ZipFile(fmu) as archive:
        terminals = ET.fromstring(archive.read("terminalsAndIcons/terminalsAndIcons.xml"))
    (segment,) = terminals.find("Terminals")
    assert segment.get("terminalKind") == "org.fmi-ls-bus.ethernet-segment-terminal"
    assert segment.get("matchingRule") == "none"
    assert [terminal.get("name") for terminal in segment.findall("Terminal")] == ["A", "B", "C"]


def test_flexray_delivery_on_boundary(tmp_path, binaries):
    flexray = parse({"name": "Fr", "bus": "FLEXRAY", "parameters": {"FLEXRAY_DELIVERY_ON_BOUNDARY": False},
                     "nodes": ["A", "B"]})
    fmu = generate(flexray, tmp_path / "Fr.fmu", binaries)
    with zipfile.ZipFile(fmu) as archive:
        md = ET.fromstring(archive.read("modelDescription.xml"))
        terminals = ET.fromstring(archive.read("terminalsAndIcons/terminalsAndIcons.xml"))
        config = archive.read("resources/fmu_bus.txt").decode()
    variables = {variable.get("name"): variable for variable in md.find("ModelVariables")}
    assert variables["B.Configuration.DeliveryOnBoundary"].get("valueReference") == "10001"
    assert variables["B.Configuration.DeliveryOnBoundary"].get("start") == "false"
    assert variables["B.Configuration.DeliveryOnBoundary"].get("variability") == "constant"
    assert "10001" in [output.get("valueReference") for output in md.find("ModelStructure")]
    members = {m.get("memberName") for m in terminals.find("Terminals")[1].iter("TerminalMemberVariable")}
    assert "DeliveryOnBoundary" in members
    assert "FLEXRAY_DELIVERY_ON_BOUNDARY 0" in config.splitlines()
    assert "10001 0" in config.splitlines()


def test_reproducible(tmp_path, binaries, monkeypatch):
    """With SOURCE_DATE_EPOCH, the same description gives the same bytes, dated by it."""
    monkeypatch.setenv("SOURCE_DATE_EPOCH", "1798761600")              # 2027-01-01T00:00:00Z
    first = generate(description(), tmp_path / "first.fmu", binaries)
    second = generate(description(), tmp_path / "second.fmu", binaries)
    assert first.read_bytes() == second.read_bytes()
    with zipfile.ZipFile(first) as fmu:
        root = ET.fromstring(fmu.read("modelDescription.xml"))
        assert root.get("generationDateAndTime") == "2027-01-01T00:00:00Z"
        assert {info.date_time for info in fmu.infolist()} == {(2027, 1, 1, 0, 0, 0)}
        assert fmu.getinfo("binaries/aarch64-darwin/Bus.dylib").external_attr >> 16 == 0o755
    monkeypatch.setenv("SOURCE_DATE_EPOCH", "soon")
    with pytest.raises(GeneratorError, match="SOURCE_DATE_EPOCH"):
        generate(description(), tmp_path / "third.fmu", binaries)


def test_atomic_write(tmp_path, binaries, monkeypatch):
    """A failure while writing leaves the previous FMU, and no temporary file."""
    output = tmp_path / "Bus.fmu"
    output.write_bytes(b"previous")
    from fmu_bus import generator

    def fail(*args):
        raise RuntimeError("disk full")

    monkeypatch.setattr(generator, "runtime_configuration", fail)
    with pytest.raises(RuntimeError, match="disk full"):
        generate(description(), output, binaries)
    assert output.read_bytes() == b"previous"
    assert sorted(path.name for path in tmp_path.iterdir()) == ["Bus.fmu", "resources"]


@pytest.mark.skipif(os.name == "nt", reason="no POSIX permissions on Windows: os.stat() gives 0o666 to a writable file")
def test_permissions_of_the_fmu(tmp_path, binaries):
    """The permissions of a file created by open() (the umask), not the 0600 of the temporary file of mkstemp()."""
    umask = os.umask(0o022)
    try:
        fmu = generate(description(), tmp_path / "Bus.fmu", binaries)
    finally:
        os.umask(umask)
    assert fmu.stat().st_mode & 0o777 == 0o644


def test_platforms(tmp_path, binaries):
    fmu = generate(description(), tmp_path / "Bus.fmu", binaries, platforms=["x86_64-windows"])
    with zipfile.ZipFile(fmu) as archive:
        assert [name for name in archive.namelist() if name.startswith("binaries/")] == \
            ["binaries/x86_64-windows/Bus.dll"]
    with pytest.raises(GeneratorError,
                       match=r"x86_64-linux in the package \(available: aarch64-darwin, x86_64-windows\)"):
        generate(description(), tmp_path / "Bus.fmu", binaries, platforms=["x86_64-linux"])
