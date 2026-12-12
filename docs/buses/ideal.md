# Ideal bus

The ideal bus (`"bus": "IDEAL"`) forwards the operations received from a Bus Terminal at once to every other Bus
Terminal. It simulates no protocol, sends no bus notification (`busNotifications` is `false`) and has no
`ErrorInjection` input.

As every Bus Simulation, it keeps the operations of configuration of the nodes, which FMI-LS-BUS forbids to forward:

| `network` | Operations not forwarded |
|---|---|
| `CAN` | `Configuration`, `Status` |
| `LIN` | `Configuration` |
| `ETHERNET` | `Configuration`; the bus sends its own to every node at its start, with the PHY `ETHERNET_PHY` (default `100BASE-T1`): an Ethernet node waits for one before transmitting |
| `FLEXRAY` | `Configuration` (`FLEXRAY_CONFIG`) |

The other operations go through, `Start Communication` and symbols of FlexRay included.

Its Bus Terminals take the MIME type of the network given by `network`:

```json
{
  "name": "IdealCan",
  "bus": "IDEAL",
  "network": "CAN",
  "nodes": ["Node1", "Node2"]
}
```

It is useful to check the connection of Network FMUs, or for light simulations where the timing of the bus does not
matter. A malformed operation (truncated, or with an invalid length) still gets a Format Error.
