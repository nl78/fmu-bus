# FlexRay

## Configuration and start

Each node sends its `FLEXRAY_CONFIG` before its `Start Communication` or its first `Transmit`; the configurations must
be identical but for the Coldstart Node. A node that is not configured yet does not block the others (it may not be
connected). Otherwise the simulation stops (`fmi3Error`; a warning and a `Format Error`
with [`STRICT`](../description.md#parameters) `false`): different configurations, a `Transmit` or a
`Start Communication` before the configuration of the node, a `Transmit` before the start of the communication.

The first `Start Communication` gives the start of the first cycle and goes to every other node; a later one is
ignored with a warning. The Bus Simulation does not emulate coldstart nodes.

## Cycles and slots

From the configuration:

- cycle start = T_start + L_cycle · (N_cycle · iteration + cycle), with N_cycle = `cycleCountMax` + 1;
- static slot *s*: starts (*s* - 1) · L_static_slot after the cycle start, its action point `actionPointOffset` later;
- dynamic segment: after the static slots. A slot without frame takes one minislot, a frame
  ceil((frame time + `dynamicSlotIdleTime`) / L_minislot) minislots; its action point is `minislotActionPointOffset`
  after its start. A frame that no longer fits in the dynamic segment waits for the same cycle of the next iteration.

A `Transmit` is for the next action point of its cycle and slot. The last `Transmit` of a node for a slot before the
action point is used (last is best): it replaces the frames of the node waiting on a channel that overlaps its own (A
and B are two frames, A|B replaces both). `Cancel` withdraws the frames waiting on a channel that overlaps its own. A
`Transmit` after the action point goes to the next iteration. The dynamic segment is planned again at each new frame or `Cancel`.

## Delivery

The frames are decided at their action point, then delivered to every other node and confirmed to their sender:

- at the end of the slot, with `FLEXRAY_DELIVERY_ON_BOUNDARY` (default);
- at the end of the frame otherwise: TSS (`FLEXRAY_TSS` bits), FSS, 10 bits per byte for the header (5 bytes), the
  payload and the trailer (3 bytes), FES (2 bits), at `FLEXRAY_BAUDRATE`.

The value is exposed as `DeliveryOnBoundary` in the Configuration Terminal of each node.

## Conflicts and errors

Two frames in the same slot, cycle and channel are lost: every node gets a `SYNTAX_ERROR`, with `TX_CONFLICT` for their
senders.

`ErrorInjection` holds a mask of Error Flags, applied to the next frame decided. The Bus Error goes to the sender only
for `TX_CONFLICT` alone, to every node otherwise. The frame is delivered only if the mask holds `VALID_FRAME`; it is not
confirmed.

## Symbols

Symbols go at once to every other node. Of the `COLLISION_AVOIDANCE_SYMBOL`s received together, only the one with the
smallest Slot ID goes; later in the same time instant, a larger Slot ID is dropped and a smaller one goes too (the
nodes keep the smallest, as the specification requires).

## Limits

- The symbol window and the network idle time are not simulated.
- The frames of the static segment are not checked against the slot ownership of the nodes, beyond the conflicts.
- Channels A and B share the timing of the slot.
