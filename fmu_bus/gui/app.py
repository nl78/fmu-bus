"""Command `fmu-bus-gui`: the window of fmu-bus in its own application, with the style of the toolbox."""

import argparse
import sys
from importlib import resources
from pathlib import Path

from PySide6.QtCore import QDir
from PySide6.QtGui import QIcon
from PySide6.QtWidgets import QApplication

from .. import __version__
from .style import IMAGES, gui_style
from .window import MainWindow


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="fmu-bus-gui",
                                     description="Edit the JSON description of a network and generate its FMU.")
    parser.add_argument("description", type=Path, nargs="?", help="JSON description of the network to open")
    parser.add_argument("--version", action="version", version=f"%(prog)s {__version__}")
    return parser


def application(argv: list) -> QApplication:
    """The application with the style of the window (the toolbox sets its own when it hosts the window)."""
    app = QApplication(argv)
    QDir.addSearchPath("images", str(IMAGES))
    app.setStyleSheet(gui_style)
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
