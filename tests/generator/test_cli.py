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
