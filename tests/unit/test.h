#ifndef TEST_H
#   define TEST_H

#include <stdio.h>

/*
 * Minimal test harness of the runtime: a test is a function that returns 0 on success. The assertions log the
 * failing expression and make the test return 1.
 */

#define TEST_ASSERT(expression)                                                                     \
    do {                                                                                            \
        if (!(expression)) {                                                                        \
            fprintf(stderr, "%s:%d: assertion failed: %s\n", __FILE__, __LINE__, #expression);      \
            return 1;                                                                               \
        }                                                                                           \
    } while (0)

#define TEST_ASSERT_EQUAL_INT(expected, actual)                                                     \
    do {                                                                                            \
        const long long _expected = (long long)(expected);                                          \
        const long long _actual = (long long)(actual);                                              \
        if (_expected != _actual) {                                                                 \
            fprintf(stderr, "%s:%d: %s: expected %lld, got %lld\n", __FILE__, __LINE__, #actual,    \
                    _expected, _actual);                                                            \
            return 1;                                                                               \
        }                                                                                           \
    } while (0)

typedef int (*test_function_t)(void);

/* Directory of the test fixtures (tests/unit/data) and of the files the tests write, set by CMake. */
#ifndef TEST_DATA_DIR
#   error "TEST_DATA_DIR must be defined"
#endif
#ifndef TEST_BINARY_DIR
#   error "TEST_BINARY_DIR must be defined"
#endif

/* Tests of each module, registered in test_main.c */
extern int test_headers_version(void);
extern int test_headers_ls_bus(void);
extern int test_scheduler_order(void);
extern int test_scheduler_overflow(void);
extern int test_scheduler_timers(void);
extern int test_scheduler_tolerance(void);
extern int test_config_read(void);
extern int test_config_malformed(void);
extern int test_config_utf8_path(void);
extern int test_config_nul_character(void);
extern int test_config_huge_count(void);
extern int test_bus_instantiate(void);
extern int test_bus_ideal_delivery(void);
extern int test_bus_format_error(void);
extern int test_bus_tx_overflow(void);
extern int test_bus_reset(void);
extern int test_bus_null_instance(void);
extern int test_bus_state_machine(void);
extern int test_bus_unusable_instance(void);
extern int test_bus_debug_logging(void);
extern int test_bus_ideal_keeps_the_configuration(void);
extern int test_bus_ideal_ethernet_configuration(void);
extern int test_can_frame_classical(void);
extern int test_can_frame_fd(void);
extern int test_can_frame_rules(void);
extern int test_can_transmission(void);
extern int test_can_arbitration_buffer(void);
extern int test_can_arbitration_discard(void);
extern int test_can_bus_busy(void);
extern int test_can_arbitration_same_instant(void);
extern int test_can_injected_error(void);
extern int test_can_ack_error(void);
extern int test_can_bus_off_before_arbitration(void);
extern int test_can_incompatible_baudrates(void);
extern int test_can_lenient(void);
extern int test_can_configured_baudrate(void);
extern int test_can_wakeup_and_format_error(void);
extern int test_can_without_notifications(void);
extern int test_lin_frame(void);
extern int test_lin_no_response(void);
extern int test_lin_response_collision(void);
extern int test_lin_header_collision(void);
extern int test_lin_response_during_header(void);
extern int test_lin_injected_errors(void);
extern int test_lin_configuration_errors(void);
extern int test_lin_wakeup(void);
extern int test_ethernet_frame(void);
extern int test_ethernet_collision_and_busy(void);
extern int test_ethernet_injected_errors(void);
extern int test_ethernet_point_to_point(void);
extern int test_ethernet_configuration_errors(void);
extern int test_flexray_static_slot(void);
extern int test_flexray_delivery_at_end_of_frame(void);
extern int test_flexray_last_is_best(void);
extern int test_flexray_channels(void);
extern int test_flexray_conflict(void);
extern int test_flexray_dynamic_segment(void);
extern int test_flexray_dynamic_postponed(void);
extern int test_flexray_cancel_and_errors(void);
extern int test_flexray_collision_avoidance_symbol(void);
extern int test_flexray_injected_errors(void);
extern int test_robustness_random_operations(void);

#endif
