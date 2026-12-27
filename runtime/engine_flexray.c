/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "fmi3LsBusFlexRay.h"

#include "bus.h"
#include "engine.h"

/*
 * FlexRay bus.
 *
 * Every node sends its FLEXRAY_CONFIG before its Start Communication or its first Transmit; the configurations must be
 * identical but for the Coldstart Node. The start of the first cycle comes from the first Start Communication, which
 * goes to every other node. Cycles, static slots and minislots follow the configuration:
 *   cycle start  = T_start + L_cycle · (N_cycle · iteration + cycle)
 *   static slot  = cycle start + (slot - 1) · L_static_slot, its action point AP_static after
 *   dynamic slot = after the static segment, a slot without frame takes one minislot, a frame
 *                  ceil((frame time + dynamic slot idle time) / L_minislot) minislots; a frame that no longer fits in
 *                  the dynamic segment is kept for the same cycle of the next iteration.
 * A Transmit is for the next action point of its cycle and slot; the last one of a node before the action point is
 * used (last is best: it replaces the frames waiting on a channel that overlaps its own), Cancel withdraws the frames
 * waiting on a channel that overlaps its own. At the action point the frame is decided, then delivered to every other
 * node and confirmed to its sender at the end of the slot (DeliveryOnBoundary, default) or at the end of the frame:
 * TSS (FLEXRAY_TSS bits, default 11), FSS, 10 bits per byte of header (5), payload and trailer (3), FES (2), at
 * FLEXRAY_BAUDRATE (default 10 Mbit/s). Two frames in the same slot and channel are lost: SYNTAX_ERROR to every node,
 * with TX_CONFLICT for their senders.
 * Symbols go at once to every other node; of the COLLISION_AVOIDANCE_SYMBOLs of a time instant, only the one with the
 * smallest Slot ID goes.
 * ErrorInjection holds a mask of Error Flags, applied once when its value changes to the next frame decided: the Bus
 * Error goes to the sender only for TX_CONFLICT alone, to every node otherwise; the frame is delivered only if the mask
 * holds VALID_FRAME.
 * Without bus notifications, no Confirm or Bus Error is sent.
 */

#define TIMER_CAS               1
#define TIMER_ENTRY             1000    /* + id of the entry */

#define ALL_FLAGS               0x1F

typedef struct {
    long long                   id;
    size_t                      node;
    fmi3LsBusFlexRayCycleId     cycle;
    fmi3LsBusFlexRaySlotId      slot;
    fmi3LsBusFlexRayChannel     channel;
    bool                        dynamic;
    bool                        done;       /* decided: kept until the end of its segment to plan the others */
    bool                        planned;    /* dynamic: ap, slot_start and slot_end are known */
    long long                   iteration;
    double                      ap;
    double                      slot_start;
    double                      slot_end;
    unsigned char               *operation;
    size_t                      size;
    fmi3LsBusFlexRayDataLength  data_length;
} fr_entry_t;

typedef struct {
    fmi3LsBusFlexRayConfigurationFlexRayConfig  config;
    bool                        configured;     /* config holds the configuration of the cluster */
    bool                        *nodes_configured;

    bool                        started;
    double                      t_start;

    double                      cycle;          /* durations in seconds */
    double                      iteration;
    double                      static_slot;
    double                      ap_static;
    double                      minislot;
    double                      ap_dynamic;
    double                      dynamic_offset; /* start of the dynamic segment in the cycle */
    double                      dynamic_length;
    double                      idle;
    unsigned                    nb_cycles;

    double                      rate;
    double                      tss;
    bool                        boundary;

    fr_entry_t                  *entries;
    size_t                      count;
    size_t                      capacity;
    long long                   next_id;

    bool                        cas_pending;    /* a COLLISION_AVOIDANCE_SYMBOL waits for the end of the processing */
    bool                        cas_seen;       /* one was received at cas_time */
    double                      cas_time;
    fmi3LsBusFlexRaySlotId      cas_slot;       /* smallest Slot ID received at cas_time */
    size_t                      cas_node;
    fmi3LsBusFlexRayOperationSymbol cas;

    fmi3Int32                   applied_error;
    int                         pending_mask;
} fr_t;


