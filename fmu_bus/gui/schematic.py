"""Schematic of the bus: the Bus Terminals on the bus line, annotated with the configuration."""

from PySide6.QtCore import QPointF, QRectF, Qt, Signal
from PySide6.QtGui import QBrush, QColor, QFont, QPainter, QPainterPath, QPen, QPolygonF
from PySide6.QtWidgets import QGraphicsRectItem, QGraphicsScene, QGraphicsView

from ..buses import BUS_TYPES
from .model import FormState, default_max_size, parameter_values
from .style import SCHEMATIC

BOX_WIDTH = 150
BOX_HEIGHT = 64
BOX_SPACING = 40
BUS_Y = BOX_HEIGHT + 70         # y of the bus line
MARGIN = 120                    # length of the bus line before the first box (ErrorInjection) and after the last
ARROW = 6
NODE_INDEX = 0                  # data key of a box: index of its node


def format_value(name: str, text: str) -> str:
    """A parameter as shown on the schematic: bit rates in kbit/s or Mbit/s."""
    if name.endswith("BAUDRATE"):
        try:
            rate = float(text)
        except ValueError:
            return text
        for unit, scale in (("Mbit/s", 1e6), ("kbit/s", 1e3)):
            if rate >= scale:
                return f"{rate / scale:g} {unit}"
        return f"{rate:g} bit/s"
    if name.endswith(("TIMEOUT", "WINDOW", "TSS")):
        return f"{text} bits"
    return text


class SchematicView(QGraphicsView):
    """Read-only view of the bus. A click on a Bus Terminal emits `node_clicked` with the index of its node."""

    node_clicked = Signal(int)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setScene(QGraphicsScene(self))
        self.setRenderHint(QPainter.RenderHint.Antialiasing)
        self.setRenderHint(QPainter.RenderHint.TextAntialiasing)
        self.setBackgroundBrush(QColor(SCHEMATIC["background"]))
        self.setMinimumWidth(360)
        self.boxes = []

    # ── Drawing ──────────────────────────────────────────────────────────

    def show_state(self, state: FormState, valid: bool, selected: int = -1):
        scene = self.scene()
        scene.clear()
        self.boxes = []
        colors = dict(SCHEMATIC)
        if not valid:
            for key in ("bus", "text", "annotation", "error_input"):
                colors[key] = SCHEMATIC["invalid"]
            colors["box"] = colors["box_selected"] = SCHEMATIC["invalid_box"]

        fixed = QFont("Courier New")
        bold = QFont(self.font())
        bold.setBold(True)

        count = max(len(state.nodes), 1)
        bus_left = -MARGIN
        bus_right = count * BOX_WIDTH + (count - 1) * BOX_SPACING + MARGIN // 2
        scene.addLine(bus_left, BUS_Y, bus_right, BUS_Y, QPen(QColor(colors["bus"]), 5))

        max_size = default_max_size(state)
        for index, node in enumerate(state.nodes):
            x = index * (BOX_WIDTH + BOX_SPACING)
            color = colors["box_selected"] if index == selected else colors["box"]
            box = QGraphicsRectItem(QRectF(x, 0, BOX_WIDTH, BOX_HEIGHT))
            box.setBrush(QBrush(QColor(color)))
            box.setPen(QPen(QColor(colors["box_border"]), 3 if index == selected else 1))
            box.setData(NODE_INDEX, index)
            box.setCursor(Qt.CursorShape.PointingHandCursor)
            box.setToolTip(f"{node.name}.Rx_Data, {node.name}.Tx_Data")
            scene.addItem(box)
            self.boxes.append(box)
            self._text(node.name or "?", bold, colors["text"], x + BOX_WIDTH / 2, 8, box)
            size = node.max_size.strip() or str(max_size)
            self._text(f"maxSize {size} B", self.font(), colors["text"], x + BOX_WIDTH / 2, 34, box)
            # Tx_Data goes down to the bus, Rx_Data comes up from it.
            for offset, label, down in ((BOX_WIDTH * 0.3, "Tx", True), (BOX_WIDTH * 0.7, "Rx", False)):
                self._arrow(x + offset, BOX_HEIGHT, BUS_Y, down, colors["annotation"])
                self._text(label, self.font(), colors["annotation"], x + offset + 16, BOX_HEIGHT + 22)

        y = BUS_Y + 16
        if BUS_TYPES[state.bus].error_input:
            self._error_input(bus_left, colors["error_input"])
        title = f"{state.name or '?'} · {state.bus}"
        if state.bus == "IDEAL":
            title += f" ({state.network})"
        y = self._line(title, bold, colors["text"], 0, y)
        notifications = state.bus_notifications and BUS_TYPES[state.bus].notifications
        y = self._line("bus notifications " + ("sent" if notifications else "not sent"), self.font(),
                       colors["annotation"], 0, y)
        for name, text, is_default in parameter_values(state):
            line = f"{name:<30}{format_value(name, text)}" + ("   (default)" if is_default else "")
            y = self._line(line, fixed, colors["annotation"] if is_default else colors["text"], 0, y)

        scene.setSceneRect(scene.itemsBoundingRect().adjusted(-20, -20, 20, 20))
        self._fit()

    def _text(self, text, font, color, x, y, parent=None):
        """Text centered on x, its top at y."""
        item = self.scene().addSimpleText(text, font)
        item.setBrush(QColor(color))
        item.setPos(x - item.boundingRect().width() / 2, y)
        if parent is not None:
            item.setParentItem(parent)
            item.setAcceptedMouseButtons(Qt.MouseButton.NoButton)
        return item

    def _line(self, text, font, color, x, y) -> float:
        """Text with its left at x, its top at y; returns the y of the next line."""
        item = self.scene().addSimpleText(text, font)
        item.setBrush(QColor(color))
        item.setPos(x, y)
        return y + item.boundingRect().height() + 2

    def _arrow(self, x, top, bottom, down, color):
        pen = QPen(QColor(color), 2)
        self.scene().addLine(x, top, x, bottom, pen)
        tip = bottom if down else top
        side = -ARROW if down else ARROW
        head = QPolygonF([QPointF(x, tip), QPointF(x - ARROW, tip + side * 1.5), QPointF(x + ARROW, tip + side * 1.5)])
        self.scene().addPolygon(head, pen, QBrush(QColor(color)))

    def _error_input(self, x, color):
        """The input ErrorInjection: an arrow into the left end of the bus."""
        pen = QPen(QColor(color), 2)
        path = QPainterPath(QPointF(x, BUS_Y - 50))
        path.lineTo(x, BUS_Y - 8)
        self.scene().addPath(path, pen)
        head = QPolygonF([QPointF(x, BUS_Y - 3), QPointF(x - ARROW, BUS_Y - 12), QPointF(x + ARROW, BUS_Y - 12)])
        self.scene().addPolygon(head, pen, QBrush(QColor(color)))
        self._text("ErrorInjection", self.font(), color, x, BUS_Y - 72)

    # ── View ─────────────────────────────────────────────────────────────

    def _fit(self):
        """1:1 when the schematic fits in the view, else scaled down to fit."""
        self.resetTransform()
        rect = self.sceneRect()
        viewport = self.viewport().rect()
        if rect.width() > viewport.width() or rect.height() > viewport.height():
            self.fitInView(rect, Qt.AspectRatioMode.KeepAspectRatio)

    def resizeEvent(self, event):
        super().resizeEvent(event)
        self._fit()

    def mousePressEvent(self, event):
        for item in self.items(event.position().toPoint()):
            index = item.data(NODE_INDEX)
            if index is not None:
                self.node_clicked.emit(index)
                return
        super().mousePressEvent(event)
