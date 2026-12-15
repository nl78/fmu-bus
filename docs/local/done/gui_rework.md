# GUI rework: optional name, sizes, Save, icon, layout

## Goal

Changes asked after the first version of `fmu-bus-gui` (plan `done/gui.md`):

1. every push button, list (combo box) and text field has the same height, as in the toolbox;
2. `name` is no longer needed in the JSON description;
3. no `Save as…`: `Save` always asks for the file name, as in the toolbox;
4. icon of the application as in the toolbox: on macOS the square tile, smaller in its image; on Windows a disk;
5. the text of the schematic keeps its size, whatever the number of nodes;
6. the schematic on top, across the whole width; the configuration below it, in 2 columns.

## Decisions

1. **`name` optional** (user's choice). Without `name`, the `modelName` and `modelIdentifier` of the FMU come from the
   name of the FMU file (`CanBus.fmu` → `CanBus`), turned into a C identifier: every character other than a letter, a
   digit or `_` becomes `_`, and `_` is added before a leading digit (`2-can.fmu` → `_2_can`). A `name` given in the
   JSON wins, and is still checked against the pattern of the schema. The JSON files that have a `name` stay valid.
   - Schema: `name` leaves `required`.
   - `description.parse(data, default_name=None)`: the name is `data["name"]`, else `default_name`; neither is an
     error (`name: no name, and no FMU file to take it from.`).
   - Command line: the FMU file is `-o`, else `<name>.fmu` with a `name`, else `<stem of the JSON>.fmu`; the default
     name is the identifier of the stem of that FMU file.
2. **GUI without a Name field**. `Description` moves to the group `Bus` (the group `FMU` had nothing else). A `name` read from a JSON file is kept and
   written back (it gives the default name of the FMU file), but not shown. `Generate FMU…` takes the name from the
   FMU file chosen, when the description has none. The schematic shows the name when there is one, else the bus type
   only.
3. **Same heights** (user's choice: as the toolbox): the push buttons, lists and text fields of the window, including
   those of the parameters, get the height of a list (`sizeHint` of a `QComboBox` under the style, at least 30
   pixels). The buttons at the bottom have the same width (that of the widest); the 4 buttons of the nodes are
   squares of that height.
4. **Save**: one button `Save`, which always asks for the file, proposing the current one (or `<name or stem>.json`
   in the directory of the description). `Save as…` is removed. Asked by `New`, `Open…` or `Exit` on a modified
   description, `Save` asks for the file the same way.
5. **Icon of the application** (as `icon.png` and `icon-round.png` of the toolbox, 400 × 400 pixels):
   - macOS and Linux: `fmu_bus/gui/images/icon-app.png`, the tile of `fmu_bus/icons/icon.png` drawn at 85 % of the
     image (340 pixels, centered, transparent margin);
   - Windows: `fmu_bus/gui/images/icon-round.png`, a disk of the color of the tile on the whole image, with the glyph
     a little smaller so that it stays inside the disk; plus `SetCurrentProcessExplicitAppUserModelID`, as the toolbox,
     for the icon of the task bar;
   - drawn by `tools/make_icon.py`, which writes them with the other icons.

   The tile of the launcher of the toolbox keeps `fmu_bus/icons/icon.png`.
6. **Schematic at 1:1**: no more scaling down to fit; the view scrolls when the bus is wider or taller than it. The
   text of the boxes and of the annotations always has the size of the font of the window.
7. **Layout** (user's choice): from top to bottom, in a vertical splitter:
   - the schematic, across the whole width;
   - the configuration in 2 columns: on the left `Bus` and `Parameters`, scrolled when too high (never squeezed: the
     layout has the constraint `SetMinimumSize`), on the right `Nodes (Bus Terminals)`;
   - the status line and the log;

   then the buttons: `New`, `Open…`, `Save`, `Generate FMU…`, and `Exit` on the right.

## Steps

### Step 1: optional name

- Schema, `description.parse(data, default_name)`, `description.identifier(text)`, `load(path, default_name)`,
  command line.
- Tests: `tests/generator` (description, command line).

Commit: `Description: name optional, taken from the name of the FMU file`

### Step 2: GUI

- Model: `to_json` writes `name` only when the state has one; validation with a default name for the schematic and
  the status (the stem of the JSON file, else `Bus`); generation with the name from the FMU file.
- Window: layout (decision 7), no Name field (decision 2), same heights (decision 3), `Save` (decision 4).
- Schematic at 1:1 (decision 6).
- Tests: `tests/gui`.

Commit: `GUI: schematic on top, configuration in 2 columns, same heights, Save that asks for the file, no Name field`

### Step 3: icon of the application

- `tools/make_icon.py`: `icon-app.png`, `icon-round.png`; `app.py` (decision 5).

Commit: `GUI: icon of the application, as the toolbox (smaller tile on macOS, disk on Windows)`

### Step 4: user documentation

- `docs/description.md` (`name` optional), `docs/getting-started.md` (name of the FMU file), `docs/gui.md` (layout,
  Save, no Name field, screenshot), `README.md`.

Commit: `GUI rework: documentation`
