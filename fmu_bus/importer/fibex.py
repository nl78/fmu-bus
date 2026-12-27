"""FIBEX (ASAM MCD-2 NET), read with the standard library: its clusters (CLUSTER), their protocol (PROTOCOL) and bit
rate (SPEED), and the ECUs whose connectors reference one of their channels. The namespaces, which differ between the
versions of FIBEX, are ignored."""

import xml.etree.ElementTree as ET
from pathlib import Path

from . import Cluster, DatabaseError, ethernet_warnings, positive_rate


def _local(tag: str) -> str:
    return tag.rsplit("}", 1)[-1]


def _children(element, name: str) -> list:
    return [child for child in element if _local(child.tag) == name]


def _descendants(element, name: str) -> list:
    return [child for child in element.iter() if _local(child.tag) == name]


def _text(element, name: str) -> str | None:
    found = _children(element, name)
    return found[0].text.strip() if found and found[0].text else None


def _bus(protocol: str | None) -> str | None:
    """The bus type of a PROTOCOL: CAN (and CAN FD), LIN, FlexRay, Ethernet; None for the others."""
    protocol = (protocol or "").lower()
    for word, bus in (("flexray", "FLEXRAY"), ("ethernet", "ETHERNET"), ("lin", "LIN"), ("can", "CAN")):
        if word in protocol:
            return bus
    return None


def read(path: Path) -> list:
    try:
        root = ET.parse(path).getroot()
    except ET.ParseError as error:
        raise DatabaseError(f"'{path}' cannot be read as a FIBEX: {error}") from error
    if _local(root.tag) != "FIBEX":
        raise DatabaseError(f"'{path}' is not a FIBEX (its root element is {_local(root.tag)}).")

    ecus_of_channel: dict = {}
    for ecu in _descendants(root, "ECU"):
        name = _text(ecu, "SHORT-NAME")
        for reference in _descendants(ecu, "CHANNEL-REF"):
            ecus = ecus_of_channel.setdefault(reference.get("ID-REF"), [])
            if name and name not in ecus:
                ecus.append(name)

    found = []
    for cluster in _descendants(root, "CLUSTER"):
        name = _text(cluster, "SHORT-NAME") or cluster.get("ID", "")
        bus = _bus(_text(cluster, "PROTOCOL"))
        if bus is None:
            continue
        nodes: list = []
        for reference in _descendants(cluster, "CHANNEL-REF"):
            nodes += [ecu for ecu in ecus_of_channel.get(reference.get("ID-REF"), []) if ecu not in nodes]
        speed = positive_rate(_text(cluster, "SPEED"), f"SPEED of the cluster {name}")
        parameters, warnings = {}, []
        if speed is not None:
            if bus == "ETHERNET":
                warnings += ethernet_warnings(speed)
            else:
                parameters[{"CAN": "CAN_BAUDRATE", "LIN": "LIN_BAUDRATE", "FLEXRAY": "FLEXRAY_BAUDRATE"}[bus]] = speed
        if bus == "FLEXRAY":
            tss = _descendants(cluster, "T-S-S-TRANSMITTER")
            if tss and tss[0].text:
                parameters["FLEXRAY_TSS"] = int(tss[0].text.strip())
        found.append(Cluster(name=name, bus=bus, nodes=tuple(nodes), parameters=parameters, warnings=tuple(warnings)))
    return found
