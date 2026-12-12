"""
Comparison of the buses of fmu-bus with the Bus Simulations of the FMI-LS-BUS examples (fmi-ls-bus-examples), with the
same two example nodes:

1. reference: the bus of the examples;
2. ideal: the IDEAL bus of fmu-bus;
3. realistic: the bus of fmu-bus of the network;
4. realistic, fixed nodes: the bus of fmu-bus with the nodes fixed to follow FMI-LS-BUS 1.3.0-rc.1 (demo/nodes/fixed).

    python demo/compare.py                  # every bus
    python demo/compare.py can flexray      # some buses only

Needs what demo/build.py needs, and runs demo/build.py first for the nodes and the buses of fmu-bus. Writes
demo/build/comparison/<bus>-<variant>/ (container, datalog, log) and demo/build/comparison.md (the tables).
"""

import json
import os
import re
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build  # noqa: E402 - the demo script, next to this one

OUT = build.BUILD / "comparison"

# Per bus: example bus, its terminals; nodes and their channel; buses of fmu-bus and their terminals; simulation;
# op codes; messages of the nodes for a received frame.
BUSES = {
    "can": dict(example="can-bus.fmu", example_terminals=("Node1", "Node2"),
                nodes=("can-node1.fmu", "can-node2.fmu"), fixed_nodes=None, channel="CanChannel",
                ideal="can-ideal", ideal_terminals=("Node1", "Node2"),
                realistic="can", realistic_terminals=("Node1", "Node2"), start=[], fixed_start=[],
                step=0.1, stop=2.0, confirm=0x20, configuration=(0x40, 0x41), received=r"Received CAN frame"),
    "lin": dict(example="lin-bus.fmu", example_terminals=("Node1", "Node2"),
                nodes=("lin-node1.fmu", "lin-node2.fmu"), fixed_nodes=("lin-fixed-node1.fmu", "lin-fixed-node2.fmu"),
                channel="LinChannel", ideal="lin-ideal", ideal_terminals=("Node1", "Node2"),
                realistic="lin", realistic_terminals=("Node1", "Node2"), start=[],
                fixed_start=[["lin-fixed-node1.fmu", "IsCommander", "true"]],
                step=0.1, stop=2.0, fixed_step=0.001, confirm=0x20, configuration=(0x40,),
                received=r"Received LIN (frame|response|header)"),
    "ethernet": dict(example="ethernet-bus.fmu", example_terminals=("Node1", "Node2"),
                     nodes=("ethernet-node1.fmu", "ethernet-node2.fmu"),
                     fixed_nodes=("ethernet-fixed-node1.fmu", "ethernet-fixed-node2.fmu"), channel="EthernetChannel",
                     ideal="ethernet-ideal", ideal_terminals=("EthernetIdealBus.Node1", "EthernetIdealBus.Node2"),
                     realistic="ethernet", realistic_terminals=("EthernetBus.Node1", "EthernetBus.Node2"),
                     start=[], fixed_start=[], step=0.1, stop=2.0, confirm=0x20, configuration=(0x40,),
                     received=r"Received Ethernet frame"),
    "flexray": dict(example="flexray-bus.fmu", example_terminals=("FlexRayChannel.Node1", "FlexRayChannel.Node2"),
                    nodes=("flexray-node1.fmu", "flexray-node2.fmu"),
                    fixed_nodes=("flexray-fixed-node1.fmu", "flexray-fixed-node2.fmu"), channel="FlexRayChannel",
                    ideal="flexray-ideal", ideal_terminals=("Node1", "Node2"),
                    realistic="flexray", realistic_terminals=("Node1", "Node2"),
                    start=[["flexray-node2.fmu", "IsSecondNode", "true"]],
                    fixed_start=[["flexray-fixed-node2.fmu", "IsSecondNode", "true"]],
                    step=0.001, stop=0.05, confirm=0x12, configuration=(0x30,),
                    received=r"Received frame in cycle"),
}
VARIANTS = ("reference", "ideal", "realistic", "realistic, fixed nodes")


def variant_setup(name: str, bus: dict, variant: str):
    """(bus FMU, its terminals, nodes, start values, step size)."""
    if variant == "reference":
        return (build.BUILD / "nodes" / f"example-{bus['example']}", bus["example_terminals"], bus["nodes"],
                bus["start"], bus["step"])
    if variant == "ideal":
        return (build.BUILD / "buses" / f"{bus['ideal']}-bus.fmu", bus["ideal_terminals"], bus["nodes"],
                bus["start"], bus["step"])
    nodes, start = (bus["nodes"], bus["start"]) if variant == "realistic" else \
        (bus["fixed_nodes"] or bus["nodes"], bus["fixed_start"])
    step = bus.get("fixed_step", bus["step"]) if variant != "realistic" else bus["step"]
    return build.BUILD / "buses" / f"{bus['realistic']}-bus.fmu", bus["realistic_terminals"], nodes, start, step


