"""Command line tool `fmu-bus`."""

import argparse
import sys
from pathlib import Path

from . import __version__
from .description import DescriptionError, load
from .generator import GeneratorError, generate

EXIT_OK = 0
EXIT_INVALID = 1        # invalid description, or the FMU cannot be written
EXIT_USAGE = 2          # invalid command line (argparse)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="fmu-bus",
        description="Generate an FMI-LS-BUS Bus Simulation FMU from a JSON description of the network.")
    parser.add_argument("description", type=Path, help="JSON description of the network")
    parser.add_argument("-o", "--output", type=Path,
                        help="FMU to write (default: <name>.fmu in the current directory)")
    parser.add_argument("--version", action="version", version=f"%(prog)s {__version__}")
    return parser


def main(argv=None) -> int:
    arguments = build_parser().parse_args(argv)
    try:
        description = load(arguments.description)
        output = arguments.output or Path(f"{description.name}.fmu")
        generate(description, output)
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
