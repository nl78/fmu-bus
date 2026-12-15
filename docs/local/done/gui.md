# Graphical user interface: `fmu-bus-gui`

## Goal

A PySide6 window to:

1. edit the JSON description of the network (every key of `description.schema.json`);
2. open and save that description;
3. generate the `.fmu`;
4. show a schematic of the bus, annotated with its configuration.

No MCP connection. Later, the window is also opened from the launcher of the FMU Manipulation Toolbox, as a plugin.

## Decisions

1. **Command**: `fmu-bus-gui [description.json]`, a `gui-scripts` entry point. `fmu-bus` stays a command line tool.
2. **Dependency**: PySide6 is an optional extra, `pip install fmu-bus[gui]`, with the bounds of the toolbox
   (`>= 6.8.0, < 6.10` below Python 3.12, `>= 6.8.0` above). The command line tool and the generator never import
   PySide6.
3. **Style**: the dark theme of the toolbox, copied into `fmu_bus/gui/style.py` (only the rules the window uses) with
   the images of its check boxes, set on the window itself (see the plugin below). No dependency on the toolbox. The copied files keep the BSD 2-Clause notice of
   the toolbox (Renault SAS), shipped in `fmu_bus/gui/fmu-manipulation-toolbox-LICENSE.txt` (not in
   `fmu_bus/licenses/`, whose files are embedded in every generated FMU).
4. **Window**: one window. Form on the left, schematic on the right, log below, buttons at the bottom (as in the
   toolbox): `New`, `Open…`, `Save`, `Save as…`, `Generate FMU…`, `Exit`.

   ```
   ┌─ fmu-bus — CanBus.json * ───────────────────────────────────────────────┐
   │ FMU                              │  schematic                           │
   │  Name, Description               │                                      │
   │ Bus                              │   ┌──────┐        ┌──────┐           │
   │  Type, Network (IDEAL only),     │   │Node1 │        │Node2 │           │
   │  Max size, [x] Bus notifications │   └Rx─Tx┘        └Rx─Tx┘           │
   │ Parameters (of the bus type)     │ ▶══╪═══════════════╪═════           │
   │ Nodes: table Name | Max size     │   CanBus · CAN · 500 kbit/s · …      │
   │        [+] [−] [↑] [↓]           │                                      │
   ├──────────────────────────────────┴──────────────────────────────────────┤
   │ log                                                                     │
   ├─────────────────────────────────────────────────────────────────────────┤
   │ [New] [Open…] [Save] [Save as…] [Generate FMU…]                  [Exit] │
   └─────────────────────────────────────────────────────────────────────────┘
   ```
5. **Parameters**: the fields follow the bus type (`BUS_TYPES[bus].parameters`). An empty field is not written; its
   default is shown as placeholder. Booleans are lists `default (<value>)`, `true`, `false` (the images
   of the theme have no partially checked state). The values
   typed for another bus type are kept during the session, so switching back restores them; only those of the
   current type are written. `Network` is enabled with `IDEAL` only; `ETHERNET_PHY` is shown with `IDEAL` only when the
   network is `ETHERNET`.
6. **Defaults of the parameters**: `buses.Parameter` gets a `default` field (the values of `docs/description.md`), so
   the placeholders and the schematic do not parse the descriptions.
7. **Nodes**: a table Name / Max size (empty: the default `maxSize`). Add (named `NodeN`, the first free N), remove,
   move up and down: the order gives the value references.
8. **JSON written**:
   - `busNotifications` is always written explicitly;
   - `description` is written when not empty, `network` with `IDEAL` only, `maxSize` when not empty;
   - `parameters` holds the filled fields of the current bus type only, and is left out when empty;
   - a node without `maxSize` is written as a string, as in `demo/buses`;
   - indentation of 2 spaces, keys in the order of the schema.
9. **Opening**: any JSON object is opened. The keys the form does not know (unknown keys, parameters of another bus
   type) are listed as warnings in the log, and are lost at the next save.
10. **Validation**: live, by `description.parse()` on the JSON the form would write. The errors are shown in the log
    (one line per error), the faulty field is framed in red, and `Generate FMU…` is disabled while the description
    is invalid. The status (valid / invalid, and the errors) is a line above the log, which keeps the history of the
    actions (opened, saved, generated, warnings).
