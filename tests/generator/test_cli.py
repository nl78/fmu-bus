import functools
import json
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

import pytest

from fmu_bus import __version__
from fmu_bus.cli import main


def test_version(capsys):
    with pytest.raises(SystemExit) as error:
        main(["--version"])
    assert error.value.code == 0
    assert capsys.readouterr().out.strip() == f"fmu-bus {__version__}"


@pytest.fixture
def runtime(monkeypatch, tmp_path):
    """A fake runtime for the generator, and the current directory in tmp_path."""
    directory = tmp_path / "resources" / "aarch64-darwin"
    directory.mkdir(parents=True)
    (directory / "fmu_bus.dylib").write_bytes(b"library")
    from fmu_bus import cli, generator
    monkeypatch.setattr(cli, "generate", functools.partial(generator.generate,
                                                           binaries_directory=tmp_path / "resources"))
    monkeypatch.setattr(cli, "runtime_binaries", lambda: generator.runtime_binaries(tmp_path / "resources"))
    work = tmp_path / "work"
    work.mkdir()
    monkeypatch.chdir(work)
    return work


def model_identifier(fmu: Path) -> str:
    with zipfile.ZipFile(fmu) as archive:
        return ET.fromstring(archive.read("modelDescription.xml")).find("CoSimulation").get("modelIdentifier")


@pytest.mark.parametrize("data, argv, fmu, name", [
    ({"name": "CanBus"}, [], "CanBus.fmu", "CanBus"),               # the name of the description
    ({"name": "CanBus"}, ["-o", "out.fmu"], "out.fmu", "CanBus"),
    ({}, [], "my-bus.fmu", "my_bus"),                               # no name: the file names the FMU
    ({}, ["-o", "2-can.fmu"], "2-can.fmu", "_2_can"),
    ({"name": "CanBus", "parameters": {"CAN_BAUDRATE": 250000}}, [], "CanBus.fmu", "CanBus"),
    ({"parameters": {"CAN_BAUDRATE": 250000}}, [], "my-bus.fmu", "my_bus"),
])
def test_name_of_the_fmu(runtime, capsys, data, argv, fmu, name):
    path = runtime / "my-bus.json"
    path.write_text(json.dumps({"bus": "CAN", "nodes": ["A"], **data}))
    assert main([str(path), *argv]) == 0
    assert model_identifier(runtime / fmu) == name
    assert capsys.readouterr().out.strip() == f"fmu-bus: '{fmu}' written: CAN bus, 1 Bus Terminals."


def test_check(runtime, capsys):
    path = runtime / "bus.json"
    path.write_text(json.dumps({"name": "CanBus", "bus": "CAN", "nodes": ["A", "B"]}))
    assert main([str(path), "--check"]) == 0
    assert capsys.readouterr().out.strip() == \
        "fmu-bus: '" + str(path) + "' is valid: CAN bus, 2 Bus Terminals, FMU 'CanBus.fmu' for aarch64-darwin."
    assert not (runtime / "CanBus.fmu").exists()
    assert main([str(path), "--check", "--platform", "x86_64-linux"]) == 1
    assert "no runtime for the platform(s) x86_64-linux" in capsys.readouterr().err
    path.write_text(json.dumps({"bus": "CAN", "nodes": []}))
    assert main([str(path), "--check"]) == 1


def test_dump_config(runtime, capsys):
    path = runtime / "bus.json"
    path.write_text(json.dumps({"name": "CanBus", "bus": "CAN", "nodes": ["A"], "parameters": {"STRICT": False}}))
    assert main([str(path), "--dump-config"]) == 0
    output = capsys.readouterr().out
    assert output.startswith("# Version 1\n")
    assert "\nSTRICT 0\n" in output and output.rstrip().endswith(" A")
    assert not (runtime / "CanBus.fmu").exists()


def test_platform(runtime, capsys):
    path = runtime / "bus.json"
    path.write_text(json.dumps({"name": "CanBus", "bus": "CAN", "nodes": ["A"]}))
    assert main([str(path), "--platform", "aarch64-darwin"]) == 0
    assert main([str(path), "--platform", "x86_64-windows"]) == 1
    assert "no runtime for the platform(s) x86_64-windows" in capsys.readouterr().err
