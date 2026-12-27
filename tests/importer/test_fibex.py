from pathlib import Path

import pytest

from fmu_bus.importer import DatabaseError, clusters, import_database

DATA = Path(__file__).resolve().parent / "data"


def test_fibex_clusters():
    found = clusters(DATA / "vehicle_fibex.xml")
    assert [(cluster.name, cluster.bus, cluster.nodes) for cluster in found] == [
        ("Chassis", "FLEXRAY", ("Brake", "Steering")),
        ("Comfort", "CAN", ("Door", "Seat")),                      # Seat on both channels, once
    ]
    with pytest.raises(DatabaseError, match=r"several clusters: choose one with --cluster \(Chassis, Comfort\)"):
        import_database(DATA / "vehicle_fibex.xml")


def test_fibex_flexray():
    data, warnings = import_database(DATA / "vehicle_fibex.xml", "Chassis")
    assert data == {
        "name": "Chassis", "description": "FLEXRAY cluster Chassis of vehicle_fibex.xml", "bus": "FLEXRAY",
        "parameters": {"FLEXRAY_BAUDRATE": 5000000, "FLEXRAY_TSS": 9},
        "nodes": ["Brake", "Steering"],
    }
    assert warnings == []
    assert import_database(DATA / "vehicle_fibex.xml", "Comfort")[0]["parameters"] == {"CAN_BAUDRATE": 125000}


FIBEX_ETHERNET = """<fx:FIBEX xmlns:fx="http://www.asam.net/xml/fbx" xmlns:ho="http://www.asam.net/xml">
  <fx:ELEMENTS>
    <fx:CLUSTERS>
      <fx:CLUSTER ID="c"><ho:SHORT-NAME>Backbone</ho:SHORT-NAME><fx:SPEED>1000000000</fx:SPEED>
        <fx:PROTOCOL>Ethernet</fx:PROTOCOL><fx:CHANNEL-REFS><fx:CHANNEL-REF ID-REF="ch"/></fx:CHANNEL-REFS>
      </fx:CLUSTER>
      <fx:CLUSTER ID="m"><ho:SHORT-NAME>Media</ho:SHORT-NAME><fx:PROTOCOL>MOST</fx:PROTOCOL></fx:CLUSTER>
    </fx:CLUSTERS>
    <fx:ECUS>
      <fx:ECU ID="g"><ho:SHORT-NAME>Gateway</ho:SHORT-NAME>
        <fx:CONNECTORS><fx:CONNECTOR ID="x"><fx:CHANNEL-REF ID-REF="ch"/></fx:CONNECTOR></fx:CONNECTORS></fx:ECU>
    </fx:ECUS>
  </fx:ELEMENTS>
</fx:FIBEX>
"""


def test_fibex_ethernet(tmp_path):
    """The bit rate of an Ethernet cluster does not give its PHY: a warning. A MOST cluster is not imported."""
    path = tmp_path / "backbone.xml"
    path.write_text(FIBEX_ETHERNET)
    data, warnings = import_database(path)
    assert data["bus"] == "ETHERNET" and data["nodes"] == ["Gateway"] and "parameters" not in data
    assert warnings == ["the Ethernet cluster has a bit rate of 1000000000 bit/s: set ETHERNET_PHY to its PHY "
                        "(default 100BASE-T1)."]


@pytest.mark.parametrize("content, message", [
    ("<fx:FIBEX", "cannot be read as a FIBEX"),
    ('<OTHER FIBEX="1"/>', "is not a FIBEX"),
    (FIBEX_ETHERNET.replace("1000000000", "fast"), "the SPEED of the cluster Backbone 'fast' is not a bit rate."),
])
def test_fibex_malformed(tmp_path, content, message):
    path = tmp_path / "broken.xml"
    path.write_text(content)
    with pytest.raises(DatabaseError, match=message):
        clusters(path)