/*----------------------------------------------------------------------------
                          O P E R A T I O N S
----------------------------------------------------------------------------*/

static int send_confirm(bus_t *bus, size_t node, double time, const fr_entry_t *entry) {
    fmi3LsBusFlexRayOperationConfirm operation;

    if (!bus_notifications(bus))
        return 0;
    operation.header.opCode = FMI3_LS_BUS_FLEXRAY_OP_CONFIRM;
    operation.header.length = sizeof(operation);
    operation.cycleId = entry->cycle;
    operation.slotId = entry->slot;
    operation.channel = entry->channel;
    return bus_deliver(bus, node, time, &operation, sizeof(operation));
}


static int send_bus_error(bus_t *bus, size_t node, double time, const fr_entry_t *entry, fmi3LsBusFlexRayError flags) {
    fmi3LsBusFlexRayOperationBusError operation;

    if (!bus_notifications(bus))
        return 0;
    operation.header.opCode = FMI3_LS_BUS_FLEXRAY_OP_BUS_ERROR;
    operation.header.length = sizeof(operation);
    operation.errorFlags = flags;
    operation.cycleId = entry->cycle;
    operation.segmentIndicator = entry->slot;
    operation.channel = entry->channel;
    return bus_deliver(bus, node, time, &operation, sizeof(operation));
}


static int forward(bus_t *bus, size_t node, const void *operation, size_t size) {
    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        if (i != node && bus_deliver(bus, i, bus_time(bus), operation, size))
            return -1;
    }
    return 0;
}


/*----------------------------------------------------------------------------
                                T I M I N G
----------------------------------------------------------------------------*/

static double frame_time(const fr_t *fr, fmi3LsBusFlexRayDataLength data_length) {
    return (fr->tss + 1.0 + 10.0 * (5.0 + data_length + 3.0) + 2.0) / fr->rate;
}


static double cycle_start(const fr_t *fr, long long iteration, unsigned cycle) {
    return fr->t_start + fr->iteration * (double)iteration + fr->cycle * cycle;
}


static unsigned minislots_of(const fr_t *fr, fmi3LsBusFlexRayDataLength data_length) {
    return (unsigned)ceil((frame_time(fr, data_length) + fr->idle) / fr->minislot - 1e-9);
}


static double delivery_time(const fr_t *fr, const fr_entry_t *entry) {
    return fr->boundary ? entry->slot_end : entry->ap + frame_time(fr, entry->data_length);
}


/*----------------------------------------------------------------------------
                                E N T R I E S
----------------------------------------------------------------------------*/

static void remove_entry(bus_t *bus, fr_t *fr, size_t index) {
    bus_cancel_timer(bus, TIMER_ENTRY + fr->entries[index].id);
    free(fr->entries[index].operation);
    fr->count -= 1;
    memmove(&fr->entries[index], &fr->entries[index + 1], (fr->count - index) * sizeof(*fr->entries));
}


/* Decided entries are kept until the end of their segment, for the planning of the dynamic segment. */
static void purge(bus_t *bus, fr_t *fr) {
    for (size_t i = 0; i < fr->count;) {
        const fr_entry_t *entry = &fr->entries[i];
        const double end = cycle_start(fr, entry->iteration, entry->cycle) + fr->cycle;

        if (entry->done && end < bus_time(bus))
            remove_entry(bus, fr, i);
        else
            i += 1;
    }
}


static int compare_slots(const void *a, const void *b) {
    const fr_entry_t *const *ea = a;
    const fr_entry_t *const *eb = b;

    if ((*ea)->slot != (*eb)->slot)
        return ((*ea)->slot < (*eb)->slot) ? -1 : 1;
    return ((*ea)->id < (*eb)->id) ? -1 : 1;
}


static engine_status_t plan(bus_t *bus, fr_t *fr, long long iteration, unsigned cycle);


/* Dynamic segment of a cycle: action points of its frames. The frames whose action point passed, or that no longer
   fit, go to the next iteration. */
