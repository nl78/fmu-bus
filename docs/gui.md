# Graphical interface

`fmu-bus-gui` edits the [description of the network](description.md), saves it as JSON and generates the FMU. A
schematic shows the bus with its Bus Terminals and its configuration.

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
| FMU | `Name` (a C identifier) and `Description`. |
| Bus | `Type`; `Network`, enabled with the `IDEAL` bus only; `Max size` of the Bus Terminals, in bytes; `Bus notifications`, disabled with the `IDEAL` bus, which sends none. |
| Parameters | The parameters of the bus type. An empty field keeps the default of the runtime, shown in grey. A boolean parameter is a list: `default (<value>)`, `true` or `false`. |
| Nodes | One row per Bus Terminal: its name, and its `Max size` (empty: the one of the bus). `+` adds a node after the selected one, `−` removes the selected one, `↑` and `↓` move it: the order gives the value references. |

The values typed for the parameters of a bus type are kept when the type changes, so switching back restores them;
only those of the current type are saved.

The description is checked at each change. The line above the log tells whether it is valid, or lists its errors;
the faulty fields are framed in red, the faulty nodes written in red. `Generate FMU…` is enabled when the description
is valid.

## Schematic

The schematic is redrawn at each change, greyed while the description is invalid:

- one box per Bus Terminal, with its `maxSize`, and its `Tx_Data` and `Rx_Data` to and from the bus;
- the input `ErrorInjection`, for the bus types that have it (all but `IDEAL`);
- under the bus: its name and type (and its network for the `IDEAL` bus), whether it sends the bus notifications,
  and every parameter with its value, the defaults marked `(default)`.

A click on a box selects its node in the table.

## Buttons

| Button | Action |
|---|---|
| `New` | A new description: bus `CAN`, nodes `Node1` and `Node2`. |
| `Open…` | Open a JSON description. What the form cannot hold (unknown keys, parameters of another bus type) is listed as warnings in the log, and lost at the next save. |
| `Save`, `Save as…` | Save the description. `busNotifications` is always written; the empty fields are left out, and a node without its own `Max size` is written as a string. |
| `Generate FMU…` | Write the FMU, by default `<name>.fmu` next to the description. The log gives a link to its folder. |
| `Exit` | Close the window. |

The title of the window ends with `*` while the description differs from its file. `New`, `Open…` and `Exit` then ask
whether to save it.
