# Description of the network

The JSON description gives the bus type, the Bus Terminals and the default behavior of the bus. It is checked
against the schema shipped with the package (`fmu_bus/schema/description.schema.json`), then against the rules of the
bus type.

```json
{
  "name": "CanBus",
  "description": "Powertrain CAN",
  "bus": "CAN",
  "maxSize": 2048,
  "busNotifications": true,
  "parameters": {"CAN_BAUDRATE": 500000},
  "nodes": ["Node1", {"name": "Node2", "maxSize": 4096}]
}
```

| Key | Required | Description |
|---|---|---|
| `name` | | `modelName` and `modelIdentifier` of the FMU: a C identifier. Default: the name of the FMU file, as a C identifier (each character other than a letter, a digit or `_` becomes `_`, and `_` comes before a leading digit: `2-can.fmu` gives `_2_can`). |
| `description` | | Description of the FMU. |
| `bus` | yes | `CAN`, `LIN`, `ETHERNET`, `FLEXRAY` or `IDEAL`. |
| `network` | with `IDEAL` only | `CAN`, `LIN`, `ETHERNET` or `FLEXRAY`: the MIME type of the Bus Terminals of the [ideal bus](buses/ideal.md). |
| `maxSize` | | Default `maxSize` of the `Rx_Data` and `Tx_Data` of each Bus Terminal, in bytes (2048). |
| `busNotifications` | | The bus sends the bus notifications (`Confirm`, `Bus Error`, `Arbitration Lost`). Default `true`, `false` for the ideal bus, which sends none. |
| `parameters` | | Default behavior of the bus, specific to the bus type (below). |
| `nodes` | yes | Bus Terminals, one per Network FMU: a name (an identifier), or an object with `name` and `maxSize`. The names are unique. |

## Parameters

| Bus | Parameter | Type | Default | Description |
|---|---|---|---|---|
| CAN, LIN, Ethernet, FlexRay | `STRICT` | boolean | `true` | A rule of the bus broken by a Network FMU (incompatible bit rates, missing configuration, two LIN commanders...) stops the simulation (`true`), or is answered with a warning and a `Format Error`, the operation being ignored (`false`). |
| CAN | `CAN_BAUDRATE` | integer | 500000 | Bit rate of Classical CAN and of the arbitration phase, in bit/s. |
| | `CAN_FD_BAUDRATE` | integer | 2000000 | Bit rate of the data phase of CAN FD. |
| | `CAN_XL_BAUDRATE` | integer | 10000000 | Bit rate of the data phase of CAN XL. |
| LIN | `LIN_BAUDRATE` | integer | 19200 | Bit rate, in bit/s. |
| | `LIN_NO_RESPONSE_TIMEOUT` | number | 126 | Time after the end of a Header without Response before the `NO_RESPONSE_ERROR`, in bits. |
| Ethernet | `ETHERNET_PHY` | string | `100BASE-T1` | PHY of the segment, named as IEEE 802.3 aPhyType (`<rate>[G]BASE-...`): gives the bit rate. |
| | `ETHERNET_COLLISION_WINDOW` | number | 512 | Multidrop: a transmission that starts within this time after the start of the frame on the medium collides with it, in bits. |
| IDEAL with `network` `ETHERNET` | `ETHERNET_PHY` | string | `100BASE-T1` | PHY of the `Configuration` the ideal bus sends to every node. |
| FlexRay | `FLEXRAY_BAUDRATE` | integer | 10000000 | Bit rate, in bit/s. |
| | `FLEXRAY_TSS` | integer | 11 | Transmission start sequence, in bits. |
| | `FLEXRAY_DELIVERY_ON_BOUNDARY` | boolean | `true` | Frames delivered at the end of their slot (`true`) or at the end of the frame (`false`). |

The bit rates are defaults: the Network FMUs may configure them with their `Configuration` operations.