static engine_status_t plan(bus_t *bus, fr_t *fr, long long iteration, unsigned cycle) {
    const double now = bus_time(bus);
    const double segment_start = cycle_start(fr, iteration, cycle) + fr->dynamic_offset;
    const double segment_end = segment_start + fr->dynamic_length;
    fr_entry_t **sorted;
    size_t nb = 0, k = 0;
    bool postponed = false;
    double t = segment_start;

    sorted = malloc((fr->count + 1) * sizeof(*sorted));
    if (!sorted)
        return ENGINE_ERROR;
    for (size_t i = 0; i < fr->count; i += 1) {
        fr_entry_t *entry = &fr->entries[i];
        if (entry->dynamic && entry->iteration == iteration && entry->cycle == cycle) {
            if (!entry->done)
                entry->planned = false;
            sorted[nb++] = entry;
        }
    }
    qsort(sorted, nb, sizeof(*sorted), compare_slots);

    for (unsigned slot = fr->config.numberOfStaticSlots + 1u; k < nb; slot += 1) {
        size_t first, last;
        unsigned needed = 1;
        bool done = false;

        while (k < nb && sorted[k]->slot < slot)
            k += 1;                                     /* slots already passed */
        if (k >= nb)
            break;
        if (t + fr->minislot > segment_end + scheduler_tolerance(segment_end))
            break;                                      /* no minislot left */
        if (sorted[k]->slot != slot) {
            t += fr->minislot;
            continue;
        }
        first = k;
        while (k < nb && sorted[k]->slot == slot) {
            if (sorted[k]->done)
                done = true;
            else if (minislots_of(fr, sorted[k]->data_length) > needed)
                needed = minislots_of(fr, sorted[k]->data_length);
            k += 1;
        }
        last = k;
        if (done) {                                     /* already decided: its place is known */
            t = sorted[first]->slot_end;
            continue;
        }
        if (t + needed * fr->minislot > segment_end + scheduler_tolerance(segment_end) ||
            t + fr->ap_dynamic < now - scheduler_tolerance(now)) {
            t += fr->minislot;                          /* not in this cycle */
            continue;
        }
        for (size_t j = first; j < last; j += 1) {
            sorted[j]->planned = true;
            sorted[j]->slot_start = t;
            sorted[j]->slot_end = t + needed * fr->minislot;
            sorted[j]->ap = t + fr->ap_dynamic;
        }
        t += needed * fr->minislot;
    }

    for (size_t j = 0; j < nb; j += 1) {
        fr_entry_t *entry = sorted[j];

        if (entry->done)
            continue;
        bus_cancel_timer(bus, TIMER_ENTRY + entry->id);
        if (entry->planned) {
            if (bus_timer(bus, entry->node, entry->ap, TIMER_ENTRY + entry->id)) {
                free(sorted);
                return ENGINE_ERROR;
            }
        } else {
            entry->iteration += 1;
            postponed = true;
        }
    }
    free(sorted);
    return postponed ? plan(bus, fr, iteration + 1, cycle) : ENGINE_OK;
}


/*----------------------------------------------------------------------------
                            D E C I S I O N
----------------------------------------------------------------------------*/

static fmi3LsBusFlexRayError injected_error(bus_t *bus, fr_t *fr) {
    const logger_t *logger = bus_logger(bus);
    const fmi3Int32 value = bus_error_input(bus);
    int mask;

    if (value != fr->applied_error) {
        fr->applied_error = value;
        if (value < 0 || value > ALL_FLAGS)
            LOGGER_WARNING("t=%.9g s: ErrorInjection = %d is not a mask of FlexRay Error Flags (1 to 31): ignored.",
                           bus_time(bus), (int)value);
        else
            fr->pending_mask = value;
    }
    mask = fr->pending_mask;
    fr->pending_mask = 0;
    return (fmi3LsBusFlexRayError)mask;
}


