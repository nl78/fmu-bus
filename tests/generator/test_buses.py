import re
from pathlib import Path

import pytest

from fmu_bus.buses import BUS_TYPES, LS_BUS_VERSION, MIME_TYPES

ROOT = Path(__file__).resolve().parents[2]
DESCRIPTION_MD = ROOT / "docs" / "description.md"

# MIME types of the specification of FMI-LS-BUS (§5.3.4 "MIME Types"), by version of the specification.
SPECIFICATION_MIME_TYPES = {
    "1.3.0-rc.1": {
        "CAN": 'application/org.fmi-standard.fmi-ls-bus.can; version="1.0.0"',
        "LIN": 'application/org.fmi-standard.fmi-ls-bus.lin; version="1.0.0-rc.1"',
        "FLEXRAY": 'application/org.fmi-standard.fmi-ls-bus.flexray; version="1.0.0-rc.1"',
        "ETHERNET": 'application/org.fmi-standard.fmi-ls-bus.ethernet; version="1.0.0-rc.1"',
    },
}


def test_version_of_the_headers():
    """The version written in the FMUs is the one of the headers compiled into the runtime."""
    tag = re.search(r"tag v(\S+)", (ROOT / "include" / "ls-bus" / "VERSION").read_text("utf-8")).group(1)
    assert LS_BUS_VERSION == tag


def test_mime_types_of_the_specification():
    assert MIME_TYPES == SPECIFICATION_MIME_TYPES[LS_BUS_VERSION]


def documented_defaults() -> dict:
    """The defaults of the table 'Parameters' of docs/description.md, by parameter."""
    defaults = {}
    for line in DESCRIPTION_MD.read_text("utf-8").splitlines():
        cells = [cell.strip() for cell in line.strip("|").split("|")]
        if len(cells) == 5 and re.fullmatch(r"`[A-Z_]+`", cells[1]):
            defaults[cells[1].strip("`")] = cells[3].strip("`")
    return defaults


@pytest.mark.parametrize("bus, name", [(bus.name, name) for bus in BUS_TYPES.values() for name in bus.parameters])
def test_default_of_the_documentation(bus, name):
    spec = BUS_TYPES[bus].parameters[name]
    assert isinstance(spec.default, spec.type)
    text = documented_defaults()[name]
    if spec.type is bool:
        assert text == str(spec.default).lower()
    else:
        assert spec.type(text) == spec.default
