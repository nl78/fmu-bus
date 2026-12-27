# Limitations and assumptions

What the generated FMUs do not simulate, so that the results are read within their validity domain. Each bus page
gives the details.

## FMI

| Feature | Status |
|---|---|
| Interface | Co-Simulation with Event Mode only: no Model Exchange, no Scheduled Execution. |
| FMU state | `fmi3GetFMUState`, `fmi3SetFMUState` and the serialization are not supported (`canGetAndSetFMUState="false"`). |
| Time | Decimal intervals (`fmi3GetIntervalDecimal`); two times closer than 10⁻¹⁰ s (10⁻¹⁵ of the time above 10⁵ s) are the same time instant. No `fmi3GetIntervalFraction`. |
| Parameters | The parameters of the bus are fixed when the FMU is generated: they are not FMI parameters. The Network FMUs may change the bit rates with their `Configuration`. |
| Networks | One network per FMU. |
| Platforms | `x86_64-windows`, `x86_64-linux`, `aarch64-darwin`. |

## Error injection

`ErrorInjection` (an extension of fmu-bus) applies an error to the next frame on the bus, whatever its sender,
once per change of its value: there is no injection per node, per identifier, at a given time or at a bit error rate.

## Buses

| Bus | Not simulated |
|---|---|
| CAN | The error frame (the Bus Error comes at the end of the frame); the automatic retransmission after an error (the frame is lost); the error counters (the states `ERROR_PASSIVE`, `BUS_OFF` are given by the nodes); the suspend transmission of `ERROR_PASSIVE` nodes (reduced to a lower priority); CAN XL: the phase switching fields are approximated. |
| LIN | Nominal times only: no inter-byte space, no response space; the checksum and the parity of the identifier are not checked; no sleep. |
| Ethernet | One segment: no switch; multidrop: no back-off nor retransmission after a collision, no PLCA (10BASE-T1S). |
| FlexRay | The symbol window and the network idle time; the clock synchronization and the startup; channels A and B share the timing of the slot; the slot ownership of the nodes is not checked, beyond the conflicts. |
| Ideal bus | No protocol: every operation is delivered at once to every other node. |

## Import of a database

Only the topology (the nodes) and the bit rates are imported; the PHY of an Ethernet cluster is not deduced from its
bit rate. See [Import of a database](import.md).