/* The frames of a slot, group[0..nb-1] (indices in entries), decided together. */
static engine_status_t decide_group(bus_t *bus, fr_t *fr, const fr_entry_t *reference, const size_t *group, size_t nb) {
    const logger_t *logger = bus_logger(bus);
    bool conflict = false;

    for (size_t a = 0; a < nb; a += 1) {
        for (size_t b = a + 1; b < nb; b += 1) {
            if (fr->entries[group[a]].channel & fr->entries[group[b]].channel)
                conflict = true;
        }
    }

    if (conflict) {
        const double time = delivery_time(fr, &fr->entries[group[0]]);

        LOGGER_EVENT("t=%.9g s: FlexRay conflict in cycle %u, slot %u.", bus_time(bus), (unsigned)reference->cycle,
                     (unsigned)reference->slot);
        for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
            fmi3LsBusFlexRayError flags = FMI3_LS_BUS_FLEXRAY_BUSERROR_PARAM_SYNTAX_ERROR;
            for (size_t j = 0; j < nb; j += 1) {
                if (fr->entries[group[j]].node == i)
                    flags |= FMI3_LS_BUS_FLEXRAY_BUSERROR_PARAM_TX_CONFLICT;
            }
            if (send_bus_error(bus, i, time, &fr->entries[group[0]], flags))
                return ENGINE_ERROR;
        }
        for (size_t j = 0; j < nb; j += 1)
            fr->entries[group[j]].done = true;
        return ENGINE_OK;
    }

    for (size_t j = 0; j < nb; j += 1) {
        fr_entry_t *entry = &fr->entries[group[j]];
        const double time = delivery_time(fr, entry);
        const fmi3LsBusFlexRayError mask = injected_error(bus, fr);

        entry->done = true;
        if (mask) {
            const bool sender_only = (mask == FMI3_LS_BUS_FLEXRAY_BUSERROR_PARAM_TX_CONFLICT);
            for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
                if ((!sender_only || i == entry->node) && send_bus_error(bus, i, time, entry, mask))
                    return ENGINE_ERROR;
            }
        }
        if (!mask || (mask & FMI3_LS_BUS_FLEXRAY_BUSERROR_PARAM_VALID_FRAME)) {
            for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
                if (i != entry->node && bus_deliver(bus, i, time, entry->operation, entry->size))
                    return ENGINE_ERROR;
            }
        }
        if (!mask && send_confirm(bus, entry->node, time, entry))
            return ENGINE_ERROR;
    }
    return ENGINE_OK;
}


/* The frames of a slot are decided at its action point. */
static engine_status_t decide(bus_t *bus, fr_t *fr, const fr_entry_t *reference) {
    size_t *group = malloc(fr->count * sizeof(*group));
    size_t nb = 0;
    engine_status_t status;

    if (!group)
        return ENGINE_ERROR;
    for (size_t i = 0; i < fr->count; i += 1) {
        const fr_entry_t *entry = &fr->entries[i];
        if (!entry->done && entry->dynamic == reference->dynamic && entry->iteration == reference->iteration &&
            entry->cycle == reference->cycle && entry->slot == reference->slot)
            group[nb++] = i;
    }
    status = decide_group(bus, fr, reference, group, nb);
    free(group);
    return status;
}


static engine_status_t flexray_timer(bus_t *bus, void *state, size_t node, long long id) {
    fr_t *fr = state;

    (void)node;
    if (id == TIMER_CAS) {
        fr->cas_pending = false;
        return forward(bus, fr->cas_node, &fr->cas, sizeof(fr->cas)) ? ENGINE_ERROR : ENGINE_OK;
    }
    for (size_t i = 0; i < fr->count; i += 1) {
        if (TIMER_ENTRY + fr->entries[i].id == id && !fr->entries[i].done) {
            const fr_entry_t reference = fr->entries[i];
            return decide(bus, fr, &reference);
        }
    }
    return ENGINE_OK;
}


/*----------------------------------------------------------------------------
                          R E C E P T I O N
----------------------------------------------------------------------------*/

static bool valid_channel(fmi3LsBusFlexRayChannel channel) {
    return channel >= FMI3_LS_BUS_FLEXRAY_CHANNEL_A && channel <= (FMI3_LS_BUS_FLEXRAY_CHANNEL_A |
                                                                   FMI3_LS_BUS_FLEXRAY_CHANNEL_B);
}


