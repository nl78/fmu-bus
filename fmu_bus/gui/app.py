"""Command `fmu-bus-gui`: the window of fmu-bus in its own application."""

import argparse
import sys
from importlib import resources
from pathlib import Path

from PySide6.QtGui import QIcon
from PySide6.QtWidgets import QApplication

from .. import __version__
from .window import MainWindow


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="fmu-bus-gui",
                                     description="Edit the JSON description of a network and generate its FMU.")
    parser.add_argument("description", type=Path, nargs="?", help="JSON description of the network to open")
    parser.add_argument("--version", action="version", version=f"%(prog)s {__version__}")
    return parser


def application(argv: list) -> QApplication:
    """The application of the window, which sets its style itself (window.py)."""
    app = QApplication(argv)
    app.setWindowIcon(QIcon(str(resources.files("fmu_bus").joinpath("icons", "icon.png"))))
    return app


def main(argv=None) -> int:
    arguments = build_parser().parse_args(argv)
    app = application(sys.argv[:1])
    window = MainWindow()
    window.show()
    if arguments.description is not None:
        window.open_file(arguments.description)
    return app.exec()


if __name__ == "__main__":
    sys.exit(main())
