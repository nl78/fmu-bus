import json

import pytest

from fmu_bus.buses import MIME_TYPES
from fmu_bus.description import DEFAULT_MAX_SIZE, DescriptionError, identifier, load, parse


def ideal(**changes):
    data = {"name": "Bus", "bus": "IDEAL", "network": "CAN", "nodes": ["Node1", "Node2"]}
    data.update(changes)
    return data


def test_defaults():
    description = parse(ideal(nodes=["Node1", {"name": "Node2", "maxSize": 4096}]))
    assert description.mime_type == MIME_TYPES["CAN"]
    assert description.bus_notifications is False
    assert [(node.name, node.max_size) for node in description.nodes] == [("Node1", DEFAULT_MAX_SIZE),
                                                                         ("Node2", 4096)]


def test_default_name():
    data = ideal()
    del data["name"]
    assert parse(data, "FromFile").name == "FromFile"
    assert parse(ideal(), "FromFile").name == "Bus"                 # the name of the description wins
    with pytest.raises(DescriptionError, match="name: no name, and no FMU file to take it from."):
        parse(data)
    with pytest.raises(DescriptionError, match="name: '2bus' is not a C identifier."):
        parse(data, "2bus")


def test_name_with_parameters():
    # The parameters do not change the name of the FMU, given or taken from the file.
    data = {"name": "Powertrain", "bus": "CAN", "nodes": ["A"], "parameters": {"CAN_BAUDRATE": 250000}}
    assert parse(data).name == "Powertrain"
    del data["name"]
    assert parse(data, "FromFile").name == "FromFile"


@pytest.mark.parametrize("text, name", [("CanBus", "CanBus"), ("my-bus", "my_bus"), ("2-can", "_2_can"),
                                        ("bus.v2", "bus_v2"), ("", "_")])
def test_identifier(text, name):
    assert identifier(text) == name


def test_max_size_of_the_bus():
    description = parse(ideal(maxSize=64))
    assert {node.max_size for node in description.nodes} == {64}


@pytest.mark.parametrize("changes, message", [
    ({"name": "1Bus"}, "name: '1Bus' does not match"),
    ({"bus": "TOKEN_RING"}, "bus: 'TOKEN_RING' is not one of"),
    ({"nodes": []}, "nodes: [] should be non-empty"),
    ({"nodes": ["Node 1"]}, "nodes/0: 'Node 1' is not valid"),
    ({"maxSize": 0}, "maxSize: 0 is less than the minimum of 1"),
    ({"extra": 1}, "Additional properties are not allowed ('extra' was unexpected)"),
    ({"nodes": ["A", "B", "A"]}, "nodes: duplicate names A."),
    ({"network": None}, "network: None is not one of"),
    ({"busNotifications": True}, "busNotifications: the IDEAL bus sends no bus notification."),
    ({"parameters": {"CAN_BAUDRATE": 500000}}, "parameters/CAN_BAUDRATE: unknown parameter of the IDEAL bus"),
])
def test_invalid(changes, message):
    with pytest.raises(DescriptionError) as error:
        parse(ideal(**changes))
    assert message in str(error.value)


def test_ideal_needs_a_network():
    data = ideal()
    del data["network"]
    with pytest.raises(DescriptionError, match="the IDEAL bus needs the network"):
        parse(data)


def test_load_errors(tmp_path):
    with pytest.raises(DescriptionError, match="cannot read"):
        load(tmp_path / "missing.json")
    (tmp_path / "bad.json").write_text("{")
    with pytest.raises(DescriptionError, match="is not valid JSON"):
        load(tmp_path / "bad.json")
    (tmp_path / "good.json").write_text(json.dumps(ideal()))
    assert load(tmp_path / "good.json").name == "Bus"


def test_canonical_ignores_the_form_of_the_nodes():
    assert parse(ideal(nodes=["A"])).canonical() == parse(ideal(nodes=[{"name": "A"}])).canonical()
    assert parse(ideal(nodes=["A"])).canonical() != parse(ideal(nodes=["B"])).canonical()


def test_can():
    description = parse({"name": "Can", "bus": "CAN", "parameters": {"CAN_BAUDRATE": 250000}, "nodes": ["A", "B"]})
    assert description.bus_notifications is True
    assert description.mime_type == MIME_TYPES["CAN"]
    assert description.parameters == {"CAN_BAUDRATE": 250000}
    with pytest.raises(DescriptionError, match="expected a int"):
        parse({"name": "Can", "bus": "CAN", "parameters": {"CAN_BAUDRATE": 1.5}, "nodes": ["A"]})
    with pytest.raises(DescriptionError, match="lower than 1"):
        parse({"name": "Can", "bus": "CAN", "parameters": {"CAN_BAUDRATE": 0}, "nodes": ["A"]})
    with pytest.raises(DescriptionError, match="only the IDEAL bus takes a network"):
        parse({"name": "Can", "bus": "CAN", "network": "CAN", "nodes": ["A"]})


def test_lin():
    description = parse({"name": "Lin", "bus": "LIN", "parameters": {"LIN_NO_RESPONSE_TIMEOUT": 100},
                         "nodes": ["Commander", "Responder"]})
    assert description.mime_type == MIME_TYPES["LIN"]
    assert description.parameters == {"LIN_NO_RESPONSE_TIMEOUT": 100.0}


def test_ethernet():
    description = parse({"name": "Eth", "bus": "ETHERNET", "parameters": {"ETHERNET_PHY": "2.5GBASE-T1"},
                         "nodes": ["A", "B"]})
    assert description.mime_type == MIME_TYPES["ETHERNET"]
    with pytest.raises(DescriptionError, match="does not match"):
        parse({"name": "Eth", "bus": "ETHERNET", "parameters": {"ETHERNET_PHY": "FAST"}, "nodes": ["A"]})


def test_ideal_ethernet_phy():
    description = parse(ideal(network="ETHERNET", parameters={"ETHERNET_PHY": "10BASE-T1S"}))
    assert description.network == "ETHERNET"
    assert description.parameters == {"ETHERNET_PHY": "10BASE-T1S"}
    with pytest.raises(DescriptionError, match="with the network ETHERNET only, not CAN"):
        parse(ideal(parameters={"ETHERNET_PHY": "10BASE-T1S"}))