static bool is_boolean(fmi3LsBusBoolean value) {
    return value == FMI3_LS_BUS_FALSE || value == FMI3_LS_BUS_TRUE;
}


static engine_status_t check_ready(bus_t *bus, fr_t *fr, size_t node, const char *what) {
    if (!fr->nodes_configured[node])
        return bus_rule_broken(bus, "t=%.9g s: '%s' sends %s before its FLEXRAY_CONFIG.", bus_time(bus),
                               bus_node_name(bus, node), what);
    return ENGINE_OK;
}


/* Withdraw the frames waiting from node for this cycle and slot, on a channel that overlaps channel, and plan again the
   dynamic segments they leave. Return the number of frames withdrawn, or -1 on error. */
static int withdraw(bus_t *bus, fr_t *fr, size_t node, fmi3LsBusFlexRayCycleId cycle, fmi3LsBusFlexRaySlotId slot,
                    fmi3LsBusFlexRayChannel channel) {
    long long iterations[4];
    size_t nb_dynamic = 0;
    int count = 0;

    for (size_t i = 0; i < fr->count;) {
        const fr_entry_t *entry = &fr->entries[i];

        if (!entry->done && entry->node == node && entry->cycle == cycle && entry->slot == slot &&
            (entry->channel & channel)) {
            if (entry->dynamic && nb_dynamic < sizeof(iterations) / sizeof(iterations[0]))
                iterations[nb_dynamic++] = entry->iteration;
            remove_entry(bus, fr, i);
            count += 1;
        } else
            i += 1;
    }
    for (size_t k = 0; k < nb_dynamic; k += 1) {
        if (plan(bus, fr, iterations[k], cycle) != ENGINE_OK)
            return -1;
    }
    return count;
}


static engine_status_t receive_transmit(bus_t *bus, fr_t *fr, size_t node, const unsigned char *operation,
                                        size_t size) {
    const double now = bus_time(bus);
    fmi3LsBusFlexRayOperationTransmit op;
    const unsigned nb_static = fr->config.numberOfStaticSlots;
    fr_entry_t entry;
    engine_status_t status;

    if (size < sizeof(op))
        return ENGINE_FORMAT_ERROR;
    memcpy(&op, operation, sizeof(op));
    if (size != sizeof(op) + op.dataLength || !valid_channel(op.channel) || !is_boolean(op.startupFrameIndicator) ||
        !is_boolean(op.syncFrameIndicator) || !is_boolean(op.nullFrameIndicator) ||
        !is_boolean(op.payloadPreambleIndicator))
        return ENGINE_FORMAT_ERROR;
    status = check_ready(bus, fr, node, "a Transmit");
    if (status != ENGINE_OK)
        return status;
    if (!fr->started)
        return bus_rule_broken(bus, "t=%.9g s: '%s' transmits before the Start Communication.", now,
                               bus_node_name(bus, node));
    if (op.cycleId >= fr->nb_cycles || op.slotId == 0 || op.slotId > nb_static + fr->config.numberOfMinislots ||
        (op.slotId <= nb_static && op.dataLength > fr->config.staticPayloadLength) ||
        (op.slotId > nb_static && (op.dataLength > fr->config.maximumDynamicPayloadLength ||
                                   /* minislots of the slots before, alone in the segment, and of the frame */
                                   op.slotId - nb_static - 1u + minislots_of(fr, op.dataLength) >
                                   fr->config.numberOfMinislots)))
        return ENGINE_FORMAT_ERROR;

    purge(bus, fr);

    /* Last is best: a new Transmit of the node for the same slot and cycle replaces the frames waiting on a channel
       that overlaps its own. */
    if (withdraw(bus, fr, node, op.cycleId, op.slotId, op.channel) < 0)
        return ENGINE_ERROR;

    memset(&entry, 0, sizeof(entry));
    entry.id = fr->next_id++;
    entry.node = node;
    entry.cycle = op.cycleId;
    entry.slot = op.slotId;
    entry.channel = op.channel;
    entry.dynamic = op.slotId > nb_static;
    entry.data_length = op.dataLength;
    entry.size = size;
    entry.operation = malloc(size);
    if (!entry.operation)
        return ENGINE_ERROR;
    memcpy(entry.operation, operation, size);

    if (entry.dynamic) {
        /* the first dynamic segment of its cycle that has not ended */
        const double end = fr->dynamic_offset + fr->dynamic_length + fr->cycle * entry.cycle;
        entry.iteration = (long long)ceil((now - fr->t_start - end) / fr->iteration - 1e-9);
        if (entry.iteration < 0)
            entry.iteration = 0;
    } else {
        /* the next action point of its slot */
        const double offset = fr->cycle * entry.cycle + fr->static_slot * (entry.slot - 1) + fr->ap_static;
        entry.iteration = (long long)ceil((now - fr->t_start - offset) / fr->iteration - 1e-9);
        if (entry.iteration < 0)
            entry.iteration = 0;
        entry.ap = fr->t_start + fr->iteration * (double)entry.iteration + offset;
        entry.slot_start = entry.ap - fr->ap_static;
        entry.slot_end = entry.slot_start + fr->static_slot;
    }

    if (fr->count == fr->capacity) {
        const size_t capacity = fr->capacity ? 2 * fr->capacity : 16;
        fr_entry_t *entries = realloc(fr->entries, capacity * sizeof(*entries));
        if (!entries) {
            free(entry.operation);
            return ENGINE_ERROR;
        }
        fr->entries = entries;
        fr->capacity = capacity;
    }
    fr->entries[fr->count++] = entry;

    if (entry.dynamic)
        return plan(bus, fr, entry.iteration, entry.cycle);
    return bus_timer(bus, node, entry.ap, TIMER_ENTRY + entry.id) ? ENGINE_ERROR : ENGINE_OK;
}


