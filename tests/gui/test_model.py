import json
from pathlib import Path

import pytest

from fmu_bus.buses import BUS_TYPES
from fmu_bus.description import DescriptionError, parse
from fmu_bus.gui.model import (FormState, NodeState, default_max_size, error_fields, from_json,
                               parameter_values, to_json, validate)

BUSES = sorted((Path(__file__).resolve().parents[2] / "demo" / "buses").glob("*.json"))


@pytest.mark.parametrize("path", BUSES, ids=[path.stem for path in BUSES])
def test_round_trip_of_the_demo(path):
    data = json.loads(path.read_text("utf-8"))
    state, warnings = from_json(data)
    assert warnings == []
    written = to_json(state)
    # busNotifications is always written, with the default of the bus type.
    assert written.pop("busNotifications") is BUS_TYPES[data["bus"]].notifications
    assert written == data
    assert parse(to_json(state)) == parse(data)


def test_keys_in_the_order_of_the_schema():
    data = {"nodes": ["A"], "busNotifications": False, "maxSize": 64, "bus": "CAN", "description": "d", "name": "B",
            "parameters": {"CAN_BAUDRATE": 250000}}
    assert list(to_json(from_json(data)[0])) == ["name", "description", "bus", "maxSize", "busNotifications",
                                                 "parameters", "nodes"]


def test_bus_notifications_always_written():
    state = FormState(bus_notifications=False)
    assert to_json(state)["busNotifications"] is False
    state.bus = "IDEAL"
    state.bus_notifications = True
    assert to_json(state)["busNotifications"] is False      # the ideal bus sends none
    assert validate(state)[1] == []


def test_parameters_kept_when_the_bus_type_changes():
    state = FormState()
    state.set_parameter("CAN_BAUDRATE", "250000")
    state.bus = "LIN"
    state.set_parameter("LIN_BAUDRATE", "9600")
    assert to_json(state)["parameters"] == {"LIN_BAUDRATE": 9600}
    state.bus = "CAN"
    assert to_json(state)["parameters"] == {"CAN_BAUDRATE": 250000}


def test_parameter_types():
    state = FormState(bus="FLEXRAY")
    state.set_parameter("FLEXRAY_DELIVERY_ON_BOUNDARY", "false")
    state.set_parameter("FLEXRAY_TSS", "")
    assert to_json(state)["parameters"] == {"FLEXRAY_DELIVERY_ON_BOUNDARY": False}
    state = FormState(bus="ETHERNET")
    state.set_parameter("ETHERNET_PHY", "1000BASE-T1")
    state.set_parameter("ETHERNET_COLLISION_WINDOW", "256.5")
    assert to_json(state)["parameters"] == {"ETHERNET_PHY": "1000BASE-T1", "ETHERNET_COLLISION_WINDOW": 256.5}
    assert from_json(to_json(state))[0].parameters == state.parameters


def test_ethernet_phy_of_the_ideal_bus():
    state = FormState(bus="IDEAL", network="CAN")
    state.set_parameter("ETHERNET_PHY", "1000BASE-T1")
    assert "ETHERNET_PHY" not in state.shown_parameters()
    assert "parameters" not in to_json(state)
    state.network = "ETHERNET"
    assert to_json(state)["parameters"] == {"ETHERNET_PHY": "1000BASE-T1"}


def test_nodes():
    state = FormState(max_size="64", nodes=[NodeState("A"), NodeState("B", "4096")])
    assert to_json(state)["nodes"] == ["A", {"name": "B", "maxSize": 4096}]
    assert state.free_node_name() == "Node1"
    state.nodes.append(NodeState("Node1"))
    assert state.free_node_name() == "Node2"
    assert default_max_size(state) == 64


def test_warnings_of_what_the_form_cannot_hold():
    data = {"name": "B", "bus": "CAN", "network": "LIN", "extra": 1, "parameters": {"LIN_BAUDRATE": 9600},
            "nodes": ["A", 3, {"name": "C", "color": "red"}]}
    state, warnings = from_json(data)
    assert warnings == [
        "extra: unknown key, ignored.",
        "network: only the IDEAL bus takes a network, ignored with the CAN bus.",
        "parameters/LIN_BAUDRATE: not a parameter of the CAN bus, ignored.",
        "nodes/1: not a Bus Terminal, ignored.",
        "nodes/2: unknown keys color, ignored.",
    ]
    assert [node.name for node in state.nodes] == ["A", "C"]
    with pytest.raises(DescriptionError):
        from_json([])


def test_invalid_values_kept_and_reported():
    state = FormState(name="1Bus", max_size="big", nodes=[NodeState("A"), NodeState("A", "0")])
    state.set_parameter("CAN_BAUDRATE", "fast")
    description, errors = validate(state)
    assert description is None
    assert error_fields(errors) == {"name", "maxSize", "nodes", "nodes/1"}
    assert to_json(state)["maxSize"] == "big"
    # The rules of the bus type are checked once the schema is satisfied.
    state = FormState()
    state.set_parameter("CAN_BAUDRATE", "fast")
    _, errors = validate(state)
    assert errors == ["parameters/CAN_BAUDRATE: expected a int, got 'fast'."]
    assert error_fields(errors) == {"parameters", "parameters/CAN_BAUDRATE"}


def test_duplicate_names_reported_on_the_nodes():
    _, errors = validate(FormState(nodes=[NodeState("A"), NodeState("A")]))
    assert errors == ["nodes: duplicate names A."]
    assert error_fields(errors) == {"nodes"}


def test_parameter_values():
    state = FormState()
    state.set_parameter("CAN_BAUDRATE", "250000")
    assert parameter_values(state) == [("CAN_BAUDRATE", "250000", False), ("CAN_FD_BAUDRATE", "2000000", True),
                                       ("CAN_XL_BAUDRATE", "10000000", True), ("STRICT", "true", True)]
    assert parameter_values(FormState(bus="IDEAL", network="LIN")) == []
    assert parameter_values(FormState(bus="FLEXRAY"))[2] == ("FLEXRAY_DELIVERY_ON_BOUNDARY", "true", True)


def test_name_of_the_fmu_with_parameters():
    state = FormState()
    state.set_parameter("CAN_BAUDRATE", "250000")
    assert validate(state, "FromFile")[0].name == "FromFile"
