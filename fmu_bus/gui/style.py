"""Style sheet of the window: the dark theme of the FMU Manipulation Toolbox.

The rules and the images of `images/` are copied from the FMU Manipulation Toolbox (fmu_manipulation_toolbox/gui/
style.py), Copyright (c) 2024-2026 Renault SAS, under the BSD 2-Clause License (fmu-manipulation-toolbox-LICENSE.txt).
"""

import os
from pathlib import Path

IMAGES = Path(__file__).parent / "images"

_FONT_SIZE_MAIN = "10pt" if os.name == "nt" else "12pt"
_FONT_TEXTBROWSER = "11pt \"Consolas\"" if os.name == "nt" else "14pt \"Courier New\""

_STYLE = """
    QWidget {{
        font: {font_size} "Verdana";
        background: #4b4e51;
        color: #b5bab9;
    }}
    QPushButton, QComboBox {{
        min-height: 30px;
        padding: 1px 1px 0.2em 0.2em;
        border: 1px solid #282830;
        border-radius: 5px;
        color: #dddddd;
    }}
    QComboBox {{
        padding-left: 6px;
    }}
    QPushButton {{
        min-width: 110px;
    }}
    QPushButton.small {{
        min-width: 30px;
        max-width: 30px;
    }}
    QPushButton:pressed {{
        border: 2px solid #282830;
    }}
    QPushButton.info {{
        background-color: #4e6749;
    }}
    QPushButton.info:hover {{
        background-color: #5f7850;
    }}
    QPushButton.modify {{
        background-color: #98763f;
    }}
    QPushButton.modify:hover {{
        background-color: #a9874f;
    }}
    QPushButton.removal {{
        background-color: #692e2e;
    }}
    QPushButton.removal:hover {{
        background-color: #7a3f3f;
    }}
    QPushButton.save {{
        background-color: #564967;
    }}
    QPushButton.save:hover {{
        background-color: #675a78;
    }}
    QPushButton.quit {{
        background-color: #4571a4;
    }}
    QPushButton.quit:hover {{
        background-color: #5682b5;
    }}
    QPushButton::disabled {{
        background-color: gray;
    }}
    QToolTip {{
        background-color: #282830;
        color: #dddddd;
        border: 1px solid #b5bab9;
        border-radius: 3px;
        padding: 3px 5px;
    }}
    QGroupBox {{
        font: bold;
        border: 1px solid #3a3a44;
        border-radius: 5px;
        margin-top: 1.2em;
        padding-top: 0.4em;
    }}
    QGroupBox::title {{
        subcontrol-origin: margin;
        left: 8px;
        padding: 0 4px;
        color: #dddddd;
    }}
    QTextBrowser {{
        font: {font_textbrowser};
        background-color: #282830;
        color: #b5bab9;
    }}
    QGraphicsView {{
        background-color: #282830;
    }}
    QCheckBox::indicator {{
        width: 32px;
        height: 32px;
    }}
    QCheckBox::indicator:checked {{
        image: url(images:checkbox-checked.png);
    }}
    QCheckBox::indicator:checked:hover {{
        image: url(images:checkbox-checked-hover.png);
    }}
    QCheckBox::indicator:checked:disabled {{
        image: url(images:checkbox-checked-disabled.png);
    }}
    QCheckBox::indicator:unchecked {{
        image: url(images:checkbox-unchecked.png);
    }}
    QCheckBox::indicator:unchecked:hover {{
        image: url(images:checkbox-unchecked-hover.png);
    }}
    QCheckBox::indicator:unchecked:disabled {{
        image: url(images:checkbox-unchecked-disabled.png);
    }}
    QLabel.caption {{
        color: #888888;
        font: bold;
    }}
    QLabel.info {{
        color: #999999;
    }}
    QTableView {{
        background-color: #282830;
        color: #b5bab9;
        gridline-color: #3a3a44;
        selection-background-color: #4571a4;
        selection-color: #ffffff;
        alternate-background-color: #35353d;
    }}
    QHeaderView::section {{
        background-color: #3a3a44;
        color: #dddddd;
        padding: 4px;
        border: 1px solid #282830;
    }}
    QLineEdit {{
        background-color: #282830;
        color: #b5bab9;
        border: 1px solid #3a3a44;
        border-radius: 3px;
        padding: 2px 4px;
    }}
    QLineEdit:focus {{
        border: 1px solid #4571a4;
    }}
    QLineEdit:disabled, QComboBox:disabled {{
        color: #6e6b6b;
    }}
    QLineEdit[invalid="true"], QComboBox[invalid="true"], QTableView[invalid="true"] {{
        border: 1px solid #F54927;
    }}
    QDialog {{
        background-color: #4b4e51;
    }}
"""

gui_style = _STYLE.format(font_size=_FONT_SIZE_MAIN, font_textbrowser=_FONT_TEXTBROWSER)

placeholder_color = "#505058"

log_color = {
    "INFO": "#b5bab9",
    "OK": "#7fbf6a",
    "WARNING": "#F7C61B",
    "ERROR": "#F54927",
}

# Schematic.
SCHEMATIC = {
    "background": "#282830",
    "bus": "#a9874f",
    "box": "#4571a4",
    "box_selected": "#5682b5",
    "box_border": "#b5bab9",
    "text": "#dddddd",
    "annotation": "#b5bab9",
    "error_input": "#F54927",
    # Invalid description: everything greyed.
    "invalid": "#8a8a8a",
    "invalid_box": "#3a3a44",
}
