# Import of a network database

`fmu-bus-import` writes the [description](description.md) of a network of a database: its bus type, its nodes and the
bit rates the database gives. The description is a starting point, to review before generating the FMU.

```
pip install 'fmu-bus[import]'
fmu-bus-import powertrain.dbc                       # writes powertrain.json
fmu-bus-import vehicle.arxml --list                 # the clusters of the database
fmu-bus-import vehicle.arxml --cluster Body -o body.json
fmu-bus body.json
```

| Option | |
|---|---|
| `-c`, `--cluster` | The cluster to import. Needed when the database has several: their list is then in the error. |
| `-o`, `--output` | Description to write (default: `<cluster>.json` in the current directory; `-` for the standard output). |
| `-l`, `--list` | List the clusters of the database (name, bus type, nodes), write nothing. |

The graphical interface imports a database too (button `Import…` of [`fmu-bus-gui`](gui.md)).

The name of the cluster gives the name of the FMU, the names of the nodes the names of the Bus Terminals, both as
C identifiers (`Door-1` gives `Door_1`). Only the topology and the bit rates are imported: the frames, signals and
schedules of the database are the business of the Network FMUs.

| Exit code | Meaning |
|---|---|
| 0 | description written, or clusters listed |
| 1 | the database cannot be read, or gives no valid description |
| 2 | invalid command line |

## Formats

| Format | Read with | Clusters | Nodes | Parameters |
|---|---|---|---|---|
| DBC (`.dbc`) | canmatrix | one CAN cluster, named after the file | `BU_` | `CAN_BAUDRATE` from the attribute `Baudrate`, `CAN_FD_BAUDRATE` from `BaudrateCANFD` (their value, or the default of their definition) |
| LDF (`.ldf`) | ldfparser | one LIN cluster, named after `Channel_name` (or the file) | the commander (`Master`), then the responders (`Slaves`) | `LIN_BAUDRATE` from `LIN_speed` |
| ARXML (`.arxml`) | autosar-data | its `CAN-CLUSTER`, `LIN-CLUSTER`, `FLEXRAY-CLUSTER` and `ETHERNET-CLUSTER` | the `ECU-INSTANCE`s whose communication connectors a physical channel of the cluster references | the bit rate from `BAUDRATE`; CAN: `CAN_FD_BAUDRATE`, `CAN_XL_BAUDRATE` from `CAN-FD-BAUDRATE`, `CAN-XL-BAUDRATE`; FlexRay: `FLEXRAY_TSS` from `TRANSMISSION-START-SEQUENCE-DURATION` |
| FIBEX (`.xml`) | the standard library | its `CLUSTER`s of protocol CAN, LIN, FlexRay or Ethernet (the others are left out) | the `ECU`s whose connectors reference a channel of the cluster | the bit rate from `SPEED`; FlexRay: `FLEXRAY_TSS` from `T-S-S-TRANSMITTER` |

A bit rate does not tell the PHY of an Ethernet cluster (100 Mbit/s: `100BASE-T1` or `100BASE-TX`...):
`ETHERNET_PHY` is left to its default, with a warning that gives the bit rate of the database.
