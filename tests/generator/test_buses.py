import re
from pathlib import Path

import pytest

from fmu_bus.buses import BUS_TYPES

DESCRIPTION_MD = Path(__file__).resolve().parents[2] / "docs" / "description.md"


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
