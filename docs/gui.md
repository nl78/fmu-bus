# Graphical interface

`fmu-bus-gui` edits the [description of the network](description.md), saves it as JSON and generates the FMU. The
window shows, from top to bottom, the schematic of the bus with its Bus Terminals and its configuration, the form in
two columns (the bus and its parameters on the left, the nodes on the right), the log, and the buttons.

![fmu-bus-gui](assets/gui.png)

## Install and start

The interface needs PySide6, installed by the extra `gui`:

```
pip install 'fmu-bus[gui]'
fmu-bus-gui [description.json]
```

## In the launcher of the FMU Manipulation Toolbox

When fmu-bus is installed with the extra `gui` next to the
[FMU Manipulation Toolbox](https://github.com/grouperenault/fmu_manipulation_toolbox), its launcher `fmutoolbox` shows
the tile **FMU Bus Generator**, which opens the same window. fmu-bus declares it as a plugin of the launcher (entry
point `fmu-bus` of the group `fmu_manipulation_toolbox.plugins`).

## Form

| Group | Fields |
|---|---|
| Bus | `Description` of the FMU; `Type`; `Network`, enabled with the `IDEAL` bus only; `Max size` of the Bus Terminals, in bytes; `Bus notifications`, disabled with the `IDEAL` bus, which sends none. |
| Parameters | The parameters of the bus type. An empty field keeps the default of the runtime, shown in grey. A boolean parameter is a list: `default (<value>)`, `true` or `false`. |
| Nodes | One row per Bus Terminal: its name, and its `Max size` (empty: the one of the bus). `+` adds a node after the selected one, `−` removes the selected one, `↑` and `↓` move it: the order gives the value references. |

The form has no name: the FMU is named after its file (see `Generate FMU…` below). A `name` read from a JSON file is
kept and saved again.

The values typed for the parameters of a bus type are kept when the type changes, so switching back restores them;
only those of the current type are saved.

The description is checked at each change. The line above the log tells whether it is valid, or lists its errors;
the faulty fields are framed in red, the faulty nodes written in red. `Generate FMU…` is enabled when the description
is valid.

## Schematic

The schematic is redrawn at each change, greyed while the description is invalid. It keeps its size, whatever the
number of nodes: the view scrolls when the bus is wider than it.

- one box per Bus Terminal, with its `maxSize`, and its `Tx_Data` and `Rx_Data` to and from the bus;
- the input `ErrorInjection`, for the bus types that have it (all but `IDEAL`);
- under the bus: its type, after its name when the description has one (and its network for the `IDEAL` bus), whether it sends the bus notifications,
  and every parameter with its value, the defaults marked `(default)`.

A click on a box selects its node in the table.

## Buttons

| Button | Action |
|---|---|
| `New` | A new description: bus `CAN`, nodes `Node1` and `Node2`. |
| `Open…` | Open a JSON description. What the form cannot hold (unknown keys, parameters of another bus type) is listed as warnings in the log, and lost at the next save. |
| `Import…` | Import a cluster of a network database (DBC, LDF, ARXML, FIBEX), as [`fmu-bus-import`](import.md) does: the cluster is asked for when the database has several, the warnings of the import go to the log. The description is not saved yet. Needs `pip install 'fmu-bus[import]'`. |
| `Save` | Save the description, always asking for the file (the current one proposed). `busNotifications` is always written; the empty fields are left out, and a node without its own `Max size` is written as a string. |
| `Generate FMU…` | Write the FMU, by default next to the description and with its name. Its `modelName` and `modelIdentifier` are the name of the FMU file, as a C identifier (`my-can.fmu` gives `my_can`), unless the description has a `name`. The log gives a link to its folder. |
| `Exit` | Close the window. |

The title of the window ends with `*` while the description differs from its file. `New`, `Open…`, `Import…` and `Exit` then ask
whether to save it.
