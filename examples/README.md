# Examples of fmu-bus

| File | |
|---|---|
| `descriptions/can-fd.json` | CAN FD bus of four nodes, one with a larger `maxSize` |
| `descriptions/lin.json` | LIN cluster: a commander and two responders |
| `descriptions/ethernet-multidrop.json` | 10BASE-T1S multidrop segment of three nodes |
| `descriptions/ethernet-point-to-point.json` | 1000BASE-T1 point-to-point link |
| `descriptions/flexray.json` | FlexRay cluster of three nodes |
| `descriptions/ideal-can.json` | ideal bus with the MIME type of CAN |
| `descriptions/can-lenient.json` | CAN bus with `STRICT` false |
| `fmpy_master.py` | a master algorithm written with FMPy that drives a CAN Bus Simulation FMU |

```
fmu-bus examples/descriptions/can-fd.json              # writes Powertrain.fmu
python examples/fmpy_master.py                         # needs FMPy
```

The documentation explains them: <https://nl78.github.io/fmu-bus/integration-guide/>.
