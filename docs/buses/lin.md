# LIN

## Nodes

Each node sends its `NODE_TYPE` (`Configuration`) before its first `Transmit`; one node at most is the
`LIN_COMMANDER`. A `Transmit` before the `NODE_TYPE` of its node, a second commander, or a Header from a node that is not
the commander stops the simulation (`fmi3Error`; a warning and a `Format Error` with [`STRICT`](../description.md#parameters) `false`).

## Header and Response

Nominal times, at `LIN_BAUDRATE` (or the bit rate the nodes configure):

- Header: 34 bits (break 13, break delimiter 1, sync 10, protected identifier 10);
- Response: 10 bits per byte of data and checksum, without inter-byte or response space.

At the end of the Header, it is delivered to every other node and confirmed to the commander. The bus then waits for
the Response: if none starts within `LIN_NO_RESPONSE_TIMEOUT` bits, the commander gets a `NO_RESPONSE_ERROR`. At the end
of the Response, it is delivered to every other node (the commander included) and confirmed to its sender. A Response
that no Header waits for is ignored with a warning.

A `Transmit` with both frame parts at once (`Frame Part` = 0x03) is not defined by the specification: it gets a Format
Error.

## Collisions

A frame part sent while another one is on the bus collides with it; no part of a collision is delivered.

| Collision | Bus Error | To |
|---|---|---|
| two Headers, a Header during a Response, or a Response during a Header | `IDENTIFIER_PARITY_ERROR`, ID 0 | every node |
| two Responses to the same Header | `CHECKSUM_ERROR` | the commander |

The Bus Error comes at the end of the last part.

## Injected errors

`ErrorInjection` = 1 to 9 (Error Code of LS-BUS) applies to the next frame part of its kind, which is not delivered:

| Codes | Frame part | Bus Error to |
|---|---|---|
| `BIT_ERROR`, `NO_RESPONSE_ERROR` | Header | the commander |
| `IDENTIFIER_PARITY_ERROR` | Header | every node |
| `SYNCH_FIELD_ERROR`, `SYNCH_TOLERANCE_ERROR`, `HEADER_TIMEOUT_ERROR` | Header | the responders |
| `CHECKSUM_ERROR` | Response | the commander |
| `FRAME_ERROR`, `PHYSICAL_BUS_ERROR` | Header or Response | every node |

## Configuration

Two nodes that configure different bit rates stop the simulation (unless `STRICT` is `false`). `Configuration` is not forwarded; `Wakeup` goes to
every other node.
