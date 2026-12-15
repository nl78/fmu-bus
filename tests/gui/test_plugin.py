"""Plugin of the launcher of the FMU Manipulation Toolbox."""
import subprocess
import sys
from pathlib import Path

import pytest

from fmu_bus.gui import plugin

PYPROJECT = Path(__file__).resolve().parents[2] / "pyproject.toml"


def test_contract():
    assert plugin.label == "FMU Bus\nGenerator"
    assert plugin.icon.is_file()
    assert isinstance(plugin.description, str)
    assert callable(plugin.create_window)


def test_no_qt_at_load():
    """The launcher loads the plugin at its start: the module imports neither Qt nor the window."""
    code = ("import sys, fmu_bus.gui.plugin; "
            "print([m for m in sys.modules if m.startswith(('PySide6', 'fmu_bus.gui.window'))])")
    result = subprocess.run([sys.executable, "-c", code], capture_output=True, text=True, check=True,
                            cwd=Path(plugin.__file__).parents[2])
    assert result.stdout.strip() == "[]"


def test_entry_point():
    tomllib = pytest.importorskip("tomllib")
    project = tomllib.loads(PYPROJECT.read_text("utf-8"))["project"]
    assert project["entry-points"]["fmu_manipulation_toolbox.plugins"] == {"fmu-bus": "fmu_bus.gui.plugin"}


def test_create_window(request):
    pytest.importorskip("PySide6")
    pytest.importorskip("pytestqt")
    qtbot = request.getfixturevalue("qtbot")        # not an argument: no error without pytest-qt
    from fmu_bus.gui.window import MainWindow
    window = plugin.create_window()
    qtbot.addWidget(window)
    assert isinstance(window, MainWindow)
    assert not window.isVisible()