static engine_status_t receive_cancel(bus_t *bus, fr_t *fr, size_t node, const unsigned char *operation,
                                      size_t size) {
    const logger_t *logger = bus_logger(bus);
    fmi3LsBusFlexRayOperationCancel op;

    if (size != sizeof(op))
        return ENGINE_FORMAT_ERROR;
    memcpy(&op, operation, sizeof(op));
    if (!valid_channel(op.channel))
        return ENGINE_FORMAT_ERROR;
    switch (withdraw(bus, fr, node, op.cycleId, op.slotId, op.channel)) {
    case -1:
        return ENGINE_ERROR;
    case 0:
        break;
    default:
        return ENGINE_OK;
    }
    LOGGER_WARNING("t=%.9g s: '%s' cancels the frame of cycle %u, slot %u, which is not waiting: ignored.",
                   bus_time(bus), bus_node_name(bus, node), (unsigned)op.cycleId, (unsigned)op.slotId);
    return ENGINE_OK;
}


static engine_status_t receive_configuration(bus_t *bus, fr_t *fr, size_t node, const unsigned char *operation,
                                             size_t size) {
    fmi3LsBusFlexRayOperationConfiguration op;
    fmi3LsBusFlexRayConfigurationFlexRayConfig config, reference;
    const double mt_ns = 1e-9;

    if (size != sizeof(op))
        return ENGINE_FORMAT_ERROR;
    memcpy(&op, operation, sizeof(op));
    config = op.flexRayConfig;
    if (op.parameterType != FMI3_LS_BUS_FLEXRAY_CONFIG_PARAM_TYPE_FLEXRAY_CONFIG || config.macrotickDuration == 0 ||
        config.macroticksPerCycle == 0 || config.cycleCountMax > 63 ||
        (config.numberOfStaticSlots && config.staticSlotLength == 0) ||
        (config.numberOfMinislots && config.minislotLength == 0) ||
        config.coldstartNode < FMI3_LS_BUS_FLEXRAY_CONFIG_PARAM_COLDSTART_NODE_TYPE_NONE ||
        config.coldstartNode > FMI3_LS_BUS_FLEXRAY_CONFIG_PARAM_COLDSTART_NODE_TYPE_TT_L_COLDSTART_NODE)
        return ENGINE_FORMAT_ERROR;

    reference = config;
    reference.coldstartNode = fr->config.coldstartNode;
    if (fr->configured && memcmp(&reference, &fr->config, sizeof(reference)) != 0)
        return bus_rule_broken(bus, "t=%.9g s: the FLEXRAY_CONFIG of '%s' differs from the one of the cluster.",
                               bus_time(bus), bus_node_name(bus, node));
    if (!fr->configured) {
        const double cycle = config.macroticksPerCycle * (double)config.macrotickDuration * mt_ns;
        const double segments = (config.staticSlotLength * (double)config.numberOfStaticSlots +
                                 config.minislotLength * (double)config.numberOfMinislots) *
                                (double)config.macrotickDuration * mt_ns;

        if (segments > cycle + scheduler_tolerance(cycle))
            return bus_rule_broken(bus, "t=%.9g s: the static and dynamic segments of the FLEXRAY_CONFIG of '%s' do "
                                   "not fit in a cycle.", bus_time(bus), bus_node_name(bus, node));
        fr->config = config;
        fr->configured = true;
        fr->cycle = config.macroticksPerCycle * (double)config.macrotickDuration * mt_ns;
        fr->nb_cycles = config.cycleCountMax + 1u;
        fr->iteration = fr->cycle * fr->nb_cycles;
        fr->static_slot = config.staticSlotLength * (double)config.macrotickDuration * mt_ns;
        fr->ap_static = config.actionPointOffset * (double)config.macrotickDuration * mt_ns;
        fr->minislot = config.minislotLength * (double)config.macrotickDuration * mt_ns;
        fr->ap_dynamic = config.minislotActionPointOffset * (double)config.macrotickDuration * mt_ns;
        fr->dynamic_offset = fr->static_slot * config.numberOfStaticSlots;
        fr->dynamic_length = fr->minislot * config.numberOfMinislots;
        fr->idle = config.dynamicSlotIdleTime * (double)config.macrotickDuration * mt_ns;
    }
    fr->nodes_configured[node] = true;
    return ENGINE_OK;
}


