import json
from pathlib import Path

import pytest

from fmu_bus.importer import Cluster, DatabaseError, clusters, description, select
from fmu_bus.importer.cli import main

DATA = Path(__file__).resolve().parent / "data"


def test_select():
    can = Cluster("Can1", "CAN", ("A",))
    lin = Cluster("Lin1", "LIN", ("B",))
    assert select([can], None) is can
    assert select([can, lin], "Lin1") is lin
    with pytest.raises(DatabaseError, match=r"several clusters: choose one with --cluster \(Can1, Lin1\)"):
        select([can, lin], None)
    with pytest.raises(DatabaseError, match=r"no cluster 'Other' in the database \(clusters: Can1, Lin1\)"):
        select([can, lin], "Other")
    with pytest.raises(DatabaseError, match="no cluster of a bus type of fmu-bus"):
        select([], None)


def test_description_renames_and_checks():
    data = description(Cluster("Body CAN", "CAN", ("Door-1", "Seat"), {"CAN_BAUDRATE": 125000}), "body.dbc")
    assert data["name"] == "Body_CAN" and data["nodes"] == ["Door_1", "Seat"]
    with pytest.raises(DatabaseError, match=r"duplicate names A_B\.\n\(nodes renamed as identifiers: 'A-B' as A_B"):
        description(Cluster("Bus", "CAN", ("A-B", "A_B")), "bus.dbc")


def test_unknown_format(tmp_path):
    path = tmp_path / "network.txt"
    path.write_text("")
    with pytest.raises(DatabaseError, match="unknown format of database"):
        clusters(path)
    with pytest.raises(DatabaseError, match="no such file"):
        clusters(tmp_path / "missing.dbc")


def test_cli(tmp_path, monkeypatch, capsys):
    pytest.importorskip("canmatrix")
    monkeypatch.chdir(tmp_path)
    assert main([str(DATA / "powertrain.dbc")]) == 0
    assert capsys.readouterr().out.strip() == \
        "fmu-bus-import: 'powertrain.json' written: CAN cluster powertrain, 3 nodes."
    assert json.loads((tmp_path / "powertrain.json").read_text())["bus"] == "CAN"
    assert main([str(DATA / "powertrain.dbc"), "--list"]) == 0
    assert capsys.readouterr().out == "powertrain\tCAN\t3 nodes: Engine, Gearbox, Dashboard_2\n"
    assert main([str(DATA / "powertrain.dbc"), "-o", "-"]) == 0
    assert json.loads(capsys.readouterr().out)["nodes"] == ["Engine", "Gearbox", "Dashboard_2"]
    assert main([str(tmp_path / "missing.dbc")]) == 1
    assert "no such file" in capsys.readouterr().err
