# Ethernet

A generated FMU simulates one Ethernet segment. There is no switch in the Bus Simulation: a switch stays in a Network
FMU.

## PHY and configuration

The PHY of the segment is `ETHERNET_PHY` (`100BASE-T1` by default); its bit rate comes from its name, as IEEE 802.3
aPhyType names it: `10BASE-T1S` is 10 Mbit/s, `1000BASE-T1` 1 Gbit/s, `2.5GBASE-T1` 2.5 Gbit/s.

At its start, the Bus Simulation sends to every node a `Configuration` with this PHY (MDI mode `NONE`). Each node must
send its `Configuration` before its first `Transmit`, and its list of supported PHYs must hold the one of the segment:
otherwise the simulation stops (`fmi3Error`; a warning and a `Format Error` with
[`STRICT`](../description.md#parameters) `false`). The `Configuration` of the nodes is not forwarded.

## Frames

Time on the wire, at the bit rate of the PHY:

| Part | Bytes |
|---|---|
| preamble and SFD | 8 |
| MAC header | 14 |
| data | padded to 46 |
| FCS | 4 |
| inter-frame gap, after the frame | 12 |

A continuation mPacket of the MAC Merge sublayer has no MAC header (8 bytes of preamble, SMD-C and fragment counter,
data, mCRC), nor do the Verify and Respond mPackets; mPackets are not padded. At its end a frame is delivered to every
other node of the segment (they filter the destination address) and confirmed to its sender.

## Topologies

- **Point-to-point** (2 Bus Terminals): full duplex. Each direction is independent; the frames of a sender follow one
  another with the inter-frame gap.
- **Multidrop** (more Bus Terminals): a `Transmit` that starts within the first `ETHERNET_COLLISION_WINDOW` bits of the
  frame on the medium collides with it: both frames are lost and every node gets a `COLLISION` (`Is Sender` for both
  senders). Later in the frame, or during the inter-frame gap, its sender gets a `MEDIUM_BUSY` and the frame is dropped;
  the frame on the medium goes on.

The Bus Terminals are grouped by an Ethernet Segment Terminal named after the FMU.

## Injected errors

`ErrorInjection` = Error Code + 1 applies to the next frame, which is not delivered:

| Value | Error | When | To |
|---|---|---|---|
| 1 | `UNKNOWN` | end of the frame | every node |
| 2 | `MEDIUM_BUSY` | when the frame is received | its sender |
| 3 | `COLLISION` | when the frame is received | every node |

## Wake-up

`Wakeup` goes to every other node.
