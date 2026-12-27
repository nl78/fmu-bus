"""Generation of the Bus Simulation FMU from its description."""

import os
import tempfile
import uuid
import zipfile
from dataclasses import dataclass
from datetime import datetime, timezone
from importlib import resources
from pathlib import Path
from xml.etree import ElementTree as ET

from . import __version__
from .buses import LS_BUS_VERSION, MIME_TYPES
from .description import Description

CONFIG_FILENAME = "fmu_bus.txt"
CONFIG_VERSION = 1
MANIFEST_PATH = "extra/org.fmi-standard.fmi-ls-bus/fmi-ls-manifest.xml"
LS_BUS_DESCRIPTION = ("Layered Standard for the simulation of bus communication on a Physical Signal Abstraction or "
                      "Network Abstraction based level.")
TOKEN_NAMESPACE = uuid.UUID("5d1f7a52-55c3-4f8e-9a4e-6f2b0c1d8e93")
LIBRARY_EXTENSIONS = {"darwin": ".dylib", "linux": ".so", "windows": ".dll"}
# Licenses of the runtime and of the headers compiled into it, where FMI 3.0 places them.
LICENSES_PATH = "documentation/licenses"

VR_TIME = 0
VR_ERROR = 1
VR_FIRST_NODE = 10
VR_PER_NODE = 5         # Rx_Data, Rx_Clock, Tx_Data, Tx_Clock, BusNotifications
VR_FIRST_CONSTANT = 10000


class GeneratorError(Exception):
    """The FMU cannot be written."""


@dataclass(frozen=True)
class NodeVariables:
    rx_data: int
    rx_clock: int
    tx_data: int
    tx_clock: int
    bus_notifications: int


def node_variables(index: int) -> NodeVariables:
    first = VR_FIRST_NODE + VR_PER_NODE * index
    return NodeVariables(*range(first, first + VR_PER_NODE))


def boolean_constants(description: Description) -> list:
    """Boolean constant outputs of the Configuration Terminals besides BusNotifications: (VR, name, value)."""
    constants = []
    if description.bus.name == "FLEXRAY":
        value = description.parameters.get("FLEXRAY_DELIVERY_ON_BOUNDARY",
                                          description.bus.parameters["FLEXRAY_DELIVERY_ON_BOUNDARY"].default)
        for index, node in enumerate(description.nodes):
            constants.append((VR_FIRST_CONSTANT + index, f"{node.name}.Configuration.DeliveryOnBoundary", value))
    return constants


def instantiation_token(description: Description) -> str:
    return "{" + str(uuid.uuid5(TOKEN_NAMESPACE, description.canonical())) + "}"


def _xml(root: ET.Element) -> bytes:
    ET.indent(root, space="  ")
    return ET.tostring(root, encoding="UTF-8", xml_declaration=True) + b"\n"


