"""State of the form of the GUI, and the JSON description it reads and writes. No Qt here."""

from dataclasses import dataclass, field
from typing import Any

from ..buses import BUS_TYPES
from ..description import DEFAULT_MAX_SIZE, DescriptionError, load_schema, parse

BUS_NAMES = list(load_schema()["properties"]["bus"]["enum"])
NETWORK_NAMES = list(load_schema()["properties"]["network"]["enum"])
KEYS = list(load_schema()["properties"])        # order of the keys in the JSON written
DEFAULT_NAME = "Bus"            # name of the FMU checked while it has no file


@dataclass
class NodeState:
    name: str
    max_size: str = ""          # text of the field; empty: the maxSize of the bus


@dataclass
class FormState:
    """What the form holds: the fields as typed, so that an invalid value is kept and reported."""
    name: str = ""              # no field: kept from the JSON file read; empty: the name of the FMU file
    description: str = ""
    bus: str = "CAN"
    network: str = "CAN"        # used with the IDEAL bus only
    max_size: str = ""
    bus_notifications: bool = True
    # Values of the parameters typed for each bus type, kept when the bus type changes: {bus: {name: text}}. The text
    # of a boolean parameter is "true" or "false"; an empty text (or no entry) is the default.
    parameters: dict = field(default_factory=dict)
    nodes: list = field(default_factory=lambda: [NodeState("Node1"), NodeState("Node2")])

    def parameter(self, name: str) -> str:
        return self.parameters.get(self.bus, {}).get(name, "")

    def set_parameter(self, name: str, text: str):
        self.parameters.setdefault(self.bus, {})[name] = text

    def shown_parameters(self) -> list:
        """Names of the parameters of the current bus type that the form shows."""
        names = list(BUS_TYPES[self.bus].parameters)
        if self.bus == "IDEAL" and self.network != "ETHERNET":
            names.remove("ETHERNET_PHY")
        return names

    def free_node_name(self) -> str:
        names = {node.name for node in self.nodes}
        index = 1
        while f"Node{index}" in names:
            index += 1
        return f"Node{index}"


def _number(text: str):
    """The JSON value of a numeric field: a number when the text is one, else the text, reported by the validation."""
    text = text.strip()
    for kind in (int, float):
        try:
            return kind(text)
        except ValueError:
            pass
    return text


def _parameter_value(bus: str, name: str, text: str):
    spec = BUS_TYPES[bus].parameters[name]
    if spec.type is bool:
        return {"true": True, "false": False}.get(text, text)
    if spec.type is str:
        return text
    return _number(text)


def _parameter_text(value) -> str:
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, float) and value.is_integer():
        return str(int(value))      # 126, not 126.0
    return str(value)


def to_json(state: FormState) -> dict:
    """The JSON description of the form: busNotifications always written, empty fields left out."""
    data: dict[str, Any] = {"name": state.name} if state.name else {}
    if state.description:
        data["description"] = state.description
    data["bus"] = state.bus
    if state.bus == "IDEAL":
        data["network"] = state.network
    if state.max_size.strip():
        data["maxSize"] = _number(state.max_size)
    data["busNotifications"] = bus_notifications(state)
    parameters = {name: _parameter_value(state.bus, name, state.parameter(name))
                  for name in state.shown_parameters() if state.parameter(name).strip()}
    if parameters:
        data["parameters"] = parameters
    data["nodes"] = [{"name": node.name, "maxSize": _number(node.max_size)} if node.max_size.strip() else node.name
                     for node in state.nodes]
    return {key: data[key] for key in KEYS if key in data}


def bus_notifications(state: FormState) -> bool:
    """The bus notifications written: false for a bus type that sends none (IDEAL), whatever the check box holds."""
    return state.bus_notifications and BUS_TYPES[state.bus].notifications


