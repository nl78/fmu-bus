"""Main window of `fmu-bus-gui`: the form of the description, the schematic, the log and the buttons."""

import html
import json
from pathlib import Path

from PySide6.QtCore import QDir, Qt, QUrl
from PySide6.QtGui import QColor, QDesktopServices
from PySide6.QtWidgets import (QAbstractItemView, QCheckBox, QComboBox, QFileDialog, QFormLayout, QGroupBox,
                               QHBoxLayout, QHeaderView, QInputDialog, QLabel, QLayout, QLineEdit, QMessageBox,
                               QPushButton,
                               QScrollArea, QSplitter, QTableWidget, QTableWidgetItem, QTextBrowser, QVBoxLayout,
                               QWidget)

from .. import __version__
from ..buses import BUS_TYPES
from ..description import DEFAULT_MAX_SIZE, DescriptionError, identifier
from ..generator import GeneratorError, generate
from ..importer import DatabaseError, clusters, description, select
from .model import (BUS_NAMES, DEFAULT_NAME, NETWORK_NAMES, FormState, NodeState, default_text, error_fields,
                    from_json, to_json, validate)
from .schematic import SchematicView
from .style import IMAGES, gui_style, log_color

DEFAULT_LABEL = "default"


def _button(label: str, kind: str, slot) -> QPushButton:
    button = QPushButton(label)
    button.setProperty("class", kind)
    button.setCursor(Qt.CursorShape.PointingHandCursor)
    button.clicked.connect(slot)
    return button


def _set_invalid(widget: QWidget, invalid: bool):
    if bool(widget.property("invalid")) != invalid:
        widget.setProperty("invalid", invalid)
        widget.style().unpolish(widget)
        widget.style().polish(widget)


