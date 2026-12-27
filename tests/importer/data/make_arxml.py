"""Writes network.arxml, the ARXML of the tests of the import, with autosar-data: one System with a CAN cluster
(Powertrain: Engine, Gearbox), a LIN cluster (Body: Door, Seat), a FlexRay cluster (Chassis: Brake, Steering) and an
Ethernet cluster (Backbone: Gateway, HeadUnit).

    python tests/importer/data/make_arxml.py

Needs the abstraction API of autosar-data 0.18 (Python 3.11 or later); the import itself reads ARXML with the API of
autosar-data 0.12 and later, the last version for Python 3.10.
"""
from pathlib import Path

import autosar_data.abstraction as ab
import autosar_data.abstraction.communication as com

PATH = Path(__file__).resolve().parent / "network.arxml"


def connect_lin(ecu: ab.EcuInstance, channel: com.LinPhysicalChannel, master: bool):
    """LIN-MASTER or LIN-SLAVE controller of the ECU, its connector, referenced by the channel (no abstraction yet)."""
    controllers = ecu.element.get_or_create_sub_element("COMM-CONTROLLERS")
    controller = controllers.create_named_sub_element("LIN-MASTER" if master else "LIN-SLAVE", f"{ecu.name}Lin")
    connectors = ecu.element.get_or_create_sub_element("CONNECTORS")
    connector = connectors.create_named_sub_element("LIN-COMMUNICATION-CONNECTOR", f"{ecu.name}LinConnector")
    connector.create_sub_element("COMM-CONTROLLER-REF").reference_target = controller
    references = channel.element.get_or_create_sub_element("COMM-CONNECTORS")
    reference = references.create_sub_element("COMMUNICATION-CONNECTOR-REF-CONDITIONAL")
    reference.create_sub_element("COMMUNICATION-CONNECTOR-REF").reference_target = connector


def main():
    model = ab.AutosarModelAbstraction.create(str(PATH))
    package = model.get_or_create_package("/Network")
    system = package.create_system("Vehicle", ab.SystemCategory.EcuExtract)

    can = system.create_can_cluster("Powertrain", package, can_baudrate=250000)
    can.can_fd_baudrate = 1000000
    can_channel = can.create_physical_channel("PowertrainChannel")
    for name in ("Engine", "Gearbox"):
        ecu = system.create_ecu_instance(name, package)
        ecu.create_can_communication_controller(f"{name}Can").connect_physical_channel(f"{name}CanConnector",
                                                                                       can_channel)

    lin = system.create_lin_cluster("Body", package)
    lin.element.get_sub_element("LIN-CLUSTER-VARIANTS").get_sub_element("LIN-CLUSTER-CONDITIONAL") \
        .get_or_create_sub_element("BAUDRATE").character_data = 9600
    lin_channel = lin.create_physical_channel("BodyChannel")
    for name, master in (("Door", True), ("Seat", False)):
        connect_lin(system.create_ecu_instance(name, package), lin_channel, master)

    settings = com.FlexrayClusterSettings()
    settings.baudrate = 5000000
    settings.transmission_start_sequence_duration = 9
    flexray = system.create_flexray_cluster("Chassis", package, settings)
    flexray_channel = flexray.create_physical_channel("ChassisA", com.FlexrayChannelName.A)
    for name in ("Brake", "Steering"):
        ecu = system.create_ecu_instance(name, package)
        ecu.create_flexray_communication_controller(f"{name}FlexRay").connect_physical_channel(
            f"{name}FlexRayConnector", flexray_channel)

    ethernet = system.create_ethernet_cluster("Backbone", package)
    ethernet.element.get_sub_element("ETHERNET-CLUSTER-VARIANTS").get_sub_element("ETHERNET-CLUSTER-CONDITIONAL") \
        .get_or_create_sub_element("BAUDRATE").character_data = 1000000000
    ethernet_channel = ethernet.create_physical_channel("BackboneChannel", vlan_info=None)
    for name in ("Gateway", "HeadUnit"):
        ecu = system.create_ecu_instance(name, package)
        ecu.create_ethernet_communication_controller(f"{name}Eth").connect_physical_channel(
            f"{name}EthConnector", ethernet_channel)

    model.write()


if __name__ == "__main__":
    main()
