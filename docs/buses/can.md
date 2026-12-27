# CAN, CAN FD, CAN XL

## Transmission time

The time of a frame is computed from its bits on the wire, stuff bits included (ISO 11898-1):

- **Classical CAN**: dynamic bit stuffing from the start of frame to the end of the CRC sequence (the CRC-15 is
  computed), then CRC delimiter, ACK slot, ACK delimiter and 7 bits of end of frame, at `CAN_BAUDRATE`. A remote frame
  carries no data.
- **CAN FD**: dynamic bit stuffing from the start of frame to the end of the data, then the CRC field with its fixed
  stuff bits (CRC-17 up to 16 bytes, CRC-21 above). With BRS, the bits after BRS up to the CRC field are at
  `CAN_FD_BAUDRATE`.
- **CAN XL**: dynamic bit stuffing in the arbitration field, then the data phase at `CAN_XL_BAUDRATE` with a fixed stuff
  bit every 10 bits.

The intermission (3 bits) follows each frame.

## Arbitration

A frame waits in the queue of its node (in the order the node sent them) until the bus is idle; a frame sent while
the bus is busy waits for the end of the frame and the intermission. Then the first frame of each queue takes part in
the arbitration:

1. the nodes in `ERROR_ACTIVE` win against the nodes in `ERROR_PASSIVE`;
2. then the lowest arbitration field wins: lower identifier, a standard frame before an extended frame of the same base
   identifier, a data frame before a remote frame.

A frame that arrives in the time instant where an arbitration starts takes part in it. Two nodes that send the same
arbitration field are served one after the other, with a warning.

The loser of an arbitration keeps its frame (`BUFFER_AND_RETRANSMIT`, the default), or gets an `Arbitration Lost`
and its frame is dropped (`DISCARD_AND_NOTIFY`, configured by the node). Without bus notifications, the frames are
always kept.

## End of a frame

At the end of the frame (end of the end-of-frame field):

- the `Transmit` is delivered to every other node, and a `Confirm` to its sender;
- the losers that use `DISCARD_AND_NOTIFY` get their `Arbitration Lost`;
- the next arbitration starts after the intermission.

## Errors

| Error | When | Bus Error |
|---|---|---|
| `ACK_ERROR` | no other node can acknowledge the frame (they are all `BUS_OFF`, or there is none) | to every node |
| injected | `ErrorInjection` = 1 to 6 (Error Code of LS-BUS), on the next frame | to every node |

`Is Sender` is set for the sender of the frame. `PRIMARY_ERROR_FLAG` goes to the sender for `BIT_ERROR` and
`ACK_ERROR`, to the first other node that is not `BUS_OFF` for the other codes; `SECONDARY_ERROR_FLAG` to the others.
The frame in error is lost: no delivery, no `Confirm`. The Network FMU retransmits it if it wants to.

## Configuration and status

- `Configuration` sets `CAN_BAUDRATE`, `CAN_FD_BAUDRATE`, `CAN_XL_BAUDRATE` (in place of the defaults of the
  description) and the arbitration lost behavior of the node. Two nodes that configure different bit rates stop the
  simulation (`fmi3Error`; a warning and a `Format Error` with [`STRICT`](../description.md#parameters) `false`).
- `Status` gives the state of the node (`ERROR_ACTIVE` until it says otherwise). A `BUS_OFF` node takes no more part
  in the bus: its waiting frames are dropped (but the one on the wire), a `Transmit` it sends is ignored with a
  warning, and it receives no more frames nor Bus Errors.
- `Configuration` and `Status` are not forwarded. `Wakeup` goes to every other node.

## Limits

- The error frame is not simulated: the Bus Error comes at the end of the frame, and the bus is idle after the
  intermission. The suspend transmission time of `ERROR_PASSIVE` nodes is reduced to their lower priority.
- CAN XL: the switching fields between the phases are counted at the rate of the phase they lead to; the format was
  modelled without ISO 11898-1:2024 at hand. An extended identifier in a CAN XL frame is arbitrated as in Classical CAN.
