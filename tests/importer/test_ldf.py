from pathlib import Path

import pytest

from fmu_bus.importer import DatabaseError, import_database

pytest.importorskip("ldfparser")

DATA = Path(__file__).resolve().parent / "data"


def test_ldf():
    data, warnings = import_database(DATA / "body.ldf")
    assert data == {
        "name": "BodyLin", "description": "LIN cluster BodyLin of body.ldf", "bus": "LIN",
        "parameters": {"LIN_BAUDRATE": 9600},
        "nodes": ["Door", "Seat", "Mirror"],                # the commander, then the responders
    }
    assert warnings == []


def test_ldf_malformed(tmp_path):
    path = tmp_path / "broken.ldf"
    path.write_text("LIN_description_file;\nNodes {\n")
    with pytest.raises(DatabaseError, match="cannot be read as a LDF"):
        import_database(path)