def model_description(description: Description, token: str, date: datetime) -> bytes:
    root = ET.Element("fmiModelDescription", {
        "fmiVersion": "3.0",
        "modelName": description.name,
        "description": description.description,
        "instantiationToken": token,
        "generationTool": f"fmu-bus {__version__}",
        "generationDateAndTime": date.strftime("%Y-%m-%dT%H:%M:%SZ"),
        "variableNamingConvention": "structured",
    })
    if not description.description:
        del root.attrib["description"]
    ET.SubElement(root, "CoSimulation", {
        "modelIdentifier": description.name,
        "needsExecutionTool": "false",
        "canBeInstantiatedOnlyOncePerProcess": "false",
        "canGetAndSetFMUState": "false",
        "canSerializeFMUState": "false",
        "canHandleVariableCommunicationStepSize": "true",
        "providesIntermediateUpdate": "false",
        "canReturnEarlyAfterIntermediateUpdate": "false",
        "providesEvaluateDiscreteStates": "false",
        "hasEventMode": "true",
    })
    categories = ET.SubElement(root, "LogCategories")
    for name, text in (("logStatusError", "Errors."),
                       ("logStatusWarning", "Warnings."),
                       ("logEvents", "Operations received and delivered, enabled by fmi3SetDebugLogging.")):
        ET.SubElement(categories, "Category", {"name": name, "description": text})

    variables = ET.SubElement(root, "ModelVariables")
    outputs = []
    # FMI 3.0 §2.4.7.4: exactly one independent variable, floating point, without start value.
    ET.SubElement(variables, "Float64", {
        "name": "time", "valueReference": str(VR_TIME), "causality": "independent", "variability": "continuous",
        "description": "Simulation time",
    })
    if description.bus.error_input:
        ET.SubElement(variables, "Int32", {
            "name": "ErrorInjection", "valueReference": str(VR_ERROR), "causality": "input",
            "variability": "discrete", "start": "0",
            "description": "Code of the error applied to the next frame on the bus, whatever its sender (0: none).",
        })
    for index, node in enumerate(description.nodes):
        vr = node_variables(index)
        rx_data = ET.SubElement(variables, "Binary", {
            "name": f"{node.name}.Rx_Data", "valueReference": str(vr.rx_data), "causality": "input",
            "variability": "discrete", "clocks": str(vr.rx_clock), "mimeType": description.mime_type,
            "maxSize": str(node.max_size),
        })
        ET.SubElement(rx_data, "Start", {"value": ""})
        ET.SubElement(variables, "Clock", {
            "name": f"{node.name}.Rx_Clock", "valueReference": str(vr.rx_clock), "causality": "input",
            "variability": "discrete", "intervalVariability": "triggered",
        })
        ET.SubElement(variables, "Binary", {
            "name": f"{node.name}.Tx_Data", "valueReference": str(vr.tx_data), "causality": "output",
            "variability": "discrete", "clocks": str(vr.tx_clock), "mimeType": description.mime_type,
            "maxSize": str(node.max_size),
        })
        ET.SubElement(variables, "Clock", {
            "name": f"{node.name}.Tx_Clock", "valueReference": str(vr.tx_clock), "causality": "input",
            "variability": "discrete", "intervalVariability": "countdown",
        })
        ET.SubElement(variables, "Boolean", {
            "name": f"{node.name}.Configuration.BusNotifications", "valueReference": str(vr.bus_notifications),
            "causality": "output", "variability": "constant",
            "start": "true" if description.bus_notifications else "false",
        })
        outputs += [vr.tx_data, vr.bus_notifications]
    for constant, name, value in boolean_constants(description):
        ET.SubElement(variables, "Boolean", {
            "name": name, "valueReference": str(constant), "causality": "output", "variability": "constant",
            "start": "true" if value else "false",
        })
        outputs.append(constant)

    structure = ET.SubElement(root, "ModelStructure")
    for output in sorted(outputs):
        ET.SubElement(structure, "Output", {"valueReference": str(output)})

    return _xml(root)


