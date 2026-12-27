import functools
import json
import zipfile
from pathlib import Path

import pytest

pytest.importorskip("PySide6")
pytest.importorskip("pytestqt")

from PySide6.QtCore import Qt                                   # noqa: E402
from PySide6.QtWidgets import QComboBox, QLineEdit, QMessageBox, QPushButton  # noqa: E402

from fmu_bus import generator                                   # noqa: E402
from fmu_bus.gui import window as window_module                 # noqa: E402
from fmu_bus.gui.app import build_parser                        # noqa: E402
from fmu_bus.gui.schematic import format_value                  # noqa: E402
from fmu_bus.gui.window import MainWindow                       # noqa: E402

DEMO = Path(__file__).resolve().parents[2] / "demo" / "buses"


def opened(qtbot, name: str) -> MainWindow:
    window = MainWindow()
    qtbot.addWidget(window)
    assert window.open_file(DEMO / name)
    return window


def type_text(widget: QLineEdit, text: str):
    widget.setText(text)
    widget.textEdited.emit(text)


def json_of(window: MainWindow) -> dict:
    return window_module.to_json(window.state)


@pytest.fixture(autouse=True)
def no_question(monkeypatch):
    """Closing a modified window discards it, unless a test answers otherwise."""
    monkeypatch.setattr(QMessageBox, "question", lambda *args: QMessageBox.StandardButton.Discard)


def test_open(qtbot):
    window = opened(qtbot, "can.json")
    assert window.state.name == "CanBus"                 # kept, not shown
    assert window.bus_combo.currentText() == "CAN"
    assert not window.network_combo.isEnabled()
    assert window.notifications_check.isChecked()
    assert list(window.parameter_widgets) == ["CAN_BAUDRATE", "CAN_FD_BAUDRATE", "CAN_XL_BAUDRATE", "STRICT"]
    assert window.parameter_widgets["CAN_BAUDRATE"].placeholderText() == "500000"
    assert window.nodes_table.rowCount() == 2
    assert window.generate_button.isEnabled()
    assert "Valid description" in window.status.text()
    assert window.windowTitle().endswith("can.json")
    assert "Opened" in window.log.toPlainText()


def test_invalid_max_size(qtbot):
    window = opened(qtbot, "can.json")
    type_text(window.max_size_edit, "big")
    assert not window.generate_button.isEnabled()
    assert window.max_size_edit.property("invalid")
    assert "maxSize: 'big' is not of type 'integer'" in window.status.text()
    assert window.windowTitle().endswith("can.json *")
    type_text(window.max_size_edit, "")
    assert window.generate_button.isEnabled()
    assert not window.max_size_edit.property("invalid")
    assert window.windowTitle().endswith("can.json")


def test_new_description_without_name(qtbot):
    window = MainWindow()
    qtbot.addWidget(window)
    assert "name" not in json_of(window)
    assert window.description.name == "Bus"
    assert window.generate_button.isEnabled()


def test_same_sizes(qtbot):
    window = opened(qtbot, "flexray.json")
    widgets = [widget for kind in (QPushButton, QComboBox, QLineEdit) for widget in window.findChildren(kind)]
    assert len({widget.height() for widget in widgets}) == 1
    assert len({button.width() for button in window.bottom_buttons}) == 1
    assert {button.width() for button in window.node_buttons} == {widgets[0].height()}
    assert [button.text() for button in window.bottom_buttons] == ["New", "Open…", "Import…", "Save", "Generate FMU…",
                                                                   "Exit"]
    window.bus_combo.setCurrentText("CAN")
    assert {widget.height() for widget in window.parameter_widgets.values()} == {widgets[0].height()}


def test_ideal_bus(qtbot):
    window = opened(qtbot, "can.json")
    window.bus_combo.setCurrentText("IDEAL")
    assert window.network_combo.isEnabled()
    assert not window.notifications_check.isEnabled()
    assert not window.notifications_check.isChecked()
    assert window.parameter_widgets == {}
    assert json_of(window)["busNotifications"] is False
    window.network_combo.setCurrentText("ETHERNET")
    assert list(window.parameter_widgets) == ["ETHERNET_PHY"]
    assert json_of(window)["network"] == "ETHERNET"
    window.bus_combo.setCurrentText("CAN")
    assert window.notifications_check.isChecked()
    assert "network" not in json_of(window)


