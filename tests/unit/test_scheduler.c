#include <math.h>
#include <string.h>

#include "scheduler.h"

#include "test.h"

/*
 * Queues of deliveries and timers: ordering by time, then by insertion.
 */

int test_scheduler_order(void) {
    delivery_queue_t queue;
    unsigned char buffer[16];
    size_t size;
    double time;

    memset(&queue, 0, sizeof(queue));
    TEST_ASSERT(!delivery_queue_next_time(&queue, &time));
    TEST_ASSERT_EQUAL_INT(0, delivery_queue_push(&queue, 2.0, 0, "C", 1));
    TEST_ASSERT_EQUAL_INT(0, delivery_queue_push(&queue, 1.0, 1, "A", 1));
    TEST_ASSERT_EQUAL_INT(0, delivery_queue_push(&queue, 1.0, 2, "B", 1));
    TEST_ASSERT_EQUAL_INT(0, delivery_queue_push(&queue, 3.0, 3, NULL, 0));

    TEST_ASSERT(delivery_queue_next_time(&queue, &time));
    TEST_ASSERT(time == 1.0);

    /* Nothing is due before 1 s */
    TEST_ASSERT_EQUAL_INT(0, delivery_queue_pop_due(&queue, 0.5, buffer, sizeof(buffer), &size));
    TEST_ASSERT_EQUAL_INT(0, size);

    /* Both operations of 1 s, in their order of insertion, within the tolerance */
    TEST_ASSERT_EQUAL_INT(0, delivery_queue_pop_due(&queue, 1.0 - scheduler_tolerance(1.0) / 2, buffer, sizeof(buffer),
                                                    &size));
    TEST_ASSERT_EQUAL_INT(2, size);
    TEST_ASSERT(memcmp(buffer, "AB", 2) == 0);

    /* The empty delivery (a tick without operation) is popped with the others */
    TEST_ASSERT_EQUAL_INT(0, delivery_queue_pop_due(&queue, 3.0, buffer, sizeof(buffer), &size));
    TEST_ASSERT_EQUAL_INT(1, size);
    TEST_ASSERT(buffer[0] == 'C');
    TEST_ASSERT_EQUAL_INT(0, queue.count);

    delivery_queue_clear(&queue);
    return 0;
}


int test_scheduler_overflow(void) {
    delivery_queue_t queue;
    unsigned char buffer[4];
    size_t size;

    memset(&queue, 0, sizeof(queue));
    TEST_ASSERT_EQUAL_INT(0, delivery_queue_push(&queue, 1.0, 0, "abc", 3));
    TEST_ASSERT_EQUAL_INT(0, delivery_queue_push(&queue, 1.0, 1, "def", 3));

    /* 6 bytes do not fit in 4: nothing is removed */
    TEST_ASSERT_EQUAL_INT(-1, delivery_queue_pop_due(&queue, 1.0, buffer, sizeof(buffer), &size));
    TEST_ASSERT_EQUAL_INT(6, size);
    TEST_ASSERT_EQUAL_INT(2, queue.count);

    delivery_queue_clear(&queue);
    return 0;
}


int test_scheduler_timers(void) {
    timer_queue_t queue;
    sched_timer_t timer;
    double time;

    memset(&queue, 0, sizeof(queue));
    TEST_ASSERT_EQUAL_INT(0, timer_queue_push(&queue, 2.0, 0, 1, 10));
    TEST_ASSERT_EQUAL_INT(0, timer_queue_push(&queue, 1.0, 1, 0, 11));
    TEST_ASSERT_EQUAL_INT(0, timer_queue_push(&queue, 1.0, 2, 1, 12));

    TEST_ASSERT(timer_queue_next_time(&queue, 1, &time));
    TEST_ASSERT(time == 1.0);
    TEST_ASSERT(!timer_queue_next_time(&queue, 2, &time));

    TEST_ASSERT(timer_queue_pop_due(&queue, 1.0, &timer));
    TEST_ASSERT_EQUAL_INT(11, timer.id);
    TEST_ASSERT(timer_queue_pop_due(&queue, 1.0, &timer));
    TEST_ASSERT_EQUAL_INT(12, timer.id);
    TEST_ASSERT(!timer_queue_pop_due(&queue, 1.0, &timer));

    timer_queue_clear(&queue);
    return 0;
}


/* The tolerance is relative at large times: it stays above the resolution of a double. */
int test_scheduler_tolerance(void) {
    const double times[] = { 0.0, 1.0, 1e5, 1e6, 1e7, 1e9 };

    TEST_ASSERT(scheduler_tolerance(1.0) == SCHEDULER_TOLERANCE_ABSOLUTE);
    TEST_ASSERT(scheduler_tolerance(-1.0) == SCHEDULER_TOLERANCE_ABSOLUTE);
    TEST_ASSERT(scheduler_tolerance(1e7) == 1e7 * SCHEDULER_TOLERANCE_RELATIVE);
    for (size_t i = 0; i < sizeof(times) / sizeof(times[0]); i += 1) {
        const double t = times[i];
        const double next = nextafter(nextafter(t, 2 * t + 1), 2 * t + 1);     /* two ULPs later */

        TEST_ASSERT(scheduler_is_due(next, t));                                 /* the same time instant */
        TEST_ASSERT(scheduler_is_due(t, next));
        TEST_ASSERT(!scheduler_is_due(t + 2 * scheduler_tolerance(t), t));      /* a later one */
    }
    return 0;
}
