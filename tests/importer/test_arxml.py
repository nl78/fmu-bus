from pathlib import Path

import pytest

from fmu_bus.importer import DatabaseError, clusters, import_database

pytest.importorskip("autosar_data")

DATA = Path(__file__).resolve().parent / "data"
ARXML = DATA / "network.arxml"          # written by data/make_arxml.py


def test_arxml_clusters():
    assert [(cluster.name, cluster.bus, cluster.nodes) for cluster in clusters(ARXML)] == [
        ("Powertrain", "CAN", ("Engine", "Gearbox")),
        ("Body", "LIN", ("Door", "Seat")),
        ("Chassis", "FLEXRAY", ("Brake", "Steering")),
        ("Backbone", "ETHERNET", ("Gateway", "HeadUnit")),
    ]
    with pytest.raises(DatabaseError, match="several clusters"):
        import_database(ARXML)


@pytest.mark.parametrize("cluster, parameters", [
    ("Powertrain", {"CAN_BAUDRATE": 250000, "CAN_FD_BAUDRATE": 1000000}),
    ("Body", {"LIN_BAUDRATE": 9600}),
    ("Chassis", {"FLEXRAY_BAUDRATE": 5000000, "FLEXRAY_TSS": 9}),
])
def test_arxml_parameters(cluster, parameters):
    data, warnings = import_database(ARXML, cluster)
    assert data["name"] == cluster and data["parameters"] == parameters
    assert warnings == []


def test_arxml_ethernet():
    data, warnings = import_database(ARXML, "Backbone")
    assert data["bus"] == "ETHERNET" and "parameters" not in data
    assert warnings == ["the Ethernet cluster has a bit rate of 1000000000 bit/s: set ETHERNET_PHY to its PHY "
                        "(default 100BASE-T1)."]


def test_arxml_missing_connector(tmp_path):
    """A connector referenced by a channel but missing from the file: its ECU is left out, with a warning."""
    path = tmp_path / "partial.arxml"
    path.write_text(ARXML.read_text().replace(">/Network/Gearbox/GearboxCanConnector<", ">/Network/Other/Connector<"))
    data, warnings = import_database(path, "Powertrain")
    assert data["nodes"] == ["Engine"]
    assert warnings == ["the connector '/Network/Other/Connector' of the channel PowertrainChannel is not in the file: "
                        "its ECU is left out."]


def test_arxml_malformed(tmp_path):
    path = tmp_path / "broken.arxml"
    path.write_text("<AUTOSAR>")
    with pytest.raises(DatabaseError, match="cannot be read as an ARXML"):
        clusters(path)