static engine_status_t receive_start(bus_t *bus, fr_t *fr, size_t node, const unsigned char *operation,
                                     size_t size) {
    const logger_t *logger = bus_logger(bus);
    fmi3LsBusFlexRayOperationStartCommunication op;
    engine_status_t status;

    if (size != sizeof(op))
        return ENGINE_FORMAT_ERROR;
    memcpy(&op, operation, sizeof(op));
    status = check_ready(bus, fr, node, "a Start Communication");
    if (status != ENGINE_OK)
        return status;
    if (fr->started) {
        LOGGER_WARNING("t=%.9g s: '%s' sends a Start Communication, but the communication started: ignored.",
                       bus_time(bus), bus_node_name(bus, node));
        return ENGINE_OK;
    }
    fr->started = true;
    fr->t_start = (double)op.startTime * 1e-9;
    LOGGER_EVENT("t=%.9g s: '%s' starts the communication at %.9g s.", bus_time(bus), bus_node_name(bus, node),
                 fr->t_start);
    return forward(bus, node, operation, size) ? ENGINE_ERROR : ENGINE_OK;
}


static engine_status_t receive_symbol(bus_t *bus, fr_t *fr, size_t node, const unsigned char *operation,
                                      size_t size) {
    fmi3LsBusFlexRayOperationSymbol op;

    if (size != sizeof(op))
        return ENGINE_FORMAT_ERROR;
    memcpy(&op, operation, sizeof(op));
    if (!valid_channel(op.channel) || op.type < FMI3_LS_BUS_FLEXRAY_SYMBOL_COLLISION_AVOIDANCE_SYMBOL ||
        op.type > FMI3_LS_BUS_FLEXRAY_SYMBOL_WAKEUP_SYMBOL)
        return ENGINE_FORMAT_ERROR;
    if (op.type != FMI3_LS_BUS_FLEXRAY_SYMBOL_COLLISION_AVOIDANCE_SYMBOL)
        return forward(bus, node, operation, size) ? ENGINE_ERROR : ENGINE_OK;

    /* The COLLISION_AVOIDANCE_SYMBOLs received together: the one with the smallest Slot ID goes. Later in the same
       time instant, a larger Slot ID is dropped, a smaller one goes too (the nodes keep the smallest). */
    if (fr->cas_seen && scheduler_is_due(fr->cas_time, bus_time(bus)) && op.slotId >= fr->cas_slot)
        return ENGINE_OK;
    fr->cas_seen = true;
    fr->cas_time = bus_time(bus);
    fr->cas_slot = op.slotId;
    if (!fr->cas_pending && bus_timer(bus, node, bus_time(bus), TIMER_CAS))
        return ENGINE_ERROR;
    fr->cas_pending = true;
    fr->cas_node = node;
    fr->cas = op;
    return ENGINE_OK;
}


