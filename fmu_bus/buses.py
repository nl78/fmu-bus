"""Bus types known to the generator: MIME types of FMI-LS-BUS 1.3 and parameters of the engines."""

from dataclasses import dataclass, field

# Version of FMI-LS-BUS (manifest of the FMUs) and MIME types of its bus types (§5.3.4 of the specification). Updated
# with the headers of include/ls-bus: tests/generator/test_buses.py checks them against include/ls-bus/VERSION.
LS_BUS_VERSION = "1.3.0-rc.1"

MIME_TYPES = {
    "CAN": 'application/org.fmi-standard.fmi-ls-bus.can; version="1.0.0"',
    "LIN": 'application/org.fmi-standard.fmi-ls-bus.lin; version="1.0.0-rc.1"',
    "FLEXRAY": 'application/org.fmi-standard.fmi-ls-bus.flexray; version="1.0.0-rc.1"',
    "ETHERNET": 'application/org.fmi-standard.fmi-ls-bus.ethernet; version="1.0.0-rc.1"',
}


@dataclass(frozen=True)
class Parameter:
    """Parameter of an engine, written in the configuration of the runtime."""
    type: type
    minimum: float | None = None
    description: str = ""
    pattern: str | None = None              # regular expression of a str parameter
    default: object = None                  # value of the runtime when the description does not give it


@dataclass(frozen=True)
class BusType:
    name: str
    implemented: bool                       # the runtime has its engine
    error_input: bool                       # the FMU has the input ErrorInjection
    notifications: bool                     # the engine can send bus notifications
    parameters: dict = field(default_factory=dict)


ETHERNET_PHY = Parameter(str, None, "PHY of the segment, as named by IEEE 802.3 aPhyType, which gives its bit rate "
                                    "(100BASE-T1).", pattern=r"[0-9]+(\.[0-9]+)?G?BASE.+",
                         default="100BASE-T1")

STRICT = Parameter(bool, None, "A rule of the bus broken by a Network FMU (incompatible bit rates, missing "
                                "configuration...) stops the simulation (true), or is answered with a warning and a "
                                "Format Error (false).", default=True)

BUS_TYPES = {
    # The ideal bus sends its own Configuration to Ethernet nodes: ETHERNET_PHY, with the network ETHERNET only.
    "IDEAL": BusType("IDEAL", implemented=True, error_input=False, notifications=False,
                     parameters={"ETHERNET_PHY": ETHERNET_PHY}),
    "CAN": BusType("CAN", implemented=True, error_input=True, notifications=True, parameters={
        "CAN_BAUDRATE": Parameter(int, 1, "Default bit rate of Classical CAN and of the arbitration phase, in bit/s "
                                          "(500000).", default=500000),
        "CAN_FD_BAUDRATE": Parameter(int, 1, "Default bit rate of the data phase of CAN FD, in bit/s (2000000).",
                                     default=2000000),
        "CAN_XL_BAUDRATE": Parameter(int, 1, "Default bit rate of the data phase of CAN XL, in bit/s (10000000).",
                                     default=10000000),
        "STRICT": STRICT,
    }),
    "LIN": BusType("LIN", implemented=True, error_input=True, notifications=True, parameters={
        "LIN_BAUDRATE": Parameter(int, 1, "Default bit rate, in bit/s (19200).", default=19200),
        "LIN_NO_RESPONSE_TIMEOUT": Parameter(float, 1, "Time after the end of a Header without Response before the "
                                                       "NO_RESPONSE_ERROR, in bits (126: the longest Response).",
                                         default=126.0),
        "STRICT": STRICT,
    }),
    "ETHERNET": BusType("ETHERNET", implemented=True, error_input=True, notifications=True, parameters={
        "ETHERNET_PHY": ETHERNET_PHY,
        "ETHERNET_COLLISION_WINDOW": Parameter(float, 1, "Multidrop: a Transmit that starts within this time after "
                                                         "the start of the frame on the medium collides with it, in "
                                                         "bits (512).", default=512.0),
        "STRICT": STRICT,
    }),
    "FLEXRAY": BusType("FLEXRAY", implemented=True, error_input=True, notifications=True, parameters={
        "FLEXRAY_BAUDRATE": Parameter(int, 1, "Bit rate, in bit/s (10000000).", default=10000000),
        "FLEXRAY_TSS": Parameter(int, 0, "Transmission start sequence, in bits (11).", default=11),
        "FLEXRAY_DELIVERY_ON_BOUNDARY": Parameter(bool, None, "Frames delivered at the end of their slot (true), or "
                                                              "at the end of the frame (false).", default=True),
        "STRICT": STRICT,
    }),
}
