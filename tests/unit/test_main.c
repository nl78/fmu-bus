#include <stdio.h>
#include <string.h>

#include "test.h"

/*
 * Runner of the native tests: runs every test, or only the one named on the command line.
 */

static const struct {
    const char          *name;
    test_function_t     function;
} tests[] = {
    { "headers_version",    test_headers_version },
    { "headers_ls_bus",     test_headers_ls_bus },
    { "scheduler_order",    test_scheduler_order },
    { "scheduler_overflow", test_scheduler_overflow },
    { "scheduler_timers",   test_scheduler_timers },
    { "scheduler_tolerance", test_scheduler_tolerance },
    { "config_read",        test_config_read },
    { "config_malformed",   test_config_malformed },
    { "config_utf8_path",   test_config_utf8_path },
    { "config_nul_character", test_config_nul_character },
    { "config_huge_count",  test_config_huge_count },
    { "bus_instantiate",    test_bus_instantiate },
    { "bus_ideal_delivery", test_bus_ideal_delivery },
    { "bus_format_error",   test_bus_format_error },
    { "bus_tx_overflow",    test_bus_tx_overflow },
    { "bus_reset",          test_bus_reset },
    { "bus_null_instance",  test_bus_null_instance },
    { "bus_state_machine",  test_bus_state_machine },
    { "bus_unusable_instance", test_bus_unusable_instance },
    { "bus_debug_logging",  test_bus_debug_logging },
    { "bus_ideal_keeps_the_configuration", test_bus_ideal_keeps_the_configuration },
    { "bus_ideal_ethernet_configuration", test_bus_ideal_ethernet_configuration },
    { "can_frame_classical", test_can_frame_classical },
    { "can_frame_fd", test_can_frame_fd },
    { "can_frame_rules", test_can_frame_rules },
    { "can_transmission", test_can_transmission },
    { "can_arbitration_buffer", test_can_arbitration_buffer },
    { "can_arbitration_discard", test_can_arbitration_discard },
    { "can_bus_busy", test_can_bus_busy },
    { "can_arbitration_same_instant", test_can_arbitration_same_instant },
    { "can_injected_error", test_can_injected_error },
    { "can_ack_error", test_can_ack_error },
    { "can_bus_off_before_arbitration", test_can_bus_off_before_arbitration },
    { "can_incompatible_baudrates", test_can_incompatible_baudrates },
    { "can_lenient", test_can_lenient },
    { "can_configured_baudrate", test_can_configured_baudrate },
    { "can_wakeup_and_format_error", test_can_wakeup_and_format_error },
    { "can_without_notifications", test_can_without_notifications },
    { "lin_frame", test_lin_frame },
    { "lin_no_response", test_lin_no_response },
    { "lin_response_collision", test_lin_response_collision },
    { "lin_header_collision", test_lin_header_collision },
    { "lin_response_during_header", test_lin_response_during_header },
    { "lin_injected_errors", test_lin_injected_errors },
    { "lin_configuration_errors", test_lin_configuration_errors },
    { "lin_wakeup", test_lin_wakeup },
    { "ethernet_frame", test_ethernet_frame },
    { "ethernet_collision_and_busy", test_ethernet_collision_and_busy },
    { "ethernet_injected_errors", test_ethernet_injected_errors },
    { "ethernet_point_to_point", test_ethernet_point_to_point },
    { "ethernet_configuration_errors", test_ethernet_configuration_errors },
    { "flexray_static_slot", test_flexray_static_slot },
    { "flexray_delivery_at_end_of_frame", test_flexray_delivery_at_end_of_frame },
    { "flexray_last_is_best", test_flexray_last_is_best },
    { "flexray_channels", test_flexray_channels },
    { "flexray_conflict", test_flexray_conflict },
    { "flexray_dynamic_segment", test_flexray_dynamic_segment },
    { "flexray_dynamic_postponed", test_flexray_dynamic_postponed },
    { "flexray_cancel_and_errors", test_flexray_cancel_and_errors },
    { "flexray_collision_avoidance_symbol", test_flexray_collision_avoidance_symbol },
    { "flexray_injected_errors", test_flexray_injected_errors },
    { "robustness_random_operations", test_robustness_random_operations },
};


int main(int argc, char *argv[]) {
    const char *only = (argc > 1) ? argv[1] : NULL;
    int failures = 0;
    int runs = 0;

    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i += 1) {
        if (only && strcmp(only, tests[i].name) != 0)
            continue;
        runs += 1;
        if (tests[i].function()) {
            fprintf(stderr, "FAILED: %s\n", tests[i].name);
            failures += 1;
        } else
            printf("passed: %s\n", tests[i].name);
    }

    if (only && runs == 0) {
        fprintf(stderr, "Unknown test: %s\n", only);
        return 2;
    }
    printf("%d test(s), %d failure(s)\n", runs, failures);
    return failures ? 1 : 0;
}