11. **Modified state**: `*` in the title while the description differs from the saved file. `New`, `Open…`, `Exit` and
    closing the window ask to save, discard or cancel.
12. **Generation**: `Generate FMU…` asks the path of the FMU (default: `<name>.fmu` next to the JSON, or in the
    current directory if the description was never saved), calls `generator.generate()`, and writes the message of
    the command line tool in the log, with a link that opens the folder.
13. **Schematic**: a read-only `QGraphicsView`, redrawn at each change:
    - the bus as a horizontal line, with its name and type;
    - one box per Bus Terminal above the line, with its name, its `maxSize`, `Rx_Data` / `Tx_Data`;
    - under the line, the effective parameters (defaults included, bit rates in kbit/s / Mbit/s), the network of the
      ideal bus, and whether the bus notifications are sent;
    - the input `ErrorInjection` at the left end of the line, for the bus types that have it;
    - a click on a box selects its node in the table.

    With an invalid description, the schematic shows what the form holds, greyed.
14. **Language**: English, as the rest of fmu-bus.

## Plugin for the toolbox launcher

Contract implemented by the toolbox (branch `launcher-plugins`, its plan `launcher_plugins`):

- entry point group `fmu_manipulation_toolbox.plugins`; fmu-bus declares `fmu-bus = "fmu_bus.gui.plugin"` (a
  module);
- the module has `label` (`"FMU Bus\nGenerator"`), `icon` (`fmu_bus/icons/icon.png`), `description` and
  `create_window()` (a new `MainWindow`, not shown). It imports neither Qt nor the window at load: the launcher loads
  it at its start;
- the window sets its style sheet on itself, not on the application: the style sheet of the toolbox lacks some of
  its rules (group boxes, width of the buttons, disabled lists), so the window looks the same in `fmu-bus-gui` and in
  the launcher.

## Steps

### Step 1: packaging, style

- `pyproject.toml`: extra `gui`, `gui-scripts` entry `fmu-bus-gui = "fmu_bus.gui.app:main"`, package data
  `gui/images/*`.
- `fmu_bus/gui/style.py`, `fmu_bus/gui/images/` (check boxes), license of the toolbox in `fmu_bus/gui/`.
- `Parameter.default` in `buses.py`, with a test that compares them with `docs/description.md`.

Commit: `GUI: packaging (extra gui, fmu-bus-gui), style of the toolbox, defaults of the parameters`

### Step 2: model of the form

- `fmu_bus/gui/model.py`, without Qt: the state of the form, `from_json(dict) -> (state, warnings)`,
  `to_json(state) -> dict` (decision 8), `validate(state) -> Description | errors`.
- Tests in `tests/gui/test_model.py`: round trip of the files of `demo/buses`, explicit `busNotifications`,
  parameters of another bus type, unknown keys.

Commit: `GUI: model of the form, JSON written and read`

### Step 3: main window

- `fmu_bus/gui/window.py`: form, parameters, nodes, log, buttons, live validation, modified state, open / save.
- `fmu_bus/gui/app.py`: `QApplication`, style, `main()`.
- Tests with `pytest-qt` in `tests/gui/test_window.py`.

### Step 4: schematic

- `fmu_bus/gui/schematic.py` (decision 13), tests.

### Step 5: generation

- `Generate FMU…` (decision 12), tested with a fake runtime, as `tests/generator`.

Steps 3 to 5 in one commit (the window draws the schematic and generates):
`GUI: main window (form, nodes, validation, open and save), schematic of the bus, generation of the FMU`

### Step 6: plugin object

- `fmu_bus/gui/plugin.py` and the entry point; the style sheet set on the window; `tests/gui/test_plugin.py`.
- Checked with the launcher of the branch `launcher-plugins` of the toolbox: the tile opens the window.

Commit: `GUI: plugin for the launcher of the FMU Manipulation Toolbox`

### Step 7: user documentation

- `docs/gui.md` (with a screenshot), nav of `mkdocs.yml`, `README.md`, `docs/getting-started.md`.

Commit: `GUI: user documentation`
