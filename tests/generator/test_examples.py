"""The descriptions of examples/descriptions are valid."""
from pathlib import Path

import pytest

from fmu_bus.description import load

EXAMPLES = sorted((Path(__file__).resolve().parents[2] / "examples" / "descriptions").glob("*.json"))


def test_there_are_examples():
    assert len(EXAMPLES) >= 7


@pytest.mark.parametrize("path", EXAMPLES, ids=[path.stem for path in EXAMPLES])
def test_example(path):
    description = load(path)
    assert description.name and description.nodes