static engine_status_t flexray_receive(bus_t *bus, void *state, size_t node, const unsigned char *operation,
                                       size_t size) {
    const logger_t *logger = bus_logger(bus);
    fr_t *fr = state;
    fmi3LsBusOperationHeader header;

    memcpy(&header, operation, sizeof(header));
    switch (header.opCode) {
    case FMI3_LS_BUS_FLEXRAY_OP_TRANSMIT:
        return receive_transmit(bus, fr, node, operation, size);
    case FMI3_LS_BUS_FLEXRAY_OP_CANCEL:
        return receive_cancel(bus, fr, node, operation, size);
    case FMI3_LS_BUS_FLEXRAY_OP_CONFIGURATION:
        return receive_configuration(bus, fr, node, operation, size);
    case FMI3_LS_BUS_FLEXRAY_OP_START_COMMUNICATION:
        return receive_start(bus, fr, node, operation, size);
    case FMI3_LS_BUS_FLEXRAY_OP_SYMBOL:
        return receive_symbol(bus, fr, node, operation, size);
    case FMI3_LS_BUS_OP_FORMAT_ERROR:
        LOGGER_WARNING("t=%.9g s: '%s' reports a Format Error.", bus_time(bus), bus_node_name(bus, node));
        return ENGINE_OK;
    default:
        return ENGINE_FORMAT_ERROR;
    }
}


/*----------------------------------------------------------------------------
                          L I F E   C Y C L E
----------------------------------------------------------------------------*/

static void flexray_destroy(void *state) {
    fr_t *fr = state;

    if (!fr)
        return;
    for (size_t i = 0; i < fr->count; i += 1)
        free(fr->entries[i].operation);
    free(fr->entries);
    free(fr->nodes_configured);
    free(fr);
}


static engine_status_t flexray_create(bus_t *bus, void **state) {
    const logger_t *logger = bus_logger(bus);
    fr_t *fr = calloc(1, sizeof(*fr));
    double boundary;

    *state = fr;
    if (!fr)
        return ENGINE_ERROR;
    fr->nodes_configured = calloc(bus_nb_nodes(bus), sizeof(*fr->nodes_configured));
    if (!fr->nodes_configured)
        return ENGINE_ERROR;
    if (bus_parameter_double(bus, "FLEXRAY_BAUDRATE", 10e6, &fr->rate) ||
        bus_parameter_double(bus, "FLEXRAY_TSS", 11.0, &fr->tss) ||
        bus_parameter_double(bus, "FLEXRAY_DELIVERY_ON_BOUNDARY", 1.0, &boundary))
        return ENGINE_ERROR;
    if (fr->rate <= 0.0 || fr->tss < 0.0) {
        LOGGER_ERROR("The parameters FLEXRAY_BAUDRATE and FLEXRAY_TSS must be positive.");
        return ENGINE_ERROR;
    }
    fr->boundary = (boundary != 0.0);
    return ENGINE_OK;
}


const engine_t engine_flexray = {
    "FLEXRAY",
    flexray_create,
    flexray_destroy,
    flexray_receive,
    flexray_timer,
};
