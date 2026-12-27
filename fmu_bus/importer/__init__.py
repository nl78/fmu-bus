"""Import of a network from a database (DBC, LDF, ARXML, FIBEX): the description of fmu-bus of one of its clusters.

The libraries that read the databases are in the extra `import` (pip install 'fmu-bus[import]'): canmatrix (DBC),
ldfparser (LDF), autosar-data (ARXML); FIBEX is read with the standard library.
"""

import importlib
import json
from dataclasses import dataclass, field
from typing import Any
from pathlib import Path

from ..description import DescriptionError, identifier, parse


class DatabaseError(Exception):
    """The database cannot be read, or gives no description."""


@dataclass(frozen=True)
class Cluster:
    """A network of the database: its name, bus type, nodes and the parameters of fmu-bus it gives."""
    name: str
    bus: str                                        # CAN, LIN, FLEXRAY, ETHERNET
    nodes: tuple
    parameters: dict = field(default_factory=dict)
    warnings: tuple = ()                            # what the database gives that the description cannot hold


FORMATS = {".dbc": "dbc", ".ldf": "ldf", ".arxml": "arxml"}


def _reader(path: Path):
    """The module that reads the format of the database, from its extension (or its root element for .xml)."""
    suffix = path.suffix.lower()
    module = FORMATS.get(suffix)
    if module is None and suffix in (".xml", ".fibex"):
        head = path.read_bytes()[:4096]
        module = "fibex" if b"FIBEX" in head else "arxml" if b"AUTOSAR" in head else None
    if module is not None:
        return importlib.import_module(f".{module}", __package__)
    raise DatabaseError(f"'{path}': unknown format of database (expected .dbc, .ldf, .arxml, or a FIBEX .xml).")


def positive_rate(text, what: str) -> int | None:
    """A bit rate of the database, in bit/s: a positive integer, or None when the database gives none."""
    if text is None or str(text).strip() == "":
        return None
    try:
        rate = int(float(str(text).strip()))
    except ValueError as error:
        raise DatabaseError(f"the {what} '{text}' is not a bit rate.") from error
    if rate <= 0:
        raise DatabaseError(f"the {what} '{text}' is not a positive bit rate.")
    return rate


def ethernet_warnings(rate: int) -> list:
    """The bit rate of an Ethernet cluster does not tell its PHY (100BASE-T1 or 100BASE-TX...): ETHERNET_PHY is left
    to its default."""
    return [f"the Ethernet cluster has a bit rate of {rate} bit/s: set ETHERNET_PHY to its PHY (default 100BASE-T1)."]


def missing_library(name: str) -> DatabaseError:
    return DatabaseError(f"the library {name} is needed to read this database: pip install 'fmu-bus[import]'.")


def clusters(path: Path) -> list:
    """The clusters of the database, in their order in the file."""
    path = Path(path)
    if not path.is_file():
        raise DatabaseError(f"'{path}': no such file.")
    return _reader(path).read(path)


def select(found: list, name: str | None) -> Cluster:
    """The cluster named name, or the only one."""
    names = ", ".join(cluster.name for cluster in found) or "none"
    if name is None:
        if len(found) == 1:
            return found[0]
        if not found:
            raise DatabaseError("the database has no cluster of a bus type of fmu-bus (CAN, LIN, FlexRay, Ethernet).")
        raise DatabaseError(f"the database has several clusters: choose one with --cluster ({names}).")
    for cluster in found:
        if cluster.name == name:
            return cluster
    raise DatabaseError(f"no cluster '{name}' in the database (clusters: {names}).")


def description(cluster: Cluster, source: str) -> dict:
    """The JSON description of fmu-bus of the cluster, checked."""
    nodes = [identifier(node) for node in cluster.nodes]
    renamed = [f"'{node}' as {name}" for node, name in zip(cluster.nodes, nodes, strict=True) if node != name]
    if not nodes:
        raise DatabaseError(f"the cluster '{cluster.name}' has no node.")
    data: dict[str, Any] = {
        "name": identifier(cluster.name),
        "description": f"{cluster.bus} cluster {cluster.name} of {source}",
        "bus": cluster.bus,
    }
    if cluster.parameters:
        data["parameters"] = dict(cluster.parameters)
    data["nodes"] = nodes
    try:
        parse(data)
    except DescriptionError as error:
        message = str(error)
        if renamed:
            message += f"\n(nodes renamed as identifiers: {', '.join(renamed)})"
        raise DatabaseError(f"the cluster '{cluster.name}' gives an invalid description:\n{message}") from error
    return data


def import_database(path: Path, cluster: str | None = None) -> tuple:
    """(description, warnings) of a cluster of the database."""
    path = Path(path)
    selected = select(clusters(path), cluster)
    return description(selected, path.name), list(selected.warnings)


def write(data: dict, output: Path):
    Path(output).write_text(json.dumps(data, indent=2) + "\n", "utf-8")