class MainWindow(QWidget):
    """Editor of a JSON description of the network, and generator of its FMU."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setObjectName("fmu_bus_window")
        self.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        # The style is set on the window, not on the application: the same in fmu-bus-gui and in the launcher of the
        # toolbox, whose style sheet lacks some of its rules.
        if str(IMAGES) not in QDir.searchPaths("images"):
            QDir.addSearchPath("images", str(IMAGES))
        self.setStyleSheet(gui_style)
        self.resize(1300, 960)
        self.state = FormState()
        self.path = None                    # JSON file of the description
        self.saved = to_json(self.state)    # JSON of the last save, to know whether the form is modified
        self.description = None            # parsed description when the form is valid
        self.errors = []
        self._updating = False              # the widgets are being filled from the state
        self.parameter_widgets = {}

        root = QVBoxLayout(self)
        vertical = QSplitter(Qt.Orientation.Vertical)
        self.schematic = SchematicView()
        vertical.addWidget(self.schematic)
        vertical.addWidget(self._configuration())
        self.schematic.node_clicked.connect(self.nodes_table.selectRow)

        bottom = QWidget()
        bottom_layout = QVBoxLayout(bottom)
        bottom_layout.setContentsMargins(0, 0, 0, 0)
        self.status = QLabel()
        self.status.setWordWrap(True)
        self.status.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        bottom_layout.addWidget(self.status)
        self.log = QTextBrowser()
        self.log.setMinimumHeight(60)
        self.log.setOpenLinks(False)
        self.log.anchorClicked.connect(QDesktopServices.openUrl)
        bottom_layout.addWidget(self.log)
        vertical.addWidget(bottom)
        vertical.setStretchFactor(0, 1)
        vertical.setSizes([315, 470, 95])
        root.addWidget(vertical)

        buttons = QHBoxLayout()
        self.bottom_buttons = [_button("New", "info", self.new), _button("Open…", "info", self.open),
                               _button("Import…", "info", self.import_database), _button("Save", "save", self.save)]
        self.generate_button = _button("Generate FMU…", "modify", self.generate)
        self.bottom_buttons.append(self.generate_button)
        for button in self.bottom_buttons:
            buttons.addWidget(button)
        buttons.addStretch()
        self.bottom_buttons.append(_button("Exit", "quit", self.close))
        buttons.addWidget(self.bottom_buttons[-1])
        root.addLayout(buttons)

        self._same_sizes()
        self._fill()

    # ── Form ─────────────────────────────────────────────────────────────

    def _configuration(self) -> QWidget:
        """The configuration in 2 columns: FMU, Bus and Parameters on the left, Nodes on the right."""
        form = QWidget()
        layout = QVBoxLayout(form)
        layout.setSizeConstraint(QLayout.SizeConstraint.SetMinimumSize)     # scrolled, never squeezed

        bus = QGroupBox("Bus")
        bus_layout = self._form_layout(bus)
        self.description_edit = QLineEdit()
        self.description_edit.setToolTip("Description of the FMU (optional). The name of the FMU is the one of its "
                                         "file.")
        self.description_edit.textEdited.connect(lambda text: self._set("description", text))
        bus_layout.addRow("Description", self.description_edit)
        self.bus_combo = QComboBox()
        self.bus_combo.addItems(BUS_NAMES)
        self.bus_combo.setToolTip("Bus type, i.e. the engine of the Bus Simulation.")
        self.bus_combo.currentTextChanged.connect(self._bus_changed)
        bus_layout.addRow("Type", self.bus_combo)
        self.network_combo = QComboBox()
        self.network_combo.addItems(NETWORK_NAMES)
        self.network_combo.setToolTip("With the IDEAL bus only: the network that gives the MIME type of the "
                                      "Bus Terminals.")
        self.network_combo.currentTextChanged.connect(self._network_changed)
        bus_layout.addRow("Network", self.network_combo)
        self.max_size_edit = QLineEdit()
        self.max_size_edit.setPlaceholderText(str(DEFAULT_MAX_SIZE))
        self.max_size_edit.setToolTip("Default maxSize of the Rx_Data and Tx_Data of each Bus Terminal, in bytes.")
        self.max_size_edit.textEdited.connect(lambda text: self._set("max_size", text))
        bus_layout.addRow("Max size (bytes)", self.max_size_edit)
        self.notifications_check = QCheckBox("Bus notifications")
        self.notifications_check.setToolTip("The bus sends the bus notifications (Confirm, Bus Error, "
                                            "Arbitration Lost). The IDEAL bus sends none.")
        self.notifications_check.toggled.connect(lambda checked: self._set("bus_notifications", checked))
        bus_layout.addRow("", self.notifications_check)
        layout.addWidget(bus)

        self.parameters_box = QGroupBox("Parameters")
        self.parameters_layout = self._form_layout(self.parameters_box)
        layout.addWidget(self.parameters_box)
        layout.addStretch()

        scroll = QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setWidget(form)

        nodes = QGroupBox("Nodes (Bus Terminals)")
        nodes_layout = QHBoxLayout(nodes)
        self.nodes_table = QTableWidget(0, 2)
        self.nodes_table.setHorizontalHeaderLabels(["Name", "Max size"])
        self.nodes_table.horizontalHeader().setSectionResizeMode(0, QHeaderView.ResizeMode.Stretch)
        self.nodes_table.verticalHeader().setVisible(False)
        self.nodes_table.setAlternatingRowColors(True)
        self.nodes_table.setSelectionBehavior(QAbstractItemView.SelectionBehavior.SelectRows)
        self.nodes_table.setSelectionMode(QAbstractItemView.SelectionMode.SingleSelection)
        self.nodes_table.itemChanged.connect(self._node_edited)
        self.nodes_table.itemSelectionChanged.connect(self._draw)
        nodes_layout.addWidget(self.nodes_table)
        node_buttons = QVBoxLayout()
        self.node_buttons = []
        for label, kind, slot, tip in (("+", "info", self.add_node, "Add a Bus Terminal"),
                                       ("−", "removal", self.remove_node, "Remove the selected Bus Terminal"),
                                       ("↑", "modify", lambda: self.move_node(-1), "Move up"),
                                       ("↓", "modify", lambda: self.move_node(1), "Move down")):
            button = _button(label, kind, slot)
            button.setProperty("class", f"{kind} small")
            button.setToolTip(tip)
            node_buttons.addWidget(button)
            self.node_buttons.append(button)
        node_buttons.addStretch()
        nodes_layout.addLayout(node_buttons)

        columns = QSplitter(Qt.Orientation.Horizontal)
        columns.addWidget(scroll)
        columns.addWidget(nodes)
        columns.setSizes([650, 650])
        return columns

    def _height(self) -> int:
        """The height of the push buttons, lists and text fields: that of a list under the style, 30 at least."""
        self.bus_combo.ensurePolished()
        return max(30, self.bus_combo.sizeHint().height())

    def _same_sizes(self, widgets=None):
        """Same height for the push buttons, lists and text fields (all of them, or `widgets`); the buttons at the
        bottom have the same width, the buttons of the nodes are squares."""
        height = self._height()
        if widgets is None:
            widgets = [widget for kind in (QPushButton, QComboBox, QLineEdit) for widget in self.findChildren(kind)]
            width = max(button.sizeHint().width() for button in self.bottom_buttons)
            for button in self.bottom_buttons:
                button.setFixedWidth(width)
            for button in self.node_buttons:
                button.setFixedWidth(height)
        for widget in widgets:
            widget.setFixedHeight(height)

    @staticmethod
    def _form_layout(box: QGroupBox) -> QFormLayout:
        layout = QFormLayout(box)
        layout.setVerticalSpacing(8)
        return layout

    def _fill(self):
        """Fill every widget from the state."""
        self._updating = True
        state = self.state
        self.description_edit.setText(state.description)
        self.bus_combo.setCurrentText(state.bus)
        self.network_combo.setCurrentText(state.network)
        self.max_size_edit.setText(state.max_size)
        self._fill_bus()
        self._fill_nodes()
        self._updating = False
        self._refresh()

    def _fill_bus(self):
        """The widgets that depend on the bus type: network, notifications, parameters."""
        state = self.state
        updating, self._updating = self._updating, True
        ideal = state.bus == "IDEAL"
        self.network_combo.setEnabled(ideal)
        notifications = BUS_TYPES[state.bus].notifications
        self.notifications_check.setEnabled(notifications)
        self.notifications_check.setChecked(state.bus_notifications and notifications)

        while self.parameters_layout.rowCount():
            self.parameters_layout.removeRow(0)
        self.parameter_widgets = {}
        for name in state.shown_parameters():
            spec = BUS_TYPES[state.bus].parameters[name]
            if spec.type is bool:
                widget = QComboBox()
                widget.addItems([f"{DEFAULT_LABEL} ({default_text(state.bus, name)})", "true", "false"])
                widget.setCurrentIndex({"true": 1, "false": 2}.get(state.parameter(name), 0))
                widget.currentIndexChanged.connect(
                    lambda index, name=name: self._set_parameter(name, ["", "true", "false"][index]))
            else:
                widget = QLineEdit(state.parameter(name))
                widget.setPlaceholderText(default_text(state.bus, name))
                widget.textEdited.connect(lambda text, name=name: self._set_parameter(name, text))
            widget.setToolTip(spec.description)
            label = QLabel(name)
            label.setToolTip(spec.description)
            self.parameters_layout.addRow(label, widget)
            self.parameter_widgets[name] = widget
        self._same_sizes(self.parameter_widgets.values())
        self.parameters_box.setTitle(f"Parameters ({state.bus})")
        self.parameters_box.setVisible(bool(self.parameter_widgets))
        self._updating = updating

    def _fill_nodes(self, selected: int = -1):
        updating, self._updating = self._updating, True
        self.nodes_table.setRowCount(len(self.state.nodes))
        for row, node in enumerate(self.state.nodes):
            self.nodes_table.setItem(row, 0, QTableWidgetItem(node.name))
            size = QTableWidgetItem(node.max_size)
            size.setToolTip("Empty: the max size of the bus.")
            self.nodes_table.setItem(row, 1, size)
        if 0 <= selected < len(self.state.nodes):
            self.nodes_table.selectRow(selected)
        self._updating = updating

    # ── Changes of the form ──────────────────────────────────────────────

    def _set(self, attribute: str, value):
        if self._updating:
            return
        setattr(self.state, attribute, value)
        self._refresh()

    def _set_parameter(self, name: str, text: str):
        if self._updating:
            return
        self.state.set_parameter(name, text)
        self._refresh()

    def _bus_changed(self, bus: str):
        if self._updating:
            return
        self.state.bus = bus
        self._fill_bus()
        self._refresh()

    def _network_changed(self, network: str):
        if self._updating:
            return
        self.state.network = network
        self._fill_bus()
        self._refresh()

    def _node_edited(self, item: QTableWidgetItem):
        if self._updating:
            return
        node = self.state.nodes[item.row()]
        if item.column() == 0:
            node.name = item.text().strip()
        else:
            node.max_size = item.text().strip()
        self._refresh()

    def selected_node(self) -> int:
        rows = self.nodes_table.selectionModel().selectedRows()
        return rows[0].row() if rows else -1

    def add_node(self):
        row = self.selected_node() + 1 or len(self.state.nodes)
        self.state.nodes.insert(row, NodeState(self.state.free_node_name()))
        self._fill_nodes(row)
        self._refresh()

    def remove_node(self):
        row = self.selected_node()
        if row < 0:
            return
        del self.state.nodes[row]
        self._fill_nodes(min(row, len(self.state.nodes) - 1))
        self._refresh()

    def move_node(self, step: int):
        row = self.selected_node()
        target = row + step
        if row < 0 or not 0 <= target < len(self.state.nodes):
            return
        nodes = self.state.nodes
        nodes[row], nodes[target] = nodes[target], nodes[row]
        self._fill_nodes(target)
        self._refresh()

    # ── Validation, title, schematic ─────────────────────────────────────

    def is_modified(self) -> bool:
        return to_json(self.state) != self.saved

    def _refresh(self):
        self.description, self.errors = validate(self.state, self.default_name())
        fields = error_fields(self.errors)
        _set_invalid(self.description_edit, "description" in fields)
        _set_invalid(self.bus_combo, "bus" in fields)
        _set_invalid(self.network_combo, "network" in fields)
        _set_invalid(self.max_size_edit, "maxSize" in fields)
        for name, widget in self.parameter_widgets.items():
            _set_invalid(widget, f"parameters/{name}" in fields)
        _set_invalid(self.nodes_table, "nodes" in fields)
        # Rows of the nodes named by an error, and of the duplicate names (reported on 'nodes' as a whole).
        names = [node.name for node in self.state.nodes]
        updating, self._updating = self._updating, True
        for row in range(self.nodes_table.rowCount()):
            invalid = f"nodes/{row}" in fields or names.count(names[row]) > 1
            for column in range(2):
                item = self.nodes_table.item(row, column)
                if item is not None:
                    item.setForeground(QColor(log_color["ERROR" if invalid else "INFO"]))
        self._updating = updating

        if self.errors:
            lines = "<br>".join(html.escape(error, quote=False) for error in self.errors)
            self.status.setText(f'<span style="color:{log_color["ERROR"]}">✖ Invalid description:<br>{lines}</span>')
        else:
            self.status.setText(f'<span style="color:{log_color["OK"]}">✔ Valid description: '
                                f'{self.description.bus.name} bus, {len(self.description.nodes)} Bus Terminals.</span>')
        self.generate_button.setEnabled(self.description is not None)

        name = self.path.name if self.path else "untitled"
        self.setWindowTitle(f"fmu-bus {__version__} — {name}{' *' if self.is_modified() else ''}")
        self._draw()

    def _draw(self):
        self.schematic.show_state(self.state, self.description is not None, self.selected_node())

    # ── Log ──────────────────────────────────────────────────────────────

    def message(self, text: str, level: str = "INFO", link: Path | None = None):
        line = f'<span style="color:{log_color[level]}">{html.escape(text, quote=False)}</span>'
        if link is not None:
            url = QUrl.fromLocalFile(str(link)).toString()
            line += f' <a href="{url}" style="color:#5682b5">{html.escape(str(link))}</a>'
        self.log.append(line)

    # ── Files ────────────────────────────────────────────────────────────

    def ask_discard(self) -> bool:
        """True when the modifications may be lost: saved, or discarded by the user."""
        if not self.is_modified():
            return True
        answer = QMessageBox.question(
            self, "fmu-bus", "The description is modified. Save it?",
            QMessageBox.StandardButton.Save | QMessageBox.StandardButton.Discard | QMessageBox.StandardButton.Cancel,
            QMessageBox.StandardButton.Save)
        if answer == QMessageBox.StandardButton.Save:
            return self.save()
        return answer == QMessageBox.StandardButton.Discard

    def ask_open_path(self) -> Path | None:
        path, _ = QFileDialog.getOpenFileName(self, "Open a description", str(self._directory()),
                                              "JSON description (*.json);;All files (*)")
        return Path(path) if path else None

    def ask_import_path(self) -> Path | None:
        path, _ = QFileDialog.getOpenFileName(self, "Import a network database", str(self._directory()),
                                              "Network database (*.dbc *.ldf *.arxml *.xml);;All files (*)")
        return Path(path) if path else None

    def ask_cluster(self, names: list) -> str | None:
        name, accepted = QInputDialog.getItem(self, "Import a network database",
                                              "The database has several clusters. Cluster to import:", names, 0,
                                              False)
        return name if accepted else None

    def ask_save_path(self) -> Path | None:
        start = self.path or self._directory() / f"{self.state.name or DEFAULT_NAME}.json"
        path, _ = QFileDialog.getSaveFileName(self, "Save the description", str(start), "JSON description (*.json)")
        return Path(path) if path else None

    def ask_fmu_path(self) -> Path | None:
        stem = self.state.name or (self.path.stem if self.path else DEFAULT_NAME)
        path, _ = QFileDialog.getSaveFileName(self, "Generate the FMU", str(self._directory() / f"{stem}.fmu"),
                                              "FMU (*.fmu)")
        return Path(path) if path else None

    def _directory(self) -> Path:
        return self.path.parent if self.path else Path.cwd()

    def default_name(self) -> str:
        """The name of the FMU checked while it has no file: the one the FMU file proposed would give."""
        return identifier(self.path.stem) if self.path else DEFAULT_NAME

    def new(self):
        if not self.ask_discard():
            return
        self.state = FormState()
        self.path = None
        self.saved = to_json(self.state)
        self._fill()
        self.message("New description.")

    def open(self):
        if not self.ask_discard():
            return
        path = self.ask_open_path()
        if path is not None:
            self.open_file(path)

    def open_file(self, path: Path) -> bool:
        path = Path(path)
        try:
            state, warnings = from_json(json.loads(path.read_text("utf-8")))
        except OSError as error:
            self.message(f"Cannot read '{path}': {error.strerror}.", "ERROR")
            return False
        except json.JSONDecodeError as error:
            self.message(f"'{path}' is not valid JSON: {error}.", "ERROR")
            return False
        except DescriptionError as error:
            self.message(f"'{path}': {error}", "ERROR")
            return False
        self.state = state
        self.path = path
        self.saved = to_json(state)
        self._fill()
        self.message(f"Opened '{path}'.")
        for warning in warnings:
            self.message(f"{warning} It is lost at the next save.", "WARNING")
        return True

    def import_database(self):
        if not self.ask_discard():
            return
        path = self.ask_import_path()
        if path is not None:
            self.import_file(path)

    def import_file(self, path: Path, cluster: str | None = None) -> bool:
        """The description of a cluster of a network database, asked for when the database has several. It is not
        saved: the next Save asks for its file."""
        path = Path(path)
        try:
            found = clusters(path)
            if cluster is None and len(found) > 1:
                cluster = self.ask_cluster([item.name for item in found])
                if cluster is None:
                    return False
            selected = select(found, cluster)
            state, _ = from_json(description(selected, path.name))
        except (DatabaseError, OSError) as error:
            self.message(f"Cannot import '{path}': {error}", "ERROR")
            return False
        self.state = state
        self.path = None
        self.saved = to_json(FormState())               # modified: not saved yet
        self._fill()
        self.message(f"Imported the {selected.bus} cluster {selected.name} of '{path}'.")
        for warning in selected.warnings:
            self.message(warning, "WARNING")
        return True

    def save(self) -> bool:
        """Save the description, always asking for the file (the current one proposed)."""
        path = self.ask_save_path()
        return path is not None and self.save_file(path)

    def save_file(self, path: Path) -> bool:
        path = Path(path)
        data = to_json(self.state)
        try:
            path.write_text(json.dumps(data, indent=2) + "\n", "utf-8")
        except OSError as error:
            self.message(f"Cannot write '{path}': {error.strerror}.", "ERROR")
            return False
        self.path = path
        self.saved = data
        self._refresh()
        self.message(f"Saved '{path}'.")
        return True

    def generate(self):
        if self.description is None:
            return
        path = self.ask_fmu_path()
        if path is None:
            return
        # Without a name in the description, the FMU is named after its file.
        description, _ = validate(self.state, identifier(path.stem))
        try:
            generate(description, path)
        except (GeneratorError, OSError) as error:
            self.message(f"fmu-bus: {error}", "ERROR")
            return
        self.message(f"'{path}' written: FMU '{description.name}', {description.bus.name} bus, "
                     f"{len(description.nodes)} Bus Terminals. Folder:", "OK", link=path.parent)

    def closeEvent(self, event):
        if self.ask_discard():
            event.accept()
        else:
            event.ignore()