def terminals_and_icons(description: Description) -> bytes:
    root = ET.Element("fmiTerminalsAndIcons", {"fmiVersion": "3.0"})
    terminals = ET.SubElement(root, "Terminals")
    if description.mime_type == MIME_TYPES["ETHERNET"]:
        # The Bus Terminals of an Ethernet Bus Simulation should be grouped by a Segment Terminal (LS-BUS 4.4.4).
        terminals = ET.SubElement(terminals, "Terminal", {
            "terminalKind": "org.fmi-ls-bus.ethernet-segment-terminal", "matchingRule": "none",
            "name": description.name,
        })
    for node in description.nodes:
        terminal = ET.SubElement(terminals, "Terminal", {
            "terminalKind": "org.fmi-ls-bus.network-terminal", "matchingRule": "org.fmi-ls-bus.transceiver",
            "name": node.name,
        })
        for member in ("Rx_Clock", "Rx_Data", "Tx_Clock", "Tx_Data"):
            ET.SubElement(terminal, "TerminalMemberVariable", {
                "variableKind": "signal", "variableName": f"{node.name}.{member}", "memberName": member,
            })
        configuration = ET.SubElement(terminal, "Terminal", {
            "terminalKind": "org.fmi-ls-bus.network-terminal.configuration", "matchingRule": "bus",
            "name": "Configuration",
        })
        ET.SubElement(configuration, "TerminalMemberVariable", {
            "variableKind": "signal", "variableName": f"{node.name}.Configuration.BusNotifications",
            "memberName": "BusNotifications",
        })
        for _, name, _ in boolean_constants(description):
            if name.startswith(f"{node.name}.Configuration."):
                ET.SubElement(configuration, "TerminalMemberVariable", {
                    "variableKind": "signal", "variableName": name, "memberName": name.rsplit(".", 1)[1],
                })
    return _xml(root)


def manifest() -> bytes:
    namespace = "http://fmi-standard.org/fmi-ls-manifest"
    ET.register_namespace("fmi-ls", namespace)
    root = ET.Element("fmiLayeredStandardManifest", {
        f"{{{namespace}}}fmi-ls-name": "org.fmi-standard.fmi-ls-bus",
        f"{{{namespace}}}fmi-ls-version": LS_BUS_VERSION,
        f"{{{namespace}}}fmi-ls-description": LS_BUS_DESCRIPTION,
        "isBusSimulationFMU": "true",
    })
    return _xml(root)


def _format_parameter(value) -> str:
    if isinstance(value, bool):
        return "1" if value else "0"
    if isinstance(value, float):
        return repr(value)
    return str(value)


def runtime_configuration(description: Description, token: str) -> bytes:
    lines = [
        f"# Version {CONFIG_VERSION}",
        "# Instantiation token",
        token,
        "# Bus type",
        description.bus.name,
        "# Error injection input: <VR>, or -1",
        str(VR_ERROR if description.bus.error_input else -1),
        "# Independent variable: <VR>, or -1",
        str(VR_TIME),
        "# Bus notifications: 0 or 1",
        "1" if description.bus_notifications else "0",
        "# Parameters: <NB>, then <NAME> <VALUE>",
    ]
    parameters = dict(description.parameters)
    if description.bus.name == "IDEAL":
        parameters["NETWORK"] = description.network      # the operations of configuration it keeps for itself
    lines.append(str(len(parameters)))
    lines += [f"{name} {_format_parameter(value)}" for name, value in sorted(parameters.items())]
    constants = boolean_constants(description)
    lines += ["# Boolean constants: <NB>, then <VR> <0|1>", str(len(constants))]
    lines += [f"{vr} {1 if value else 0}" for vr, _, value in constants]
    lines += [
        "# Bus Terminals: <NB>, then <VR Rx_Data> <VR Rx_Clock> <VR Tx_Data> <VR Tx_Clock> <VR BusNotifications> "
        "<maxSize Rx_Data> <maxSize Tx_Data> <NAME>",
        str(len(description.nodes)),
    ]
    for index, node in enumerate(description.nodes):
        vr = node_variables(index)
        lines.append(f"{vr.rx_data} {vr.rx_clock} {vr.tx_data} {vr.tx_clock} {vr.bus_notifications} "
                     f"{node.max_size} {node.max_size} {node.name}")
    return ("\n".join(lines) + "\n").encode("utf-8")


def runtime_binaries(directory: Path | None = None) -> dict:
    """The runtime libraries found in the package (fmu_bus/resources/<platform>/), by FMI 3.0 platform tuple."""
    if directory is None:
        directory = Path(str(resources.files(__package__).joinpath("resources")))
    binaries = {}
    if directory.is_dir():
        for platform in sorted(path for path in directory.iterdir() if path.is_dir()):
            system = platform.name.rsplit("-", 1)[-1]
            library = platform / f"fmu_bus{LIBRARY_EXTENSIONS.get(system, '')}"
            if system in LIBRARY_EXTENSIONS and library.is_file():
                binaries[platform.name] = library
    return binaries


