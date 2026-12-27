"""DBC (CAN), read with canmatrix: the nodes (BU_) and the attributes Baudrate, BaudrateCANFD of the network."""

from pathlib import Path

from . import Cluster, DatabaseError, missing_library


def _rate(matrix, name: str):
    """The global attribute name (or its default) as a positive integer, or None."""
    try:
        value = matrix.attribute(name)
    except (KeyError, AttributeError):
        return None
    if value in (None, ""):
        return None
    try:
        rate = int(float(str(value).strip().strip('"')))
    except ValueError as error:
        raise DatabaseError(f"the attribute {name} '{value}' is not a bit rate.") from error
    return rate if rate > 0 else None


def read(path: Path) -> list:
    try:
        import canmatrix.formats
    except ImportError as error:
        raise missing_library("canmatrix") from error
    try:
        matrix = canmatrix.formats.loadp_flat(str(path), import_type="dbc")
    except Exception as error:          # noqa: BLE001 - canmatrix raises many kinds of errors on a malformed file
        raise DatabaseError(f"'{path}' cannot be read as a DBC: {error}") from error
    if matrix is None:
        raise DatabaseError(f"'{path}' cannot be read as a DBC.")

    parameters = {}
    for attribute, parameter in (("Baudrate", "CAN_BAUDRATE"), ("BaudrateCANFD", "CAN_FD_BAUDRATE")):
        rate = _rate(matrix, attribute)
        if rate is not None:
            parameters[parameter] = rate
    nodes = tuple(ecu.name for ecu in matrix.ecus)
    return [Cluster(name=path.stem, bus="CAN", nodes=nodes, parameters=parameters)]
