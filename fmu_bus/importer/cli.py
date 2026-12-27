"""Command line tool `fmu-bus-import`: the description of fmu-bus of a cluster of a network database."""

import argparse
import json
import sys
from pathlib import Path

from .. import __version__
from ..description import identifier
from . import DatabaseError, clusters, description, select, write

EXIT_OK = 0
EXIT_INVALID = 1        # the database cannot be read, or gives no valid description
EXIT_USAGE = 2          # invalid command line (argparse)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="fmu-bus-import",
        description="Write the description of fmu-bus (JSON) of a network of a database: DBC, LDF, ARXML or FIBEX.")
    parser.add_argument("database", type=Path, help="network database (.dbc, .ldf, .arxml, FIBEX .xml)")
    parser.add_argument("-c", "--cluster", help="the cluster to import, when the database has several")
    parser.add_argument("-o", "--output", type=Path,
                        help="description to write (default: <cluster>.json in the current directory; - for the "
                             "standard output)")
    parser.add_argument("-l", "--list", action="store_true", help="list the clusters of the database, write nothing")
    parser.add_argument("--version", action="version", version=f"%(prog)s {__version__}")
    return parser


def main(argv=None) -> int:
    arguments = build_parser().parse_args(argv)
    try:
        found = clusters(arguments.database)
        if arguments.list:
            for cluster in found:
                print(f"{cluster.name}\t{cluster.bus}\t{len(cluster.nodes)} nodes: {', '.join(cluster.nodes)}")
            return EXIT_OK
        cluster = select(found, arguments.cluster)
        data = description(cluster, arguments.database.name)
        for warning in cluster.warnings:
            print(f"fmu-bus-import: warning: {warning}", file=sys.stderr)
        if arguments.output == Path("-"):
            sys.stdout.write(json.dumps(data, indent=2) + "\n")
            return EXIT_OK
        output = arguments.output or Path(f"{identifier(cluster.name)}.json")
        write(data, output)
    except (DatabaseError, OSError) as error:
        print(f"fmu-bus-import: {error}", file=sys.stderr)
        return EXIT_INVALID
    print(f"fmu-bus-import: '{output}' written: {cluster.bus} cluster {cluster.name}, {len(data['nodes'])} nodes.")
    return EXIT_OK


if __name__ == "__main__":
    sys.exit(main())