def run(name: str, bus: dict, variant: str) -> dict:
    from fmpy import simulate_fmu
    from fmu_manipulation_toolbox.assembly import Assembly
    from fmu_manipulation_toolbox.cli.datalog2pcap import DatalogReader

    bus_fmu, terminals, nodes, start, step = variant_setup(name, bus, variant)
    directory = OUT / f"{name}-{variant.replace(', ', '-').replace(' ', '-')}"
    shutil.rmtree(directory, ignore_errors=True)
    directory.mkdir(parents=True)
    shutil.copy(bus_fmu, directory / "bus.fmu")
    for node in nodes:
        shutil.copy(build.BUILD / "nodes" / node, directory / node)
    description = {"name": "network.fmu", "fmu": ["bus.fmu", *nodes], "step_size": step,
                   "link": [[node, bus["channel"], "bus.fmu", terminal] for node, terminal in zip(nodes, terminals)]}
    if start:
        description["start"] = start
    (directory / "network.json").write_text(json.dumps(description, indent=2))
    Assembly(directory / "network.json", fmu_directory=directory).make_fmu(fmi_version=3, datalog=True)

    messages = []
    error = ""
    cwd = os.getcwd()
    os.chdir(directory)                     # the datalog is written in the current directory
    try:
        simulate_fmu("network.fmu", step_size=step, stop_time=bus["stop"], output_interval=step, debug_logging=True,
                     validate=False, logger=lambda *args: messages.append(
                         (args[-3], args[-1].decode() if isinstance(args[-1], bytes) else str(args[-1]))))
    except Exception as exception:          # noqa: BLE001 - the comparison reports the failure
        error = str(exception)
    finally:
        os.chdir(cwd)
    (directory / "log.txt").write_text("\n".join(message for _, message in messages) + "\n")

    if error:
        bus_errors = [message[len("bus.fmu: "):] for status, message in messages
                      if status >= 3 and message.startswith("bus.fmu: ")]
        error = bus_errors[0] if bus_errors else error

    delivered = {"transmit": 0, "confirm": 0, "configuration": 0}
    first = []
    reader = DatalogReader(directory / "network-datalog.csv", directory / "network.fmu",
                           {"can", "lin", "flexray", "ethernet"})
    for operation in reader.operations():
        if not operation.column.startswith("bus."):
            continue
        if operation.opcode == 0x10:
            delivered["transmit"] += 1
            if len(first) < 2:
                first.append(operation.timestamp / 1e6)
        elif operation.opcode == bus["confirm"]:
            delivered["confirm"] += 1
        elif operation.opcode in bus["configuration"]:
            delivered["configuration"] += 1

    log = "\n".join(message for _, message in messages)
    return {
        "result": f"error: {error}" if error else "ok",
        "received": sum(len(re.findall(rf"{re.escape(node)}: {bus['received']}", log)) for node in nodes),
        **delivered,
        "first": first,
        "warnings": sum(1 for status, message in messages if status == 1 and message.startswith("bus.fmu: ")),
    }


def table(name: str, results: dict) -> str:
    lines = [f"### {name}", "",
             "| Bus | Simulation | Frames received by the nodes | Transmit delivered | Confirm | Configuration "
             "delivered | First deliveries (s) | Bus warnings |",
             "|---|---|---|---|---|---|---|---|"]
    for variant, result in results.items():
        first = ", ".join(f"{time:.6f}".rstrip("0") for time in result["first"]) or "-"
        lines.append(f"| {variant} | {result['result']} | {result['received']} | {result['transmit']} | "
                     f"{result['confirm']} | {result['configuration']} | {first} | {result['warnings']} |")
    return "\n".join(lines) + "\n"


def main(argv=None) -> int:
    names = (argv if argv is not None else sys.argv[1:]) or list(BUSES)
    unknown = [name for name in names if name not in BUSES]
    if unknown:
        print(f"unknown bus(es): {', '.join(unknown)}; known: {', '.join(BUSES)}")
        return 2

    # Nodes and buses of fmu-bus (demo/build.py), and the example buses compiled for the host.
    networks = [network for name in names for network in (name, f"{name}-ideal") if network in build.NETWORKS]
    build.main([*networks, "--no-simulate"])
    for name in names:
        example = BUSES[name]["example"]
        print(f"node    example-{example}")
        build.build_node(f"example-{example}", example, None, (), build.BUILD / "nodes")

    report = ["# Comparison with the buses of fmi-ls-bus-examples", ""]
    for name in names:
        results = {}
        for variant in VARIANTS:
            if variant == "realistic, fixed nodes" and not BUSES[name]["fixed_nodes"]:
                continue
            print(f"run     {name}, {variant}")
            results[variant] = run(name, BUSES[name], variant)
        report.append(table(name, results))
    text = "\n".join(report)
    (build.BUILD / "comparison.md").write_text(text)
    print("\n" + text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
