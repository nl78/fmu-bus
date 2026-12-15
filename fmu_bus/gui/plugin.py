"""Plugin of the launcher of the FMU Manipulation Toolbox (`fmutoolbox`): its tile opens the window of fmu-bus.

Declared by the entry point `fmu-bus` of the group `fmu_manipulation_toolbox.plugins` (pyproject.toml). The launcher
loads this module at its start: Qt and the window are imported only when the tile is clicked. The window sets its
own style, the theme of the toolbox, as in fmu-bus-gui.
"""

from pathlib import Path

label = "FMU Bus\nGenerator"
icon = Path(__file__).resolve().parent.parent / "icons" / "icon.png"
description = "Generator of FMI-LS-BUS Bus Simulation FMUs (fmu-bus)"


def create_window():
    from .window import MainWindow
    return MainWindow()