def test_parameters(qtbot):
    window = opened(qtbot, "flexray.json")
    type_text(window.parameter_widgets["FLEXRAY_TSS"], "12")
    window.parameter_widgets["FLEXRAY_DELIVERY_ON_BOUNDARY"].setCurrentIndex(2)
    assert json_of(window)["parameters"] == {"FLEXRAY_TSS": 12, "FLEXRAY_DELIVERY_ON_BOUNDARY": False}
    type_text(window.parameter_widgets["FLEXRAY_TSS"], "-1")
    assert window.parameter_widgets["FLEXRAY_TSS"].property("invalid")
    assert not window.generate_button.isEnabled()
    window.bus_combo.setCurrentText("LIN")
    assert "parameters" not in json_of(window)
    window.bus_combo.setCurrentText("FLEXRAY")
    assert window.parameter_widgets["FLEXRAY_TSS"].text() == "-1"


def test_nodes(qtbot):
    window = opened(qtbot, "can.json")
    window.nodes_table.selectRow(0)
    window.add_node()
    assert [node.name for node in window.state.nodes] == ["Node1", "Node3", "Node2"]
    assert window.selected_node() == 1
    window.move_node(1)
    assert [node.name for node in window.state.nodes] == ["Node1", "Node2", "Node3"]
    window.nodes_table.item(2, 1).setText("64")
    assert json_of(window)["nodes"] == ["Node1", "Node2", {"name": "Node3", "maxSize": 64}]
    window.nodes_table.item(2, 0).setText("Node1")
    assert not window.generate_button.isEnabled()
    assert window.nodes_table.item(0, 0).foreground().color().name() == "#f54927"
    window.remove_node()
    assert [node.name for node in window.state.nodes] == ["Node1", "Node2"]
    assert window.generate_button.isEnabled()


def test_schematic(qtbot):
    window = opened(qtbot, "can.json")
    assert len(window.schematic.boxes) == 2
    window.schematic.node_clicked.emit(1)
    assert window.selected_node() == 1
    box = window.schematic.boxes[1]
    point = window.schematic.mapFromScene(box.sceneBoundingRect().center())
    window.nodes_table.selectRow(0)
    qtbot.mouseClick(window.schematic.viewport(), Qt.MouseButton.LeftButton, pos=point)
    assert window.selected_node() == 1


def test_schematic_at_one_to_one(qtbot):
    window = opened(qtbot, "can.json")
    window.show()
    for _ in range(20):
        window.add_node()
    assert window.schematic.transform().isIdentity()
    assert window.schematic.horizontalScrollBar().maximum() > 0


def test_format_value():
    assert format_value("CAN_BAUDRATE", "500000") == "500 kbit/s"
    assert format_value("FLEXRAY_BAUDRATE", "10000000") == "10 Mbit/s"
    assert format_value("LIN_BAUDRATE", "300") == "300 bit/s"
    assert format_value("FLEXRAY_TSS", "11") == "11 bits"
    assert format_value("ETHERNET_PHY", "100BASE-T1") == "100BASE-T1"
    assert format_value("CAN_BAUDRATE", "fast") == "fast"


def test_save(qtbot, tmp_path):
    window = opened(qtbot, "lin.json")
    type_text(window.max_size_edit, "64")
    assert window.is_modified()
    path = tmp_path / "Lin.json"
    assert window.save_file(path)
    assert not window.is_modified()
    assert window.windowTitle().endswith("Lin.json")
    assert json.loads(path.read_text("utf-8")) == {
        "name": "LinBus", "description": "LIN bus of the demo", "bus": "LIN", "maxSize": 64,
        "busNotifications": True, "nodes": ["Node1", "Node2"]}
    # Save always asks for the file.
    window.ask_save_path = lambda: tmp_path / "Other.json"
    assert window.save()
    assert window.path == tmp_path / "Other.json"
    window.ask_save_path = lambda: None
    type_text(window.max_size_edit, "32")
    assert not window.save()
    assert window.is_modified()


def test_open_with_warnings(qtbot, tmp_path):
    path = tmp_path / "Bus.json"
    path.write_text(json.dumps({"name": "Bus", "bus": "CAN", "color": "red", "nodes": ["A"]}))
    window = MainWindow()
    qtbot.addWidget(window)
    assert window.open_file(path)
    assert "color: unknown key, ignored. It is lost at the next save." in window.log.toPlainText()
    path.write_text("{")
    assert not window.open_file(path)
    assert "is not valid JSON" in window.log.toPlainText()
    assert window.path == tmp_path / "Bus.json"


def test_ask_discard(qtbot, monkeypatch, tmp_path):
    window = opened(qtbot, "can.json")
    type_text(window.description_edit, "Other")
    monkeypatch.setattr(QMessageBox, "question", lambda *args: QMessageBox.StandardButton.Cancel)
    window.new()
    assert window.state.description == "Other"
    monkeypatch.setattr(QMessageBox, "question", lambda *args: QMessageBox.StandardButton.Save)
    window.ask_save_path = lambda: tmp_path / "Other.json"
    window.new()
    assert json.loads((tmp_path / "Other.json").read_text())["description"] == "Other"
    assert window.state.description == ""
    assert window.path is None


