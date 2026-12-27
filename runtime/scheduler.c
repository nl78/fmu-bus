/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#include <stdlib.h>
#include <string.h>

#include "scheduler.h"

/*
 * The queues are kept sorted by (time, seq): a new entry is inserted after the last entry of a time lower or equal.
 */

static int grow(void **items, size_t *capacity, size_t item_size) {
    const size_t new_capacity = *capacity ? 2 * *capacity : 8;
    void *new_items = realloc(*items, new_capacity * item_size);

    if (!new_items)
        return -1;
    *items = new_items;
    *capacity = new_capacity;
    return 0;
}


int delivery_queue_push(delivery_queue_t *queue, double time, unsigned long long seq, const void *data, size_t size) {
    delivery_t item;
    size_t position;

    if (queue->count == queue->capacity &&
        grow((void **)&queue->items, &queue->capacity, sizeof(*queue->items)))
        return -1;

    item.time = time;
    item.seq = seq;
    item.size = size;
    item.data = NULL;
    if (size) {
        item.data = malloc(size);
        if (!item.data)
            return -1;
        memcpy(item.data, data, size);
    }

    position = queue->count;
    while (position > 0 && queue->items[position - 1].time > time)
        position -= 1;
    memmove(&queue->items[position + 1], &queue->items[position], (queue->count - position) * sizeof(*queue->items));
    queue->items[position] = item;
    queue->count += 1;

    return 0;
}


bool delivery_queue_next_time(const delivery_queue_t *queue, double *time) {
    if (queue->count == 0)
        return false;
    *time = queue->items[0].time;
    return true;
}


/* Concatenate in buffer the operations due at now, and remove them. If they do not fit, nothing is removed and -1
   is returned with the size they need. */
int delivery_queue_pop_due(delivery_queue_t *queue, double now, unsigned char *buffer, size_t capacity, size_t *size) {
    size_t nb_due = 0;
    size_t total = 0;

    while (nb_due < queue->count && scheduler_is_due(queue->items[nb_due].time, now)) {
        total += queue->items[nb_due].size;
        nb_due += 1;
    }
    *size = total;
    if (total > capacity)
        return -1;
    if (nb_due == 0)
        return 0;       /* the queue may never have been allocated: no memmove() of a NULL pointer */

    total = 0;
    for (size_t i = 0; i < nb_due; i += 1) {
        if (queue->items[i].size) {
            memcpy(buffer + total, queue->items[i].data, queue->items[i].size);
            total += queue->items[i].size;
        }
        free(queue->items[i].data);
    }
    memmove(&queue->items[0], &queue->items[nb_due], (queue->count - nb_due) * sizeof(*queue->items));
    queue->count -= nb_due;

    return 0;
}


void delivery_queue_clear(delivery_queue_t *queue) {
    for (size_t i = 0; i < queue->count; i += 1)
        free(queue->items[i].data);
    free(queue->items);
    memset(queue, 0, sizeof(*queue));
}


int timer_queue_push(timer_queue_t *queue, double time, unsigned long long seq, size_t node, long long id) {
    size_t position;

    if (queue->count == queue->capacity &&
        grow((void **)&queue->items, &queue->capacity, sizeof(*queue->items)))
        return -1;

    position = queue->count;
    while (position > 0 && queue->items[position - 1].time > time)
        position -= 1;
    memmove(&queue->items[position + 1], &queue->items[position], (queue->count - position) * sizeof(*queue->items));
    queue->items[position].time = time;
    queue->items[position].seq = seq;
    queue->items[position].node = node;
    queue->items[position].id = id;
    queue->count += 1;

    return 0;
}


/* Earliest timer that ticks the Tx_Clock of node. */
bool timer_queue_next_time(const timer_queue_t *queue, size_t node, double *time) {
    for (size_t i = 0; i < queue->count; i += 1) {
        if (queue->items[i].node == node) {
            *time = queue->items[i].time;
            return true;
        }
    }
    return false;
}


bool timer_queue_pop_due(timer_queue_t *queue, double now, sched_timer_t *timer) {
    if (queue->count == 0 || !scheduler_is_due(queue->items[0].time, now))
        return false;

    *timer = queue->items[0];
    queue->count -= 1;
    memmove(&queue->items[0], &queue->items[1], queue->count * sizeof(*queue->items));
    return true;
}


/* Remove every timer of this id. */
void timer_queue_remove(timer_queue_t *queue, long long id) {
    size_t kept = 0;

    for (size_t i = 0; i < queue->count; i += 1) {
        if (queue->items[i].id != id)
            queue->items[kept++] = queue->items[i];
    }
    queue->count = kept;
}


void timer_queue_clear(timer_queue_t *queue) {
    free(queue->items);
    memset(queue, 0, sizeof(*queue));
}
