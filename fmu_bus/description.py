"""JSON description of the network, checked against the schema and the rules of the bus type."""

import functools
import json
import re
from dataclasses import dataclass
from importlib import resources
from pathlib import Path

import jsonschema

from .buses import BUS_TYPES, MIME_TYPES, BusType

DEFAULT_MAX_SIZE = 2048


class DescriptionError(Exception):
    """The description cannot be turned into an FMU."""


@dataclass(frozen=True)
class Node:
    name: str
    max_size: int


@dataclass(frozen=True)
class Description:
    """A description checked, with its defaults applied: what the generator writes in the FMU."""
    name: str
    description: str
    bus: BusType
    network: str            # network of the bus: its own name, or the network of the IDEAL bus
    mime_type: str
    max_size: int
    bus_notifications: bool
    parameters: dict
    nodes: tuple

    def canonical(self) -> str:
        """Text that identifies the content of the FMU, for its instantiationToken."""
        return json.dumps({
            "name": self.name, "description": self.description, "bus": self.bus.name, "mimeType": self.mime_type,
            "busNotifications": self.bus_notifications, "parameters": self.parameters,
            "nodes": [[node.name, node.max_size] for node in self.nodes],
        }, sort_keys=True)


@functools.cache
def load_schema() -> dict:
    """The JSON schema of the description (read once: not to be modified)."""
    return json.loads(resources.files(__package__).joinpath("schema/description.schema.json").read_text("utf-8"))


def _location(error: jsonschema.ValidationError) -> str:
    return "/".join(str(item) for item in error.absolute_path) or "(root)"


def identifier(text: str) -> str:
    """A C identifier made of a text, e.g. the stem of an FMU file: '2-can' gives '_2_can'."""
    name = re.sub(r"[^A-Za-z0-9_]", "_", text)
    return f"_{name}" if not name or name[0].isdigit() else name


def parse(data, default_name: str | None = None) -> Description:
    """Check a decoded JSON description and return it with its defaults applied.

    `default_name`: the name of the FMU when the description has none, usually `identifier()` of the stem of the FMU
    file."""
    validator = jsonschema.Draft202012Validator(load_schema())
    errors = sorted(validator.iter_errors(data), key=lambda error: list(error.absolute_path))
    if errors:
        raise DescriptionError("\n".join(f"{_location(error)}: {error.message}" for error in errors))

    name = data.get("name", default_name)
    if name is None:
        raise DescriptionError("name: no name, and no FMU file to take it from.")
    if not re.fullmatch(load_schema()["properties"]["name"]["pattern"], name):
        raise DescriptionError(f"name: '{name}' is not a C identifier.")

    bus = BUS_TYPES[data["bus"]]
    if not bus.implemented:
        raise DescriptionError(f"bus: the bus type {bus.name} is not implemented yet.")

    if bus.name == "IDEAL":
        if "network" not in data:
            raise DescriptionError("network: the IDEAL bus needs the network that gives its MIME type.")
        network = data["network"]
        mime_type = MIME_TYPES[network]
        if "ETHERNET_PHY" in data.get("parameters", {}) and network != "ETHERNET":
            raise DescriptionError(f"parameters/ETHERNET_PHY: the IDEAL bus takes it with the network ETHERNET only, "
                                   f"not {network}.")
    else:
        if "network" in data:
            raise DescriptionError(f"network: only the IDEAL bus takes a network, the bus is {bus.name}.")
        network = bus.name
        mime_type = MIME_TYPES[bus.name]

    bus_notifications = data.get("busNotifications", bus.notifications)
    if bus_notifications and not bus.notifications:
        raise DescriptionError(f"busNotifications: the {bus.name} bus sends no bus notification.")

    parameters = {}
    for parameter, value in data.get("parameters", {}).items():
        spec = bus.parameters.get(parameter)
        if spec is None:
            known = ", ".join(sorted(bus.parameters)) or "none"
            raise DescriptionError(f"parameters/{parameter}: unknown parameter of the {bus.name} bus (known: {known}).")
        if spec.type is float and isinstance(value, int) and not isinstance(value, bool):
            value = float(value)
        if not isinstance(value, spec.type) or (spec.type is not bool and isinstance(value, bool)):
            raise DescriptionError(f"parameters/{parameter}: expected a {spec.type.__name__}, got {value!r}.")
        if spec.pattern is not None and not re.fullmatch(spec.pattern, value):
            raise DescriptionError(f"parameters/{parameter}: '{value}' does not match {spec.pattern}.")
        if spec.minimum is not None and value < spec.minimum:
            raise DescriptionError(f"parameters/{parameter}: {value} is lower than {spec.minimum}.")
        parameters[parameter] = value

    max_size = data.get("maxSize", DEFAULT_MAX_SIZE)
    nodes = []
    for item in data["nodes"]:
        if isinstance(item, str):
            nodes.append(Node(item, max_size))
        else:
            nodes.append(Node(item["name"], item.get("maxSize", max_size)))
    names = [node.name for node in nodes]
    duplicates = sorted({name for name in names if names.count(name) > 1})
    if duplicates:
        raise DescriptionError(f"nodes: duplicate names {', '.join(duplicates)}.")
    if bus.error_input and "ErrorInjection" in names:
        raise DescriptionError("nodes: 'ErrorInjection' is the name of the error input of the FMU.")

    return Description(name=name, description=data.get("description", ""), bus=bus, network=network,
                       mime_type=mime_type,
                       max_size=max_size, bus_notifications=bus_notifications, parameters=parameters,
                       nodes=tuple(nodes))


def load(path: Path, default_name: str | None = None) -> Description:
    """Read a JSON description from a file, and check it (see `parse()`)."""
    try:
        data = json.loads(Path(path).read_text("utf-8"))
    except OSError as error:
        raise DescriptionError(f"cannot read '{path}': {error.strerror}.") from error
    except json.JSONDecodeError as error:
        raise DescriptionError(f"'{path}' is not valid JSON: {error}.") from error
    return parse(data, default_name)
