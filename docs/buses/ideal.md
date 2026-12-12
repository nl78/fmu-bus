# Ideal bus

The ideal bus (`"bus": "IDEAL"`) forwards every operation received from a Bus Terminal at once to every other Bus
Terminal, whatever it is. It simulates no protocol, sends no bus notification (`busNotifications` is `false`) and has no
`ErrorInjection` input.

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
