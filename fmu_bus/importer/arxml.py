"""ARXML (AUTOSAR), read with autosar-data: its CAN-CLUSTER, LIN-CLUSTER, FLEXRAY-CLUSTER and ETHERNET-CLUSTER, their
bit rates, and the ECU-INSTANCEs whose communication connectors their physical channels reference."""

from pathlib import Path

from . import Cluster, DatabaseError, ethernet_warnings, missing_library, positive_rate

BUSES = {"CAN-CLUSTER": "CAN", "LIN-CLUSTER": "LIN", "FLEXRAY-CLUSTER": "FLEXRAY", "ETHERNET-CLUSTER": "ETHERNET"}

# Parameters of fmu-bus given by the sub-elements of <bus>-CLUSTER-CONDITIONAL.
PARAMETERS = {
    "CAN": (("BAUDRATE", "CAN_BAUDRATE"), ("CAN-FD-BAUDRATE", "CAN_FD_BAUDRATE"),
            ("CAN-XL-BAUDRATE", "CAN_XL_BAUDRATE")),
    "LIN": (("BAUDRATE", "LIN_BAUDRATE"),),
    "FLEXRAY": (("BAUDRATE", "FLEXRAY_BAUDRATE"), ("TRANSMISSION-START-SEQUENCE-DURATION", "FLEXRAY_TSS")),
    "ETHERNET": (),
}


def _sub(element, name: str):
    """The sub-element, or None (also when the version of AUTOSAR of the file does not have it)."""
    if element is None:
        return None
    try:
        return element.get_sub_element(name)
    except Exception:                   # noqa: BLE001 - autosar-data raises on a name unknown to the version
        return None


def _nodes(conditional, warnings: list) -> tuple:
    nodes: list = []
    channels = _sub(conditional, "PHYSICAL-CHANNELS")
    for channel in (channels.sub_elements if channels is not None else []):
        connectors = _sub(channel, "COMM-CONNECTORS")
        for item in (connectors.sub_elements if connectors is not None else []):
            reference = _sub(item, "COMMUNICATION-CONNECTOR-REF")
            if reference is None:
                continue
            try:
                ecu = reference.reference_target.named_parent
            except Exception:           # noqa: BLE001 - a reference to an element missing from the file
                warnings.append(f"the connector '{reference.character_data}' of the channel {channel.item_name} "
                                f"is not in the file: its ECU is left out.")
                continue
            if ecu is not None and ecu.element_name == "ECU-INSTANCE" and ecu.item_name not in nodes:
                nodes.append(ecu.item_name)
    return tuple(nodes)


def read(path: Path) -> list:
    try:
        import autosar_data
    except ImportError as error:
        raise missing_library("autosar-data") from error
    model = autosar_data.AutosarModel()
    try:
        model.load_file(str(path), strict=False)
    except Exception as error:          # noqa: BLE001 - AutosarDataError, OSError...
        raise DatabaseError(f"'{path}' cannot be read as an ARXML: {error}") from error

    found = []
    for _, element in model.elements_dfs:
        bus = BUSES.get(element.element_name)
        if bus is None:
            continue
        name = element.item_name
        conditional = _sub(_sub(element, f"{element.element_name}-VARIANTS"), f"{element.element_name}-CONDITIONAL")
        warnings: list = []
        parameters: dict[str, int] = {}
        for sub_element, parameter in PARAMETERS[bus]:
            value = _sub(conditional, sub_element)
            if value is None or value.character_data in (None, ""):
                continue
            if parameter == "FLEXRAY_TSS":              # a duration in bits, not a bit rate: 0 is allowed
                parameters[parameter] = int(value.character_data)
            else:
                rate = positive_rate(value.character_data, f"{sub_element} of the cluster {name}")
                if rate is not None:
                    parameters[parameter] = rate
        if bus == "ETHERNET":
            rate = _sub(conditional, "BAUDRATE")
            speed = positive_rate(rate.character_data if rate is not None else None, f"BAUDRATE of the cluster {name}")
            if speed is not None:
                warnings += ethernet_warnings(speed)
        nodes = _nodes(conditional, warnings)
        found.append(Cluster(name=name, bus=bus, nodes=nodes, parameters=parameters, warnings=tuple(warnings)))
    return found
