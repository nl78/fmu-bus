"""Command line tool `fmu-bus`."""

import argparse
import sys
from pathlib import Path

from . import __version__
from .description import DescriptionError, identifier, load
from .generator import (GeneratorError, generate, instantiation_token, runtime_binaries, runtime_configuration,
                        select_binaries)

EXIT_OK = 0
EXIT_INVALID = 1        # invalid description, or the FMU cannot be written
EXIT_USAGE = 2          # invalid command line (argparse)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="fmu-bus",
        description="Generate an FMI-LS-BUS Bus Simulation FMU from a JSON description of the network.")
    parser.add_argument("description", type=Path, help="JSON description of the network")
    parser.add_argument("-o", "--output", type=Path,
                        help="FMU to write (default, in the current directory: <name>.fmu when the description has a "
                             "name, else <description stem>.fmu). Without a name in the description, the name of the "
                             "FMU is the stem of this file, as a C identifier")
    parser.add_argument("--platform", action="append", metavar="PLATFORM",
                        help="FMI 3.0 platform tuple of the binaries to embed (e.g. x86_64-linux), repeatable; "
                             "default: every platform of the package")
    actions = parser.add_mutually_exclusive_group()
    actions.add_argument("--check", action="store_true",
                         help="check the description and the platforms, and write nothing")
    actions.add_argument("--dump-config", action="store_true",
                         help="print the configuration of the runtime (resources/fmu_bus.txt), and write nothing")
    parser.add_argument("--version", action="version", version=f"%(prog)s {__version__}")
    return parser


def main(argv=None) -> int:
    arguments = build_parser().parse_args(argv)
    try:
        output = arguments.output or Path(f"{arguments.description.stem}.fmu")
        description = load(arguments.description, identifier(output.stem))
        if arguments.output is None and description.name != identifier(output.stem):
            output = Path(f"{description.name}.fmu")      # the name given by the description
        if arguments.dump_config:
            sys.stdout.write(runtime_configuration(description, instantiation_token(description)).decode("utf-8"))
            return EXIT_OK
        if arguments.check:
            platforms = select_binaries(runtime_binaries(), arguments.platform)
            print(f"fmu-bus: '{arguments.description}' is valid: {description.bus.name} bus, "
                  f"{len(description.nodes)} Bus Terminals, FMU '{output}' for "
                  f"{', '.join(platforms) or 'no platform'}.")
            return EXIT_OK
        generate(description, output, platforms=arguments.platform)
    except DescriptionError as error:
        print(f"fmu-bus: invalid description '{arguments.description}':\n{error}", file=sys.stderr)
        return EXIT_INVALID
    except (GeneratorError, OSError) as error:
        print(f"fmu-bus: {error}", file=sys.stderr)
        return EXIT_INVALID
    print(f"fmu-bus: '{output}' written: {description.bus.name} bus, {len(description.nodes)} Bus Terminals.")
    return EXIT_OK


if __name__ == "__main__":
    sys.exit(main())