def from_json(data) -> tuple:
    """The form of a decoded JSON description, and the warnings on what the form cannot hold (lost at the next save)."""
    if not isinstance(data, dict):
        raise DescriptionError("the description is not a JSON object.")
    warnings = [f"{key}: unknown key, ignored." for key in data if key not in KEYS]
    state = FormState(nodes=[])
    state.name = str(data.get("name", ""))
    state.description = str(data.get("description", ""))

    bus = data.get("bus", "CAN")
    if bus not in BUS_NAMES:
        warnings.append(f"bus: unknown bus type {bus!r}, replaced by CAN.")
        bus = "CAN"
    state.bus = bus

    if "network" in data:
        if bus != "IDEAL":
            warnings.append(f"network: only the IDEAL bus takes a network, ignored with the {bus} bus.")
        elif data["network"] in NETWORK_NAMES:
            state.network = data["network"]
        else:
            warnings.append(f"network: unknown network {data['network']!r}, replaced by CAN.")

    if "maxSize" in data:
        state.max_size = str(data["maxSize"])
    state.bus_notifications = bool(data.get("busNotifications", BUS_TYPES[bus].notifications))
    if not BUS_TYPES[bus].notifications:
        state.bus_notifications = True      # what the check box gets back if the bus type changes
        if data.get("busNotifications"):
            warnings.append(f"busNotifications: the {bus} bus sends no bus notification, ignored.")

    parameters = data.get("parameters", {})
    if not isinstance(parameters, dict):
        warnings.append("parameters: not an object, ignored.")
        parameters = {}
    for name, value in parameters.items():
        if name in state.shown_parameters():
            state.set_parameter(name, _parameter_text(value))
        else:
            warnings.append(f"parameters/{name}: not a parameter of the {bus} bus, ignored.")

    nodes = data.get("nodes", [])
    for index, item in enumerate(nodes if isinstance(nodes, list) else []):
        if isinstance(item, str):
            state.nodes.append(NodeState(item))
        elif isinstance(item, dict) and "name" in item:
            unknown = sorted(set(item) - {"name", "maxSize"})
            if unknown:
                warnings.append(f"nodes/{index}: unknown keys {', '.join(unknown)}, ignored.")
            state.nodes.append(NodeState(str(item["name"]), str(item["maxSize"]) if "maxSize" in item else ""))
        else:
            warnings.append(f"nodes/{index}: not a Bus Terminal, ignored.")
    if not isinstance(nodes, list):
        warnings.append("nodes: not an array, ignored.")
    return state, warnings


def validate(state: FormState, default_name: str = DEFAULT_NAME) -> tuple:
    """(description, []) when the form gives a valid description, else (None, errors).

    `default_name`: the name of the FMU when the state has none (that of the FMU file, when it is generated)."""
    try:
        return parse(to_json(state), default_name), []
    except DescriptionError as error:
        return None, str(error).splitlines()


def error_fields(errors: list) -> set:
    """The fields named by the errors: 'name', 'maxSize', 'parameters/<NAME>', 'nodes', 'nodes/<index>'..."""
    fields = set()
    for error in errors:
        location = error.split(":", 1)[0]
        parts = location.split("/")
        if parts[0] in ("nodes", "parameters") and len(parts) > 1:
            fields.add(f"{parts[0]}/{parts[1]}")
        fields.add(parts[0])
    return fields


def default_max_size(state: FormState) -> int:
    """The maxSize of a node without its own: the one of the bus, when the field holds a valid number."""
    value = _number(state.max_size)
    return value if isinstance(value, int) and value >= 1 else DEFAULT_MAX_SIZE


def default_text(bus: str, name: str) -> str:
    """The default of a parameter, as shown in its empty field."""
    return _parameter_text(BUS_TYPES[bus].parameters[name].default)


def parameter_values(state: FormState) -> list:
    """The parameters shown, with their value: [(name, text, is_default)], the default when the field is empty."""
    values = []
    for name in state.shown_parameters():
        text = state.parameter(name).strip()
        values.append((name, text, False) if text else (name, default_text(state.bus, name), True))
    return values
