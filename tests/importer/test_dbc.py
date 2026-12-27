from pathlib import Path

import pytest

from fmu_bus.importer import DatabaseError, clusters, import_database

pytest.importorskip("canmatrix")

DATA = Path(__file__).resolve().parent / "data"


def test_dbc():
    data, warnings = import_database(DATA / "powertrain.dbc")
    assert data == {
        "name": "powertrain", "description": "CAN cluster powertrain of powertrain.dbc", "bus": "CAN",
        "parameters": {"CAN_BAUDRATE": 250000, "CAN_FD_BAUDRATE": 2000000},      # the value, or the default
        "nodes": ["Engine", "Gearbox", "Dashboard_2"],
    }
    assert warnings == []


def test_dbc_without_node(tmp_path):
    path = tmp_path / "empty.dbc"
    path.write_text('VERSION ""\n\nNS_ :\n\nBS_:\n\nBU_:\n')
    assert clusters(path)[0].nodes == ()
    with pytest.raises(DatabaseError, match="the cluster 'empty' has no node."):
        import_database(path)