@pytest.fixture
def binaries(tmp_path):
    directory = tmp_path / "resources" / "aarch64-darwin"
    directory.mkdir(parents=True)
    (directory / "fmu_bus.dylib").write_bytes(b"library")
    return tmp_path / "resources"


def test_generate(qtbot, monkeypatch, tmp_path, binaries):
    monkeypatch.setattr(window_module, "generate", functools.partial(generator.generate, binaries_directory=binaries))
    window = opened(qtbot, "ethernet.json")
    window.ask_fmu_path = lambda: tmp_path / "Ethernet.fmu"
    window.generate()
    with zipfile.ZipFile(tmp_path / "Ethernet.fmu") as fmu:
        assert "binaries/aarch64-darwin/EthernetBus.dylib" in fmu.namelist()
    assert "written: FMU 'EthernetBus', ETHERNET bus, 2 Bus Terminals." in window.log.toPlainText()
    assert tmp_path.as_uri() in window.log.toHtml()


def test_generate_named_after_the_file(qtbot, monkeypatch, tmp_path, binaries):
    monkeypatch.setattr(window_module, "generate", functools.partial(generator.generate, binaries_directory=binaries))
    window = MainWindow()
    qtbot.addWidget(window)
    window.ask_fmu_path = lambda: tmp_path / "my-can.fmu"
    window.generate()
    with zipfile.ZipFile(tmp_path / "my-can.fmu") as fmu:
        assert "binaries/aarch64-darwin/my_can.dylib" in fmu.namelist()
    assert "written: FMU 'my_can', CAN bus, 2 Bus Terminals." in window.log.toPlainText()


def test_generate_without_runtime(qtbot, monkeypatch, tmp_path):
    monkeypatch.setattr(window_module, "generate",
                        functools.partial(generator.generate, binaries_directory=tmp_path / "none"))
    window = opened(qtbot, "can.json")
    window.ask_fmu_path = lambda: tmp_path / "Can.fmu"
    window.generate()
    assert "fmu-bus: no runtime library in the package" in window.log.toPlainText()


def test_command_line():
    assert build_parser().parse_args(["bus.json"]).description == Path("bus.json")
    assert build_parser().parse_args([]).description is None


def test_icons_of_the_application():
    from fmu_bus.gui.style import IMAGES
    from PySide6.QtGui import QImage
    for name in ("icon-app.png", "icon-round.png"):
        image = QImage(str(IMAGES / name))
        assert (image.width(), image.height()) == (400, 400)
    corner = QImage(str(IMAGES / "icon-app.png")).pixelColor(10, 10)
    assert corner.alpha() == 0                      # the tile has a margin
    assert QImage(str(IMAGES / "icon-round.png")).pixelColor(200, 2).alpha() > 0      # the disk fills the image


IMPORTER_DATA = Path(__file__).resolve().parents[1] / "importer" / "data"


def test_import(qtbot, monkeypatch):
    """Import of a cluster of a database with several: asked for; the description is not saved yet."""
    pytest.importorskip("autosar_data")
    window = MainWindow()
    qtbot.addWidget(window)
    asked = []
    monkeypatch.setattr(window, "ask_cluster", lambda names: asked.append(names) or "Body")
    assert window.import_file(IMPORTER_DATA / "network.arxml")
    assert asked == [["Powertrain", "Body", "Chassis", "Backbone"]]
    assert window.bus_combo.currentText() == "LIN"
    assert [node.name for node in window.state.nodes] == ["Door", "Seat"]
    assert window.state.parameter("LIN_BAUDRATE") == "9600"
    assert window.is_modified() and window.path is None
    assert "Imported the LIN cluster Body" in window.log.toPlainText()

    assert window.import_file(IMPORTER_DATA / "network.arxml", "Backbone")
    assert "set ETHERNET_PHY to its PHY" in window.log.toPlainText()              # the warning of the import

    monkeypatch.setattr(window, "ask_cluster", lambda names: None)                # cancelled
    assert not window.import_file(IMPORTER_DATA / "network.arxml")
    assert window.bus_combo.currentText() == "ETHERNET"


def test_import_error(qtbot, tmp_path):
    window = MainWindow()
    qtbot.addWidget(window)
    path = tmp_path / "network.txt"
    path.write_text("")
    assert not window.import_file(path)
    assert "Cannot import" in window.log.toPlainText() and "unknown format of database" in window.log.toPlainText()
