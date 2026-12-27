/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#ifndef SCHEDULER_H
#define SCHEDULER_H

#include <stdbool.h>
#include <stddef.h>

/*
 * Time-ordered queues of the bus:
 * - one queue of deliveries per Bus Terminal: the operations to write in its Tx_Data at a given time;
 * - one queue of timers: the times at which an engine must run, for instance at the end of a transmission.
 * Entries of the same time keep their order of insertion.
 */

/* Two times closer than the tolerance are the same time instant: 1e-10 s, or 1e-15 of the time when it is larger
   (above 1e5 s), so that the tolerance stays above the resolution of a double (2.2e-16 of the time). */
#define SCHEDULER_TOLERANCE_ABSOLUTE    1e-10
#define SCHEDULER_TOLERANCE_RELATIVE    1e-15

static inline double scheduler_tolerance(double time) {
    const double relative = ((time < 0.0) ? -time : time) * SCHEDULER_TOLERANCE_RELATIVE;

    return (relative > SCHEDULER_TOLERANCE_ABSOLUTE) ? relative : SCHEDULER_TOLERANCE_ABSOLUTE;
}

typedef struct {
    double              time;
    unsigned long long  seq;            /* order of insertion */
    size_t              size;
    unsigned char       *data;          /* NULL when size is 0 */
} delivery_t;

typedef struct {
    delivery_t          *items;
    size_t              count;
    size_t              capacity;
} delivery_queue_t;

typedef struct {
    double              time;
    unsigned long long  seq;
    size_t              node;           /* Bus Terminal whose Tx_Clock ticks at that time */
    long long           id;             /* meaning given by the engine */
} sched_timer_t;

typedef struct {
    sched_timer_t       *items;
    size_t              count;
    size_t              capacity;
} timer_queue_t;

static inline bool scheduler_is_due(double time, double now) {
    return time <= now + scheduler_tolerance(now);
}

extern int delivery_queue_push(delivery_queue_t *queue, double time, unsigned long long seq,
                               const void *data, size_t size);
extern bool delivery_queue_next_time(const delivery_queue_t *queue, double *time);
extern int delivery_queue_pop_due(delivery_queue_t *queue, double now, unsigned char *buffer, size_t capacity,
                                  size_t *size);
extern void delivery_queue_clear(delivery_queue_t *queue);

extern int timer_queue_push(timer_queue_t *queue, double time, unsigned long long seq, size_t node,
                            long long id);
extern bool timer_queue_next_time(const timer_queue_t *queue, size_t node, double *time);
extern bool timer_queue_pop_due(timer_queue_t *queue, double now, sched_timer_t *timer);
extern void timer_queue_remove(timer_queue_t *queue, long long id);
extern void timer_queue_clear(timer_queue_t *queue);

#endif
