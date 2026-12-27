"""LDF (LIN), read with ldfparser: the commander (Master) and the responders (Slaves), LIN_speed."""

from pathlib import Path

from . import Cluster, DatabaseError, missing_library


def read(path: Path) -> list:
    try:
        import ldfparser
    except ImportError as error:
        raise missing_library("ldfparser") from error
    try:
        ldf = ldfparser.parse_ldf(path=str(path))
    except Exception as error:          # noqa: BLE001 - the parser raises many kinds of errors on a malformed file
        raise DatabaseError(f"'{path}' cannot be read as a LDF: {error}") from error

    master = ldf.get_master()
    nodes = ([master.name] if master else []) + [slave.name for slave in ldf.get_slaves()]
    parameters = {}
    baudrate = ldf.get_baudrate()
    if baudrate:
        parameters["LIN_BAUDRATE"] = int(round(baudrate))
    return [Cluster(name=ldf.get_channel() or path.stem, bus="LIN", nodes=tuple(nodes), parameters=parameters)]