def generation_date() -> datetime:
    """The date of the generation: SOURCE_DATE_EPOCH (reproducible builds) when it is set, else now."""
    epoch = os.environ.get("SOURCE_DATE_EPOCH")
    if epoch:
        try:
            return datetime.fromtimestamp(int(epoch), timezone.utc)
        except (ValueError, OverflowError, OSError) as error:
            raise GeneratorError(f"SOURCE_DATE_EPOCH: '{epoch}' is not a number of seconds.") from error
    return datetime.now(timezone.utc)


def select_binaries(binaries: dict, platforms: list | None) -> dict:
    """The binaries of the platforms asked for (all of them when platforms is None)."""
    if platforms is None:
        return binaries
    missing = sorted(set(platforms) - set(binaries))
    if missing:
        available = ", ".join(binaries) or "none"
        raise GeneratorError(f"no runtime for the platform(s) {', '.join(missing)} in the package "
                             f"(available: {available}).")
    return {platform: library for platform, library in binaries.items() if platform in platforms}


def generate(description: Description, output: Path, binaries_directory: Path | None = None,
             date: datetime | None = None, platforms: list | None = None) -> Path:
    """Write the FMU. It is written to a temporary file next to output, then renamed: a failure leaves no partial FMU.
    With the same date (SOURCE_DATE_EPOCH), the same description gives the same bytes."""
    binaries = select_binaries(runtime_binaries(binaries_directory), platforms)
    if not binaries:
        raise GeneratorError("no runtime library in the package: build it, then run 'cmake --install <build dir>'.")

    token = instantiation_token(description)
    date = date or generation_date()
    stamp = (max(date.year, 1980), date.month, date.day, date.hour, date.minute, date.second)   # zip dates from 1980
    output = Path(output)

    def add(fmu: zipfile.ZipFile, name: str, data: bytes, mode: int = 0o644):
        info = zipfile.ZipInfo(name, date_time=stamp)
        info.compress_type = zipfile.ZIP_DEFLATED
        info.external_attr = mode << 16
        fmu.writestr(info, data)

    descriptor, temporary = tempfile.mkstemp(prefix=f".{output.name}.", suffix=".tmp", dir=output.parent)
    os.close(descriptor)
    try:
        with zipfile.ZipFile(temporary, "w", zipfile.ZIP_DEFLATED) as fmu:
            add(fmu, "modelDescription.xml", model_description(description, token, date))
            add(fmu, "terminalsAndIcons/terminalsAndIcons.xml", terminals_and_icons(description))
            # Icon of the FMU (FMI 3.0 §2.4.10).
            add(fmu, "terminalsAndIcons/icon.png",
                resources.files(__package__).joinpath("icons").joinpath("icon.png").read_bytes())
            add(fmu, MANIFEST_PATH, manifest())
            add(fmu, f"resources/{CONFIG_FILENAME}", runtime_configuration(description, token))
            for license_file in sorted(resources.files(__package__).joinpath("licenses").iterdir(), key=str):
                add(fmu, f"{LICENSES_PATH}/{license_file.name}", license_file.read_bytes())
            for platform, library in binaries.items():
                extension = LIBRARY_EXTENSIONS[platform.rsplit("-", 1)[-1]]
                add(fmu, f"binaries/{platform}/{description.name}{extension}", Path(library).read_bytes(), 0o755)
        umask = os.umask(0)
        os.umask(umask)
        os.chmod(temporary, 0o666 & ~umask)         # as a file created by open(), not the 0600 of mkstemp
        os.replace(temporary, output)
    except BaseException:
        Path(temporary).unlink(missing_ok=True)
        raise
    return output
